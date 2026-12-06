// libFuzzer target (M8.13): arbitrary bytes as a mod PNG must never crash or read out of bounds; an accepted image
// keeps the invariants the replacement checks rely on, and the header limits (PngExpect) hold.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_png <corpus dir>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>

#include "oa4/content/png_decode.hpp"

namespace {

// The fuzzer's own budget: a valid 4096 x 4096 RGBA file of 65 KB decodes to 128 MiB, which takes seconds in a
// sanitizer build and teaches the fuzzer nothing about the parser (the game passes such budgets too).
constexpr std::uint64_t kFuzzBudget = std::uint64_t{1} << 20;
constexpr std::uint64_t kSmallBudget = 4096;

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> bytes(data, size);
    oa4::content::DecodedPng png;
    try {
        png = oa4::content::decode_png(bytes, "fuzz.png", {.max_pixels = kFuzzBudget});
    } catch (const std::exception&) {
        return 0;  // rejected: fine
    }
    const auto& img = png.image;
    const std::uint64_t pixels = std::uint64_t{img.width} * img.height;
    const bool shape_ok = png.true_colour() ? (img.pixels.empty() && png.rgba.size() == pixels * 4)
                                            : (png.rgba.empty() && img.pixels.size() == pixels);
    if (!shape_ok || pixels == 0 || pixels > kFuzzBudget || png.palette.size() > 256 ||
        png.alpha.size() > png.palette.size()) {
        __builtin_trap();
    }
    // The same bytes with a small pixel budget and with the decoded size: accepted exactly when they fit.
    bool small_ok = true;
    try {
        (void)oa4::content::decode_png(bytes, "fuzz.png", {.max_pixels = kSmallBudget});
    } catch (const std::exception&) {
        small_ok = false;
    }
    if (small_ok != (pixels <= kSmallBudget)) {
        __builtin_trap();
    }
    try {
        (void)oa4::content::decode_png(bytes, "fuzz.png", {.width = img.width, .height = img.height});
    } catch (const std::exception&) {
        __builtin_trap();
    }
    return 0;
}
