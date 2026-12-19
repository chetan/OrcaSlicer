#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "slic3r/GUI/RemoteAPI/PrinterSend.hpp"
#include "libslic3r/Config.hpp"
#include "test_utils.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/fstream.hpp>

#include <nlohmann/json.hpp>

#include <optional>
#include <string>

using namespace Slic3r;
using namespace Slic3r::GUI::RemoteAPI;

TEST_CASE("A printer send only starts when the two boolean flags are true", "[PrinterSend]")
{
    const auto upload = PrinterSendRequest::parse(R"({"filename":"part.gcode"})");
    REQUIRE(upload.error == nullptr);
    CHECK_FALSE(upload.start_print);
    CHECK_FALSE(upload.requires_token());
    CHECK(upload.filename == "part.gcode");

    const auto confirm_only = PrinterSendRequest::parse(R"({"filename":"part.gcode","confirm_start":true})");
    REQUIRE(confirm_only.error == nullptr);
    CHECK_FALSE(confirm_only.start_print);

    const auto start = PrinterSendRequest::parse(R"({"filename":"part.gcode","start_print":true,"confirm_start":true})");
    REQUIRE(start.error == nullptr);
    CHECK(start.start_print);
    CHECK(start.requires_token());
    CHECK_FALSE(start.submission_token.has_value());

    const std::string unconfirmed = GENERATE(R"({"filename":"part.gcode","start_print":true})",
                                            R"({"filename":"part.gcode","start_print":true,"confirm_start":false})",
                                            R"({"filename":"part.gcode","start_print":true,"submission_token":17})");
    const auto rejected = PrinterSendRequest::parse(unconfirmed);
    REQUIRE(rejected.error != nullptr);
    CHECK(std::string(rejected.error) == "start_confirmation_required");
}

