// Seeded command fuzzing of the map editor (roadmap M9.12): random byte strings drive command_fuzz.hpp, which checks
// the editor's invariants after every operation (refusals change nothing, undo / redo / rollback hit the recorded
// states, DC = recount, journal replay, written set round trip, no format errors from the tools). Deterministic, so CI
// and the sanitizer builds (linux-clang-sanitize, windows-asan) run the same cases; the libFuzzer target
// tests/fuzz/editor_commands_fuzz.cpp explores further. A failing seed prints the operation that broke an invariant.
#include "command_fuzz.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"

namespace {

oa4::editor::Tables tables() {
    oa4::editor::Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

std::vector<std::uint8_t> bytes(std::uint64_t seed, std::size_t n) {
    std::vector<std::uint8_t> v(n);
    std::uint64_t x = seed * 0x9E3779B97F4A7C15ULL + 1;
    for (auto& b : v) {
        x ^= x << 13U;
        x ^= x >> 7U;
        x ^= x << 17U;
        b = static_cast<std::uint8_t>(x >> 32U);
    }
    return v;
}

// OA4_EDITOR_FUZZ_CASES=n runs n seeds per mode instead of the CI default (local deep runs).
std::uint64_t cases(std::uint64_t fallback) {
    std::string value;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, "OA4_EDITOR_FUZZ_CASES") == 0 && raw != nullptr) {
        value = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv("OA4_EDITOR_FUZZ_CASES")) {  // NOLINT(concurrency-mt-unsafe)
        value = v;
    }
#endif
    try {
        return value.empty() ? fallback : std::stoull(value);
    } catch (const std::exception&) {
        return fallback;
    }
}

}  // namespace

TEST_CASE("command fuzzing: random tool sequences keep every invariant", "[editor][fuzz]") {
    const auto t = tables();
    for (std::uint64_t seed = 1; seed <= cases(8); ++seed) {
        const auto input = bytes(seed, 1200);
        const auto failure = oa4::editor::fuzz::run_case(input, t, {.raw = false, .max_ops = 80});
        INFO("seed " << seed << ": " << failure.value_or("ok"));
        CHECK_FALSE(failure.has_value());
    }
}

TEST_CASE("command fuzzing: random sequences with raw edits keep every invariant", "[editor][fuzz]") {
    const auto t = tables();
    for (std::uint64_t seed = 101; seed < 101 + cases(6); ++seed) {
        const auto input = bytes(seed, 1200);
        const auto failure = oa4::editor::fuzz::run_case(input, t, {.raw = true, .max_ops = 80, .validate_every = 40});
        INFO("seed " << seed << ": " << failure.value_or("ok"));
        CHECK_FALSE(failure.has_value());
    }
}

TEST_CASE("command fuzzing: random sequences with the unlimited catalogue keep every invariant",
          "[editor][fuzz][m916]") {
    const auto t = tables();
    for (std::uint64_t seed = 201; seed < 201 + cases(6); ++seed) {
        const auto input = bytes(seed, 1200);
        const auto failure =
            oa4::editor::fuzz::run_case(input, t, {.raw = (seed % 2) == 0, .max_ops = 80, .unlimited = true});
        INFO("seed " << seed << ": " << failure.value_or("ok"));
        CHECK_FALSE(failure.has_value());
    }
}
