// libFuzzer target (M8.13): arbitrary bytes as a mod WAV sound must never crash; an accepted sound has 1 or 2
// channels, a sample rate and whole frames.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_wav <corpus dir>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>

#include "oa4/formats/wav.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    try {
        const auto sound = oa4::formats::read_wav(std::span(data, size), "fuzz.wav");
        if (sound.channels < 1 || sound.channels > 2 || sound.sample_rate == 0 ||
            sound.samples.size() % sound.channels != 0) {
            __builtin_trap();
        }
    } catch (const std::exception&) {
        // rejected: fine
    }
    return 0;
}
