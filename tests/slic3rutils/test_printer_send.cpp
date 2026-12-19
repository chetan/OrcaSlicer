#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "slic3r/GUI/RemoteAPI/PrinterSend.hpp"

#include <nlohmann/json.hpp>

#include <string>

using namespace Slic3r::GUI::RemoteAPI;

TEST_CASE("A printer send only starts when the two boolean flags are true", "[PrinterSend]")
{
    const auto upload = PrinterSendRequest::parse(R"({"filename":"part.gcode"})");
    REQUIRE(upload.error == nullptr);
    CHECK_FALSE(upload.start_print);
    CHECK(upload.filename == "part.gcode");

    const auto confirm_only = PrinterSendRequest::parse(R"({"filename":"part.gcode","confirm_start":true})");
    REQUIRE(confirm_only.error == nullptr);
    CHECK_FALSE(confirm_only.start_print);

    const auto start = PrinterSendRequest::parse(R"({"filename":"part.gcode","start_print":true,"confirm_start":true})");
    REQUIRE(start.error == nullptr);
    CHECK(start.start_print);

    const std::string unconfirmed = GENERATE(R"({"filename":"part.gcode","start_print":true})",
                                            R"({"filename":"part.gcode","start_print":true,"confirm_start":false})");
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