TEST_CASE("A printer send rejects ambiguous or unexpected request fields", "[PrinterSend]")
{
    const std::string body = GENERATE(R"([])", R"(null)",
        R"({"filename":"part.gcode","start_print":"true","confirm_start":true})",
        R"({"filename":"part.gcode","start_print":true,"confirm_start":1})",
        R"({"filename":"part.gcode","start_print":true,"confirm_start":false,"confirm_start":true})",
        R"({"filename":"part.gcode","submission_token":17})",
        R"({"filename":"part.gcode","submission_token":"one","submission_token":"two"})",
        R"({"filename":"part.gcode","path":"/tmp/part.gcode"})",
        R"({"filename":"part.gcode","host":"http://example.invalid"})");
    const auto request = PrinterSendRequest::parse(body);
    REQUIRE(request.error != nullptr);
    CHECK(std::string(request.error) == "bad_request");
}

TEST_CASE("A printer send requires a plain G-code basename", "[PrinterSend]")
{
    const std::string filename = GENERATE(as<std::string>{}, "", ".gcode", "part.3mf", "part.gcode.3mf", "part..gcode", "bad name.gcode",
        "../part.gcode", "dir/part.gcode", "/part.gcode", "C:\\part.gcode", "dir\\part.gcode", "part:stream.gcode",
        "part%2Ffile.gcode", "part\".gcode", "part\n.gcode", std::string(123, 'p') + ".gcode");
    nlohmann::json body = {{"filename", filename}};
    const auto request = PrinterSendRequest::parse(body.dump());
    REQUIRE(request.error != nullptr);
    CHECK(std::string(request.error) == "bad_filename");
}

TEST_CASE("An upload-only request is guarded when it supplies a submission token", "[PrinterSend]")
{
    const auto upload = PrinterSendRequest::parse(R"({"filename":"part.gcode","submission_token":"opaque"})");
    REQUIRE(upload.error == nullptr);
    CHECK_FALSE(upload.start_print);
    CHECK(upload.requires_token());
    CHECK(upload.submission_token == std::optional<std::string>("opaque"));
}

TEST_CASE("A submission token stays stable until a successful enqueue consumes it", "[PrinterSend]")
{
    PrinterSendToken token;
    PrinterSendBinding binding;
    int issued = 0;
    auto generate = [&] { return "opaque-" + std::to_string(++issued); };
    const std::string initial = token.issue(binding, generate);
    REQUIRE(initial == "opaque-1");
    CHECK(token.issue(binding, generate) == initial);
    CHECK(token.accepts(initial));
    CHECK(token.matches(binding));
    CHECK_FALSE(token.accepts(std::nullopt));
    CHECK_FALSE(token.accepts(std::string("wrong")));

    token.invalidate(); // What the endpoint does only once it has enqueued the guarded send.
    CHECK_FALSE(token.accepts(initial));
    CHECK(token.issue(binding, generate) == "opaque-2");
    CHECK_FALSE(token.accepts(initial));
}

TEST_CASE("A submission token binds the active printer, plate and slice generation", "[PrinterSend]")
{
    PrinterSendBinding original;
    original.preset = "Printer A";
    original.printer_config.set_key_value("print_host", new ConfigOptionString("localhost:3030"));
    original.printer_config.set_key_value("printhost_apikey", new ConfigOptionString("fake-key"));
    original.plate_index = 1;
    original.slice_id = 41;
    original.source = "plate_1.gcode";
    original.file = {1, 100, 2000, 300, 0, 301, 0};

    PrinterSendToken token;
    token.issue(original, [] { return "previous"; });
    PrinterSendBinding current = original;
    SECTION("Printer preset changes") { current.preset = "Printer B"; }
    SECTION("Printer destination changes") { current.printer_config.set_key_value("print_host", new ConfigOptionString("localhost:3031")); }
    SECTION("Printer credentials change") { current.printer_config.set_key_value("printhost_apikey", new ConfigOptionString("different-key")); }
    SECTION("Printer settings change") { current.printer_config.set_key_value("gcode_flavor", new ConfigOptionEnum<GCodeFlavor>(gcfKlipper)); }
    SECTION("Selected plate changes") { ++current.plate_index; }
    SECTION("Bed type changes") { current.bed_type = btPC; }
    SECTION("Plate is resliced into the same file") { ++current.slice_id; }
    SECTION("Slice file changes") { ++current.file.changed_ns; }
    SECTION("Another file takes the same path") { ++current.file.file_id; }

    CHECK_FALSE(token.matches(current));
    CHECK(token.issue(current, [] { return "current"; }) == "current");
    CHECK_FALSE(token.accepts(std::string("previous")));
}

TEST_CASE("Replacing a G-code file changes its generation even if its length and timestamp match", "[PrinterSend]")
{
    namespace fs = boost::filesystem;
    const ScopedTemporaryFile original(".gcode");
    const ScopedTemporaryFile replacement(".gcode");
    fs::ofstream(original.path()) << "; same size\n";
    fs::ofstream(replacement.path()) << "; different\n";
    const auto generation = PrinterSendFileGeneration::read(original.path());
    REQUIRE(generation.has_value());

    fs::last_write_time(replacement.path(), fs::last_write_time(original.path()));
    fs::remove(original.path());
    fs::rename(replacement.path(), original.path());
    const auto replaced = PrinterSendFileGeneration::read(original.path());
    REQUIRE(replaced.has_value());
    CHECK(generation->size == replaced->size);
    CHECK_FALSE(*generation == *replaced);
}

TEST_CASE("A printer send timeout can cancel only before the enqueue is claimed", "[PrinterSend]")
{
    PrinterSendCommit commit;
    SECTION("HTTP timeout wins") {
        REQUIRE(commit.cancel());
        CHECK_FALSE(commit.claim());
    }
    SECTION("The GUI claims the enqueue first") {
        REQUIRE(commit.claim());
        CHECK_FALSE(commit.cancel());
        CHECK_FALSE(commit.claim());
    }
}
