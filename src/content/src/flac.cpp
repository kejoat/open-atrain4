#include "oa4/content/flac.hpp"

#include <FLAC/stream_decoder.h>
#include <FLAC/stream_encoder.h>

#include <algorithm>
#include <memory>
#include <string>

#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"

namespace oa4::content {

namespace {

constexpr std::uint32_t kChannels = 2;
constexpr std::uint32_t kBits = 16;
constexpr std::uint32_t kFramesPerCall = 4096;

struct EncoderDeleter {
    void operator()(FLAC__StreamEncoder* e) const noexcept { FLAC__stream_encoder_delete(e); }
};
struct DecoderDeleter {
    void operator()(FLAC__StreamDecoder* d) const noexcept { FLAC__stream_decoder_delete(d); }
};

// In-memory output with seek support (libFLAC rewrites STREAMINFO at the end).
struct MemoryOut {
    std::vector<std::uint8_t> bytes;
    std::size_t pos = 0;
};

FLAC__StreamEncoderWriteStatus write_cb(const FLAC__StreamEncoder* /*enc*/, const FLAC__byte* buffer, size_t bytes,
                                        std::uint32_t /*samples*/, std::uint32_t /*frame*/, void* client) {
    auto& out = *static_cast<MemoryOut*>(client);
    if (out.pos + bytes > out.bytes.size()) {
        out.bytes.resize(out.pos + bytes);
    }
    std::copy_n(buffer, bytes, out.bytes.begin() + static_cast<std::ptrdiff_t>(out.pos));
    out.pos += bytes;
    return FLAC__STREAM_ENCODER_WRITE_STATUS_OK;
}

FLAC__StreamEncoderSeekStatus seek_cb(const FLAC__StreamEncoder* /*enc*/, FLAC__uint64 offset, void* client) {
    auto& out = *static_cast<MemoryOut*>(client);
    if (offset > out.bytes.size()) {
        return FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR;
    }
    out.pos = static_cast<std::size_t>(offset);
    return FLAC__STREAM_ENCODER_SEEK_STATUS_OK;
}

FLAC__StreamEncoderTellStatus tell_cb(const FLAC__StreamEncoder* /*enc*/, FLAC__uint64* offset, void* client) {
    *offset = static_cast<const MemoryOut*>(client)->pos;
    return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
}

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct DecodeState {
    std::span<const std::uint8_t> in{};
    std::size_t pos = 0;
    std::uint64_t max_frames = 0;
    std::vector<std::uint8_t> pcm{};
    std::string error{};
};
// NOLINTEND(readability-redundant-member-init)

FLAC__StreamDecoderReadStatus read_cb(const FLAC__StreamDecoder* /*dec*/, FLAC__byte* buffer, size_t* bytes,
                                      void* client) {
    auto& st = *static_cast<DecodeState*>(client);
    const std::size_t n = std::min(*bytes, st.in.size() - st.pos);
    std::copy_n(st.in.begin() + static_cast<std::ptrdiff_t>(st.pos), n, buffer);
    st.pos += n;
    *bytes = n;
    return n == 0 ? FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM : FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}

FLAC__StreamDecoderWriteStatus frame_cb(const FLAC__StreamDecoder* /*dec*/, const FLAC__Frame* frame,
                                        const FLAC__int32* const* buffer, void* client) {
    auto& st = *static_cast<DecodeState*>(client);
    const FLAC__FrameHeader& h = frame->header;
    if (h.channels != kChannels || h.bits_per_sample != kBits || h.sample_rate != kCdSampleRate) {
        st.error = "stream is " + std::to_string(h.channels) + " channels, " + std::to_string(h.bits_per_sample) +
                   " bits, " + std::to_string(h.sample_rate) + " Hz; expected CD audio (2, 16, 44100)";
        return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
    }
    const std::size_t start = st.pcm.size();
    if (start / 4U + h.blocksize > st.max_frames) {
        st.error = "stream is longer than the limit of " + std::to_string(st.max_frames) + " sample frames";
        return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
    }
    st.pcm.resize(start + std::size_t{h.blocksize} * 4U);
    std::uint8_t* p = st.pcm.data() + start;  // NOLINT(misc-const-correctness): written through
    const std::span<const FLAC__int32* const> channels(buffer, kChannels);
    for (std::uint32_t i = 0; i < h.blocksize; ++i) {
        for (const FLAC__int32* ch : channels) {
            const auto v = static_cast<std::uint16_t>(static_cast<std::int16_t>(ch[i]));
            *p++ = static_cast<std::uint8_t>(v & 0xFFU);
            *p++ = static_cast<std::uint8_t>(v >> 8U);
        }
    }
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

void error_cb(const FLAC__StreamDecoder* /*dec*/, FLAC__StreamDecoderErrorStatus status, void* client) {
    auto& st = *static_cast<DecodeState*>(client);
    if (st.error.empty()) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-constant-array-index): libFLAC's status name table
        st.error = std::string{"decoder error: "} + FLAC__StreamDecoderErrorStatusString[status];
    }
}

}  // namespace

