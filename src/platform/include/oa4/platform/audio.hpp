#pragma once
// Minimal audio output: one stream of signed 16-bit PCM to the default playback device; SDL converts sample rate
// and channel count to the device's format. No mixer yet (that is the audio module's job, M2.6).
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace oa4::platform {

struct AudioFormat {
    std::int32_t sample_rate = 22050;  // Hz
    std::int32_t channels = 1;         // interleaved when > 1
    friend bool operator==(const AudioFormat&, const AudioFormat&) = default;
};

// Silent mode (#448): AudioOutput then opens SDL's dummy driver, never a real device (the mixer logic and the queue
// bookkeeping stay the same, so tests can check them). On for headless Platforms, `--mute`, the "mute" setting,
// scripted and screenshot runs, and when the environment variable OA4_MUTE is set (not empty, not 0).
void set_audio_silent(bool silent) noexcept;
[[nodiscard]] bool audio_silent() noexcept;

class AudioOutput {
public:
    // Opens the default playback device (initialises the SDL audio subsystem; needs a live Platform). Throws
    // PlatformError, e.g. when the machine has no audio device; callers may continue without sound.
    explicit AudioOutput(AudioFormat format);
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;
    AudioOutput(AudioOutput&&) = delete;
    AudioOutput& operator=(AudioOutput&&) = delete;
    ~AudioOutput();

    // Replaces whatever is still queued with `samples` in `format` (e.g. a PcmSound).
    void play(std::span<const std::int16_t> samples, AudioFormat format);
    // Appends samples in the current format.
    void queue(std::span<const std::int16_t> samples);
    // Drops everything still queued.
    void stop();
    // 0.0 = silent, 1.0 = unchanged; values are clamped to 0..4.
    void set_volume(float gain);
    [[nodiscard]] float volume() const noexcept;
    // Samples (all channels) not yet played.
    [[nodiscard]] std::size_t queued_samples() const;
    [[nodiscard]] AudioFormat format() const noexcept;
    [[nodiscard]] const std::string& device_name() const noexcept;
    // SDL audio driver in use ("dummy" in silent mode).
    [[nodiscard]] const std::string& driver_name() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace oa4::platform
