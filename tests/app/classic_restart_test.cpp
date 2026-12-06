// KLASS. STARTEN: the arguments of the restarted run and their Windows command line (ui.md 5.3).
#include "oa4/app/classic_restart.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "oa4/platform/restart.hpp"

using Args = std::vector<std::string>;

TEST_CASE("classic restart: the run's arguments plus --classic and --no-intro", "[app][classic]") {
    using oa4::app::classic_restart_arguments;
    CHECK(classic_restart_arguments(Args{}) == Args{"--classic", "--no-intro"});
    // Paths with spaces and other options stay as they are, in their order.
    CHECK(classic_restart_arguments(Args{"--data", "C:\\Games\\A IV Data", "--user-dir=D:/my saves", "--fullscreen",
                                         "--log-level", "info,app=debug"}) ==
          Args{"--data", "C:\\Games\\A IV Data", "--user-dir=D:/my saves", "--fullscreen", "--log-level",
               "info,app=debug", "--classic", "--no-intro"});
    // One-shot start options go, with their values in both spellings; --classic / --no-intro are not doubled.
    CHECK(classic_restart_arguments(Args{"--new-game", "2", "--load=3", "--no-intro", "--speed", "40", "--press",
                                         "bank", "--shot", "out dir/a.png", "--frames=9", "--bench-frames", "5",
                                         "--save-slot", "1", "--classic", "--zoom", "2"}) ==
          Args{"--speed", "40", "--zoom", "2", "--classic", "--no-intro"});
    // A value that only looks like a one-shot option is kept when it belongs to another option.
    CHECK(classic_restart_arguments(Args{"--data", "--frames-folder"}) ==
          Args{"--data", "--frames-folder", "--classic", "--no-intro"});
}

TEST_CASE("classic restart: Windows command-line quoting round-trips CommandLineToArgvW", "[app][classic]") {
    using oa4::platform::quote_windows_argument;
    CHECK(quote_windows_argument("--classic") == "--classic");
    CHECK(quote_windows_argument("C:\\Games\\A4") == "C:\\Games\\A4");  // backslashes alone are literal
    CHECK(quote_windows_argument("") == "\"\"");
    CHECK(quote_windows_argument("C:\\Program Files\\A IV") == "\"C:\\Program Files\\A IV\"");
    CHECK(quote_windows_argument("C:\\my dir\\") == "\"C:\\my dir\\\\\"");  // doubled before the closing quote
    CHECK(quote_windows_argument("say \"hi\"") == "\"say \\\"hi\\\"\"");
    CHECK(quote_windows_argument("a\\\"b") == "\"a\\\\\\\"b\"");  // a\"b: backslash doubled, quote escaped
    CHECK(quote_windows_argument("tab\there") == "\"tab\there\"");
    CHECK(quote_windows_argument("M\xC3\xBCnchen Karte") == "\"M\xC3\xBCnchen Karte\"");  // UTF-8 untouched

    const Args args = oa4::app::classic_restart_arguments(Args{"--data", "D:\\A4 Daten\\", "--fps=30"});
    CHECK(oa4::platform::windows_command_line("C:\\Program Files\\OpenA4\\openA4.exe", args) ==
          "\"C:\\Program Files\\OpenA4\\openA4.exe\" --data \"D:\\A4 Daten\\\\\" --fps=30 --classic --no-intro");
}
