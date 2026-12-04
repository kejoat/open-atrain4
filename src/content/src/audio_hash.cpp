#include "audio_hash.hpp"

#include <algorithm>

#include "oa4/core/sha256.hpp"

namespace oa4::content::detail {

namespace {
constexpr std::uint32_t kSectorsPerChunk = 446;  // ~1 MiB of PCM
}

void read_audio_track(const formats::DiscImage& disc, const formats::Track& track, const ChunkSink& sink,
                      const ProgressFn& progress) {
    const std::string item = "track " + std::to_string(track.number);
    const std::uint64_t total = std::uint64_t{track.length} * formats::kRawSectorSize;
    for (std::uint32_t first = 0; first < track.length;) {
        const std::uint32_t n = std::min(kSectorsPerChunk, track.length - first);
        if (progress) {
            progress("audio", item, std::uint64_t{first} * formats::kRawSectorSize, total);
        }
        const auto pcm = disc.read_audio(track.number, first, n);
        sink(pcm);
        first += n;
    }
}

std::string audio_pcm_sha256(const formats::DiscImage& disc, const formats::Track& track, const ProgressFn& progress) {
    Sha256 h;
    read_audio_track(disc, track, [&](std::span<const std::uint8_t> chunk) { h.update(chunk); }, progress);
    return to_hex(h.finish());
}

}  // namespace oa4::content::detail
