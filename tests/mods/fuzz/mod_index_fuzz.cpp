// libFuzzer target: arbitrary bytes must never crash the mod index parser (index.json) or the minisign file parsers.
// In the game the index is parsed only after its signature was verified, but the parser must still hold if a key leaks
// or a publisher makes a mistake (design docs/design/mod-index.md section 7).
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_mod_index <corpus folder>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "oa4/mods/minisign.hpp"
#include "oa4/mods/mod_index.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view text{reinterpret_cast<const char*>(data), size};
    const auto result = oa4::mods::parse_mod_index(text);
    // Invariants: an index exists exactly when there are no errors; an accepted index is written back to text that
    // parses again to the same text (write is canonical), within the limits.
    if (result.index.has_value() != result.errors.empty()) {
        __builtin_trap();
    }
    if (result.index) {
        const std::string written = oa4::mods::write_mod_index(*result.index);
        const auto again = oa4::mods::parse_mod_index(written);
        // (Pretty printing can push a compact index over the size limit; only then may the second parse fail.)
        if (written.size() <= oa4::mods::kMaxIndexBytes &&
            (!again.index || oa4::mods::write_mod_index(*again.index) != written)) {
            __builtin_trap();
        }
        if (result.index->mods.size() > oa4::mods::kMaxIndexMods) {
            __builtin_trap();
        }
    }
    std::string error;
    if (const auto sig = oa4::mods::parse_minisign_signature(text, error)) {
        if (oa4::mods::parse_minisign_signature(oa4::mods::format_minisign_signature(*sig, "x"), error) ==
            std::nullopt) {
            __builtin_trap();
        }
    }
    (void)oa4::mods::parse_minisign_public_key(text, error);
    return 0;
}
