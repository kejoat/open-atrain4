// libFuzzer target: arbitrary bytes as a MUX video (CD media files a player imports) must never crash; an accepted
// file decodes every frame or throws FormatError, and the picture keeps its size.
// Build: cmake -DOPENA4_BUILD_FUZZERS=ON with clang; run: fuzz_mux <corpus dir>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <vector>

#include "oa4/formats/mux.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    try {
        const auto file = oa4::formats::read_mux(std::vector<std::uint8_t>(data, data + size), "fuzz.mux");
        const auto audio = oa4::formats::mux_audio(file);
        (void)audio;
        oa4::formats::MuxDecoder dec(file);
        const std::size_t pixels = std::size_t{file.header.width} * file.header.height;
        while (dec.next_frame()) {
            if (dec.pixels().size() != pixels) {
                __builtin_trap();
            }
        }
    } catch (const std::exception&) {
        // rejected: fine
    }
    return 0;
}
