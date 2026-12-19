#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include <boost/filesystem/path.hpp>
#include "libslic3r/PrintConfig.hpp"

#include <nlohmann/json.hpp>

namespace Slic3r::GUI { class PartPlate; }

namespace Slic3r::GUI::RemoteAPI {

struct PrinterSendRequest
{
    std::string filename;
    bool start_print = false;
    const char *error = nullptr;
    std::optional<std::string> submission_token = std::nullopt;

    bool requires_token() const { return start_print || submission_token.has_value(); }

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
            if (key != "filename" && key != "start_print" && key != "confirm_start" && key != "submission_token")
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
        const auto token = json.find("submission_token");
        if (token == json.end())
            return {filename->get<std::string>(), start_print, nullptr};
        if (!token->is_string())
            return {"", false, "bad_request"};
        return {filename->get<std::string>(), start_print, nullptr, token->get<std::string>()};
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

struct PrinterSendFileGeneration
{
    std::uint64_t device;
    std::uint64_t file_id;
    std::uint64_t size;
    std::int64_t modified;
    std::int64_t modified_ns;
    std::int64_t changed;
    std::int64_t changed_ns;

    bool operator==(const PrinterSendFileGeneration &other) const
    {
        return std::tie(device, file_id, size, modified, modified_ns, changed, changed_ns) ==
               std::tie(other.device, other.file_id, other.size, other.modified, other.modified_ns, other.changed, other.changed_ns);
    }

    static std::optional<PrinterSendFileGeneration> read(const boost::filesystem::path &path);
};

// GUI thread only. Neither the binding nor anything derived from its contents
// is sent over HTTP. In particular, the config can contain host credentials.
struct PrinterSendBinding
{
    std::string preset;
    DynamicPrintConfig printer_config;
    const PartPlate *plate = nullptr;
    int plate_index = -1;
    unsigned int slice_id = 0;
    BedType bed_type = btDefault;
    bool allow_ip_resolve = false;
    boost::filesystem::path source;
    PrinterSendFileGeneration file {};

    bool operator==(const PrinterSendBinding &other) const
    {
        return plate == other.plate && plate_index == other.plate_index && slice_id == other.slice_id &&
               bed_type == other.bed_type && allow_ip_resolve == other.allow_ip_resolve &&
               source == other.source && file == other.file && preset == other.preset &&
               printer_config == other.printer_config;
    }
};

class PrinterSendToken
{
public:
    const std::string &issue(PrinterSendBinding binding, const std::function<std::string()> &generate)
    {
        if (!m_binding || !(*m_binding == binding)) {
            invalidate();
            m_value = generate();
            if (!m_value.empty())
                m_binding = std::move(binding);
        }
        return m_value;
    }

    bool accepts(const std::optional<std::string> &token) const
    {
        return m_binding && token && *token == m_value;
    }

    bool matches(const PrinterSendBinding &binding) const
    {
        return m_binding && *m_binding == binding;
    }

    void invalidate()
    {
        m_binding.reset();
        m_value.clear();
    }

private:
    std::optional<PrinterSendBinding> m_binding;
    std::string m_value;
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