std::vector<std::uint8_t> encode_flac(std::span<const std::uint8_t> pcm, std::uint32_t level) {
    OA4_LOG_SCOPE("EncodeFlac", "pcm_bytes={} level={}", pcm.size(), level);
    if (pcm.size() % 4 != 0) {
        throw ContentError("FLAC encode: PCM size " + std::to_string(pcm.size()) +
                           " is not a multiple of 4 (16-bit stereo frames)");
    }
    const std::unique_ptr<FLAC__StreamEncoder, EncoderDeleter> enc(FLAC__stream_encoder_new());
    if (!enc) {
        throw ContentError("FLAC encode: cannot create encoder (out of memory)");
    }
    const std::uint64_t frames = pcm.size() / 4;
    const bool configured = FLAC__stream_encoder_set_channels(enc.get(), kChannels) != 0 &&
                            FLAC__stream_encoder_set_bits_per_sample(enc.get(), kBits) != 0 &&
                            FLAC__stream_encoder_set_sample_rate(enc.get(), kCdSampleRate) != 0 &&
                            FLAC__stream_encoder_set_compression_level(enc.get(), std::min(level, 8U)) != 0 &&
                            FLAC__stream_encoder_set_total_samples_estimate(enc.get(), frames) != 0;
    MemoryOut out;
    out.bytes.reserve(pcm.size() / 2);
    if (!configured || FLAC__stream_encoder_init_stream(enc.get(), &write_cb, &seek_cb, &tell_cb, nullptr, &out) !=
                           FLAC__STREAM_ENCODER_INIT_STATUS_OK) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-constant-array-index): libFLAC's state name table
        throw ContentError(std::string{"FLAC encode: init failed: "} +
                           FLAC__StreamEncoderStateString[FLAC__stream_encoder_get_state(enc.get())]);
    }
    std::vector<FLAC__int32> block(std::size_t{kFramesPerCall} * kChannels);
    for (std::uint64_t frame = 0; frame < frames;) {
        const auto n = static_cast<std::uint32_t>(std::min<std::uint64_t>(kFramesPerCall, frames - frame));
        const std::uint8_t* p = pcm.data() + frame * 4;
        for (std::size_t i = 0; i < std::size_t{n} * kChannels; ++i) {
            block[i] = static_cast<std::int16_t>(static_cast<std::uint16_t>(p[i * 2] | (p[i * 2 + 1] << 8U)));
        }
        if (FLAC__stream_encoder_process_interleaved(enc.get(), block.data(), n) == 0) {
            // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-constant-array-index): libFLAC's state name table
            throw ContentError(std::string{"FLAC encode failed at frame "} + std::to_string(frame) + ": " +
                               FLAC__StreamEncoderStateString[FLAC__stream_encoder_get_state(enc.get())]);
        }
        frame += n;
    }
    if (FLAC__stream_encoder_finish(enc.get()) == 0) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-constant-array-index): libFLAC's state name table
        throw ContentError(std::string{"FLAC encode: finish failed: "} +
                           FLAC__StreamEncoderStateString[FLAC__stream_encoder_get_state(enc.get())]);
    }
    OA4_LOG_DEBUG("content", "FLAC: {} PCM bytes -> {} bytes", pcm.size(), out.bytes.size());
    return std::move(out.bytes);
}

std::vector<std::uint8_t> decode_flac(std::span<const std::uint8_t> flac, std::uint64_t max_frames) {
    OA4_LOG_SCOPE("DecodeFlac", "flac_bytes={} max_frames={}", flac.size(), max_frames);
    const std::unique_ptr<FLAC__StreamDecoder, DecoderDeleter> dec(FLAC__stream_decoder_new());
    if (!dec) {
        throw ContentError("FLAC decode: cannot create decoder (out of memory)");
    }
    FLAC__stream_decoder_set_md5_checking(dec.get(), 1);
    DecodeState st{.in = flac, .max_frames = max_frames};
    if (FLAC__stream_decoder_init_stream(dec.get(), &read_cb, nullptr, nullptr, nullptr, nullptr, &frame_cb, nullptr,
                                         &error_cb, &st) != FLAC__STREAM_DECODER_INIT_STATUS_OK) {
        throw ContentError("FLAC decode: init failed");
    }
    const bool processed = FLAC__stream_decoder_process_until_end_of_stream(dec.get()) != 0;
    const FLAC__StreamDecoderState state = FLAC__stream_decoder_get_state(dec.get());
    const bool md5_ok = FLAC__stream_decoder_finish(dec.get()) != 0;
    if (!processed || !st.error.empty() || !md5_ok) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-constant-array-index): libFLAC's state name table
        throw ContentError(std::string{"FLAC decode failed: "} + (st.error.empty() ? "" : st.error + "; ") + "state " +
                           FLAC__StreamDecoderStateString[state] + (md5_ok ? "" : ", MD5 mismatch"));
    }
    return std::move(st.pcm);
}

}  // namespace oa4::content
