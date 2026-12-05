// libFuzzer target (M8.16): `mod check` runs the Lua lint over every file of a mod before anything is loaded, so
// arbitrary bytes must never crash or hang it. Invariants: findings are in source order with valid line numbers and
// at most one per rule and line; both contexts give a result.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_lua_lint <corpus dir> (seed: examples/mods/*/scripts)
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "oa4/scripting/lua_lint.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace oa4::scripting;
    const std::string_view source(reinterpret_cast<const char*>(data), size);
    std::size_t lines = 1;
    for (const char c : source) {
        lines += c == '\n' ? 1U : 0U;
    }
    for (const Context context : {Context::sim, Context::ui}) {
        const LintResult r = lint_lua(source, context);
        int last_line = 0;
        std::string_view last_rule;
        for (const LintFinding& f : r.findings) {
            if (f.line < 1 || static_cast<std::size_t>(f.line) > lines || f.line < last_line || f.rule.empty() ||
                (f.line == last_line && f.rule == last_rule)) {
                __builtin_trap();
            }
            last_line = f.line;
            last_rule = f.rule;
        }
        for (const TextKeyUse& k : r.text_keys) {
            if (k.line < 1 || static_cast<std::size_t>(k.line) > lines) {
                __builtin_trap();
            }
        }
    }
    return 0;
}
