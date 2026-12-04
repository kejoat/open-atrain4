#pragma once
// Internal: streaming the PCM of a CD-audio track.
#include <cstdint>
#include <span>
#include <string>

#include "oa4/content/identify.hpp"
#include "oa4/content/source.hpp"
#include "oa4/formats/disc_image.hpp"

namespace oa4::content::detail {

// Reads the whole track (INDEX 01 to its end) in chunks of about 1 MiB.
void read_audio_track(const formats::DiscImage& disc, const formats::Track& track, const ChunkSink& sink,
                      const ProgressFn& progress = {});
// SHA-256 of the track's raw PCM (16-bit little-endian stereo).
[[nodiscard]] std::string audio_pcm_sha256(const formats::DiscImage& disc, const formats::Track& track,
                                           const ProgressFn& progress = {});

}  // namespace oa4::content::detail
