// libFuzzer target (M8.13): arbitrary bytes as a mod PNG must never crash or read out of bounds; an accepted image
// keeps the invariants the replacement checks rely on.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_png <corpus dir>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>

#include "oa4/content/png_decode.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    try {
        const auto png = oa4::content::decode_png(std::span(data, size), "fuzz.png");
        const auto& img = png.image;
        if (img.pixels.size() != std::size_t{img.width} * img.height || png.palette.size() > 256 ||
            png.alpha.size() > png.palette.size()) {
            __builtin_trap();
        }
    } catch (const std::exception&) {
        // rejected: fine
    }
    return 0;
}
