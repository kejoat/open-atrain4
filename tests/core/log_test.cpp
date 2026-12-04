#include "oa4/core/log.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

namespace {

using oa4::log::Level;

oa4::log::Config test_config(std::string levels) {
    oa4::log::Config config;
    config.levels = std::move(levels);
    config.read_env = false;  // OPENA4_LOG of the developer must not change test results
    config.recent_capacity = 16;
    return config;
}

void log_from_helper(int value) {
    OA4_LOG_INFO("test", "helper value {}", value);
}

}  // namespace

TEST_CASE("parse_level accepts names case-insensitively", "[core][log]") {
    CHECK(oa4::log::parse_level("trace") == Level::trace);
    CHECK(oa4::log::parse_level("DEBUG") == Level::debug);
    CHECK(oa4::log::parse_level(" Info ") == Level::info);
    CHECK(oa4::log::parse_level("warning") == Level::warn);
    CHECK(oa4::log::parse_level("critical") == Level::fatal);
    CHECK(oa4::log::parse_level("off") == Level::off);
    CHECK(!(oa4::log::parse_level("loud").has_value()));
    CHECK(!(oa4::log::parse_level("").has_value()));
    CHECK(oa4::log::to_string(Level::fatal) == "FATAL");
}

TEST_CASE("parse_level_spec splits default and module levels", "[core][log]") {
    const auto parsed = oa4::log::parse_level_spec("info, sim=trace ,render=warn,");
    REQUIRE(parsed.has_value());
    const oa4::log::LevelSpec spec = parsed.value_or(oa4::log::LevelSpec{});
    CHECK(spec.default_level == Level::info);
    REQUIRE(spec.modules.size() == 2);
    CHECK(spec.modules[0] == std::pair<std::string, Level>{"sim", Level::trace});
    CHECK(spec.modules[1] == std::pair<std::string, Level>{"render", Level::warn});

    const auto empty = oa4::log::parse_level_spec("");
    REQUIRE(empty.has_value());
    CHECK(empty.value_or(oa4::log::LevelSpec{.default_level = Level::off}).default_level == std::nullopt);

    std::string error;
    CHECK(!(oa4::log::parse_level_spec("info,sim=loud", &error).has_value()));
    CHECK(error.find("'loud'") != std::string::npos);
    CHECK(error.find("info,sim=loud") != std::string::npos);
    CHECK(!(oa4::log::parse_level_spec("=debug", &error).has_value()));
    CHECK(!(oa4::log::parse_level_spec("bad name=debug", &error).has_value()));
}

TEST_CASE("per-module levels are applied and merged at runtime", "[core][log]") {
    REQUIRE(oa4::log::init(test_config("warn,sim=trace")));
    CHECK(oa4::log::level("sim") == Level::trace);
    CHECK(oa4::log::level("render") == Level::warn);
    CHECK(oa4::log::module("sim").enabled(Level::trace));
    CHECK(!(oa4::log::module("render").enabled(Level::trace)));  // below sink and ring level

    REQUIRE(oa4::log::set_levels("render=debug"));
    CHECK(oa4::log::level("render") == Level::debug);
    CHECK(oa4::log::level("sim") == Level::trace);   // untouched
    CHECK(oa4::log::level("other") == Level::warn);  // default unchanged

    std::string error;
    CHECK(!(oa4::log::set_levels("error,sim=nonsense", &error)));
    CHECK(oa4::log::level("other") == Level::warn);  // invalid spec changes nothing
    CHECK(!(error.empty()));
}

TEST_CASE("ring buffer keeps the last lines in order, including levels below the sink level", "[core][log]") {
    auto config = test_config("info");
    config.recent_capacity = 4;
    config.recent_level = Level::debug;
    REQUIRE(oa4::log::init(config));
    for (int i = 0; i < 5; ++i) {
        OA4_LOG_INFO("test", "line {}", i);
    }
    OA4_LOG_DEBUG("test", "debug line");  // below the sink level, recorded by the ring
    OA4_LOG_TRACE("test", "trace line");  // below the ring level: not even formatted

    const auto lines = oa4::log::recent_lines();
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].ends_with("line 2"));
    CHECK(lines[1].ends_with("line 3"));
    CHECK(lines[2].ends_with("line 4"));
    CHECK(lines[3].ends_with("debug line"));
    CHECK(lines[3].find(" DEBUG ") != std::string::npos);
}

TEST_CASE("formatted lines carry level, module, thread and source location", "[core][log]") {
    REQUIRE(oa4::log::init(test_config("info")));
    log_from_helper(42);
    const auto lines = oa4::log::recent_lines();
    REQUIRE(!(lines.empty()));
    const std::string& line = lines.back();
    INFO(line);
    CHECK(line.find(" INFO  [test] t" + std::to_string(oa4::log::thread_id()) + " ") != std::string::npos);
    CHECK(line.find("log_from_helper (") != std::string::npos);
    CHECK(line.find("log_test.cpp:") != std::string::npos);
    CHECK(line.ends_with("helper value 42"));
    CHECK(line.find('Z') == 23);  // "2026-12-04 13:45:12.123Z"
}

TEST_CASE("function names and source paths are shortened", "[core][log]") {
    using oa4::log::detail::short_function_name;
    CHECK(short_function_name("void oa4::sim::Train::tick(int) const") == "oa4::sim::Train::tick");
    CHECK(short_function_name("std::vector<int> oa4::f<std::pair<int, int>>(T) [with T = int]") ==
          "oa4::f<std::pair<int, int>>");
    CHECK(short_function_name("void (anonymous namespace)::run(int)") == "(anonymous namespace)::run");
    CHECK(short_function_name("void __cdecl `anonymous-namespace'::run(int)") == "`anonymous-namespace'::run");
    CHECK(short_function_name("auto Foo::operator()(int) const") == "Foo::operator()");
    CHECK(short_function_name("void __cdecl ns::f::<lambda_1>::operator ()(void) const") ==
          "ns::f::<lambda_1>::operator ()");
    CHECK(short_function_name("main") == "main");

    const std::string_view relative = oa4::log::detail::relative_source_path(__FILE__);
    INFO(relative);
    CHECK(relative.starts_with("tests"));
    CHECK(relative.ends_with("log_test.cpp"));
}
