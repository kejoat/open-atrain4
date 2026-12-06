// libFuzzer target (M9.12): arbitrary bytes decode into editor command sequences on the blank template
// (tests/editor/command_fuzz.hpp); every broken invariant traps with its description on stderr.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_editor_commands <corpus dir>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>

#include "../editor/command_fuzz.hpp"
#include "../sim/build_test_util.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const oa4::editor::Tables tables = [] {
        oa4::editor::Tables t;
        t.transport = oa4::sim::test::make_build_tables();
        return t;
    }();
    if (size == 0) {
        return 0;
    }
    // The first byte picks the mode: raw edits on or off (bit 0), the unlimited catalogue on or off at the start (bit
    // 1).
    const oa4::editor::fuzz::Options options{
        .raw = (data[0] & 1U) != 0, .max_ops = 96, .validate_every = 0, .unlimited = (data[0] & 2U) != 0};
    if (const auto failure = oa4::editor::fuzz::run_case(std::span(data + 1, size - 1), tables, options)) {
        std::fprintf(stderr, "editor invariant broken: %s\n", failure->c_str());
        __builtin_trap();
    }
    return 0;
}
