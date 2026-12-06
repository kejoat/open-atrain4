// In-process parts of the crash handler (report writing without crashing, support bundle). Real crashes are tested
// end-to-end through openA4-cli selftest-crash (tests/cli/check_crash_report.cmake).
#include "oa4/core/crash.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "oa4/core/log.hpp"

namespace {

namespace fs = std::filesystem;

// Scratch folder below the test working directory (the build folder), emptied first.
fs::path scratch(const std::string& name) {
    const fs::path dir = oa4::test::unique_root("oa4-test-tmp", fs::current_path()) / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::string read_file(const fs::path& path) {
    std::ifstream in{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

}  // namespace

TEST_CASE("write_report contains reason, scopes, recent lines and app info", "[core][crash]") {
    const fs::path dir = scratch("crash-report");
    oa4::log::Config config;
    config.read_env = false;
    config.levels = "info";
    REQUIRE(oa4::log::init(config));
    REQUIRE(oa4::crash::install({.report_dir = dir / "reports", .app_info = [] {
                                     return oa4::crash::AppInfo{{"edition", "test"}, {"cash", "4711"}};
                                 }}));
    CHECK(oa4::crash::report_dir() == fs::absolute(dir / "reports"));

    OA4_LOG_SCOPE("Outer", "map={}", "TEST.MAP");
    OA4_LOG_SCOPE("Inner", "x={} y={}", 5, 9);
    OA4_LOG_INFO("test", "before the report");
    OA4_LOG_DEBUG("test", "debug before the report");
    const fs::path report = oa4::crash::write_report("test reason 123");
    REQUIRE(!(report.empty()));
    REQUIRE(fs::exists(report));
    CHECK(report.filename().string().starts_with("crash-"));

    const std::string text = read_file(report);
    INFO(text);
    CHECK(text.find("reason:   test reason 123") != std::string::npos);
    CHECK(text.find("#0 Outer [map=TEST.MAP]") != std::string::npos);
    CHECK(text.find("#1 Inner [x=5 y=9]") != std::string::npos);
    CHECK(text.find("before the report") != std::string::npos);
    CHECK(text.find("debug before the report") != std::string::npos);
    CHECK(text.find("cash: 4711") != std::string::npos);
    CHECK(text.find("== End of report ==") != std::string::npos);

    // A second report in the same second gets its own file.
    const fs::path second = oa4::crash::write_report("second");
    REQUIRE(!(second.empty()));
    CHECK(second != report);
}

TEST_CASE("support bundle collects logs, reports and extra files", "[core][crash]") {
    const fs::path dir = scratch("support-bundle");
    oa4::log::Config config;
    config.read_env = false;
    config.file = dir / "logs" / "openA4.log";
    REQUIRE(oa4::log::init(config));
    OA4_LOG_INFO("test", "line for the bundle");
    REQUIRE(oa4::crash::install({.report_dir = dir / "logs"}));
    REQUIRE(!(oa4::crash::write_report("bundle test").empty()));
    {
        std::ofstream extra{dir / "settings.ini"};
        extra << "scale=2\n";
    }
    const std::vector<fs::path> extras{dir / "settings.ini", dir / "does-not-exist.cfg"};

    const fs::path bundle = oa4::crash::write_support_bundle(dir / "out", extras);
    REQUIRE(!(bundle.empty()));
    CHECK(fs::exists(bundle / "logs" / "openA4.log"));
    CHECK(fs::exists(bundle / "extra" / "1-settings.ini"));
    bool has_report = false;
    for (const auto& entry : fs::directory_iterator(bundle / "crash")) {
        has_report = has_report || entry.path().filename().string().starts_with("crash-");
    }
    CHECK(has_report);
    const std::string manifest = read_file(bundle / "manifest.txt");
    INFO(manifest);
    CHECK(manifest.find("missing: ") != std::string::npos);
    CHECK(manifest.find("does-not-exist.cfg") != std::string::npos);
    CHECK(read_file(bundle / "logs" / "openA4.log").find("line for the bundle") != std::string::npos);
    oa4::log::shutdown();  // release the log file before the next test removes the folder
}

TEST_CASE("support bundle lists the app info (e.g. the active mods)", "[core][crash]") {
    const fs::path dir = scratch("support-bundle-info");
    REQUIRE(oa4::crash::install({.report_dir = dir / "crash", .app_info = [] {
                                     return oa4::crash::AppInfo{{"mods.active[1]", "demo 1.2.0 sha256:ab running"}};
                                 }}));
    const fs::path bundle = oa4::crash::write_support_bundle(dir / "out");
    REQUIRE(!(bundle.empty()));
    const std::string manifest = read_file(bundle / "manifest.txt");
    INFO(manifest);
    CHECK(manifest.find("[app info]\nmods.active[1]: demo 1.2.0 sha256:ab running\n") != std::string::npos);
    REQUIRE(oa4::crash::install({.report_dir = dir / "crash"}));  // no provider: the section says so
    CHECK(read_file(oa4::crash::write_support_bundle(dir / "out2") / "manifest.txt").find("(no provider installed)") !=
          std::string::npos);
    // Extra lines of the caller (the CLI's installed mods) follow the provider's, or stand alone without one.
    const oa4::crash::AppInfo extra{{"mods.installed[1]", "demo 1.2.0 sha256:ab (demo; on, load order 1)"}};
    const std::string alone =
        read_file(oa4::crash::write_support_bundle(dir / "out3", {}, nullptr, extra) / "manifest.txt");
    INFO(alone);
    CHECK(alone.find("[app info]\nmods.installed[1]: demo 1.2.0 sha256:ab (demo; on, load order 1)\n") !=
          std::string::npos);
    CHECK(alone.find("(no provider installed)") == std::string::npos);
}

// Security re-review (M8.13) R11: the bundle's text files show the home folder (it holds the user name) as "~".
TEST_CASE("support bundle hides the home folder in its text files", "[core][crash][security]") {
    using oa4::crash::hide_home_folder;
    CHECK(hide_home_folder(R"(open 'C:\Users\Jane Doe\OpenA4\x.log' and C:/Users/Jane Doe/y)",
                           R"(C:\Users\Jane Doe)") == R"(open '~\OpenA4\x.log' and ~/y)");
    CHECK(hide_home_folder(R"({"path": "C:\Users\Jane\a"})", R"(C:\Users\Jane)") == R"({"path": "~\a"})");
    CHECK(hide_home_folder("/home/jane/.local/share/x and /home/janet", "/home/jane") ==
          "~/.local/share/x and /home/janet");
    CHECK(hide_home_folder("nothing here", "") == "nothing here");
#if defined(_WIN32)
    CHECK(hide_home_folder(R"(c:\users\jane\x)", R"(C:\Users\Jane)") == R"(~\x)");
#endif

    const std::string home = oa4::crash::home_folder();
    if (home.empty()) {
        SKIP("no home folder in the environment");
    }
    const fs::path dir = scratch("support-bundle-home");
    oa4::log::Config config;
    config.read_env = false;
    config.file = dir / "logs" / "openA4.log";
    REQUIRE(oa4::log::init(config));
    OA4_LOG_INFO("test", "the user's folder is '{}'", home);
    const fs::path bundle = oa4::crash::write_support_bundle(dir / "out");
    oa4::log::shutdown();
    REQUIRE(!(bundle.empty()));
    const std::string copy = read_file(bundle / "logs" / "openA4.log");
    CHECK(copy.find("the user's folder is '~'") != std::string::npos);
    CHECK(copy.find(home) == std::string::npos);
}
