// libFuzzer target: arbitrary bytes as a FLI/FLC animation (a news animation of the data folder or a mod's) must never
// crash; every frame record is applied with both chunk sets and the canvas keeps its size.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_flic <corpus dir>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <vector>

#include "oa4/formats/flic.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    try {
        const oa4::formats::Flic flic =
            oa4::formats::read_flic(std::vector<std::uint8_t>(data, data + size), "fuzz.flc");
        for (const auto set : {oa4::formats::FlicChunkSet::all, oa4::formats::FlicChunkSet::artdink}) {
            oa4::formats::FlicDecoder decoder(flic, set);
            for (std::size_t i = 0; i < flic.frames.size(); ++i) {
                try {
                    static_cast<void>(decoder.apply(i));
                } catch (const std::exception&) {
                    // a malformed chunk: the next frame is still decoded
                }
                if (decoder.pixels().size() != std::size_t{flic.width} * flic.height) {
                    __builtin_trap();
                }
            }
        }
    } catch (const std::exception&) {
        // rejected: fine
    }
    return 0;
}
