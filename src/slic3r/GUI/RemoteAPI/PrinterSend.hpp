#pragma once

#include <algorithm>
#include <atomic>
#include <set>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace Slic3r::GUI::RemoteAPI {

struct PrinterSendRequest
{
    std::string filename;
    bool start_print = false;
    const char *error = nullptr;

    static PrinterSendRequest parse(const std::string &body)
    {
        std::set<std::string> keys;
        bool duplicate = false;
        const auto json = nlohmann::json::parse(body, [&](int depth, nlohmann::json::parse_event_t event,
                                                         nlohmann::json &value) {
            if (depth == 1 && event == nlohmann::json::parse_event_t::key &&
                !keys.insert(value.get<std::string>()).second)
                duplicate = true;
            return true;
        }, false);
        if (json.is_discarded())
            return {"", false, "invalid_json"};
        if (!json.is_object() || duplicate)
            return {"", false, "bad_request"};
        for (const auto &key : keys)
            if (key != "filename" && key != "start_print" && key != "confirm_start")
                return {"", false, "bad_request"};

        const auto filename = json.find("filename");
        if (filename == json.end() || !filename->is_string() || !valid_filename(filename->get_ref<const std::string &>()))
            return {"", false, "bad_filename"};
        const auto start = json.find("start_print");
        const auto confirm = json.find("confirm_start");
        if ((start != json.end() && !start->is_boolean()) || (confirm != json.end() && !confirm->is_boolean()))
            return {"", false, "bad_request"};
        const bool start_print = start != json.end() && start->get<bool>();
        if (start_print && (confirm == json.end() || !confirm->get<bool>()))
            return {"", false, "start_confirmation_required"};
        return {filename->get<std::string>(), start_print, nullptr};
    }

private:
    static bool valid_filename(std::string_view filename)
    {
        constexpr std::string_view suffix = ".gcode";
        if (filename.size() <= suffix.size() || filename.size() > 128 ||
            filename.substr(filename.size() - suffix.size()) != suffix || filename.find("..") != std::string_view::npos)
            return false;
        auto ascii_alnum = [](char ch) {
            return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
        };
        return ascii_alnum(filename.front()) && std::all_of(filename.begin(), filename.end(), [&](char ch) {
            return ascii_alnum(ch) || ch == '-' || ch == '_' || ch == '.';
        });
    }
};

// The GUI prepares the upload before claiming the commit. If the HTTP timeout
// wins, it can respond without leaving a print send behind on the GUI queue.
class PrinterSendCommit
{
public:
    bool claim()  { return transition(State::claimed); }
    bool cancel() { return transition(State::cancelled); }

private:
    enum class State { pending, claimed, cancelled };
    bool transition(State to)
    {
        auto from = State::pending;
        return m_state.compare_exchange_strong(from, to);
    }
    std::atomic<State> m_state { State::pending };
};

} // namespace Slic3r::GUI::RemoteAPI
