// libFuzzer target: arbitrary bytes must never crash the mod.json parser/validator.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_manifest tests/mods/manifests/good
// tests/mods/manifests/bad
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "oa4/mods/manifest.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const auto result = oa4::mods::parse_manifest(std::string_view{reinterpret_cast<const char*>(data), size});
    // Invariant: a manifest exists exactly when there are no errors.
    if (result.manifest.has_value() != result.errors.empty()) {
        __builtin_trap();
    }
    return 0;
}
