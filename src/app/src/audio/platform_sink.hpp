#pragma once
// The sound board's output on the platform audio device (header-only: only the executable links oa4::platform, the
// oa4::app library stays without SDL). One AudioOutput stream per channel; SDL mixes them on the default device.
// Headless runs get SDL's dummy driver from the Platform (platform.cpp). Without a device the sink stays silent.
#include <cstdint>
#include <exception>
#include <memory>
#include <span>

#include "oa4/app/audio/sound_board.hpp"
#include "oa4/core/log.hpp"
#include "oa4/platform/audio.hpp"
#include "oa4/platform/platform.hpp"

namespace oa4::app::audio {

class PlatformAudioSink final : public AudioSink {
public:
    // Needs a live Platform. Never throws: a missing device is logged and leaves the sink silent.
    PlatformAudioSink() {
        try {
            effects_ =
                std::make_unique<platform::AudioOutput>(platform::AudioFormat{.sample_rate = 22050, .channels = 1});
            music_ =
                std::make_unique<platform::AudioOutput>(platform::AudioFormat{.sample_rate = 44100, .channels = 2});
        } catch (const std::exception& e) {
            OA4_LOG_WARN("audio", "no audio output ({}); the game runs without sound", e.what());
            effects_.reset();
            music_.reset();
        }
    }

    [[nodiscard]] bool ok() const noexcept { return effects_ != nullptr && music_ != nullptr; }

    void play(Channel channel, std::span<const std::int16_t> samples, std::uint32_t rate,
              std::uint16_t channels) override {
        if (platform::AudioOutput* out = get(channel)) {
            guarded("play", [&] {
                out->play(samples, {.sample_rate = static_cast<std::int32_t>(rate), .channels = channels});
            });
        }
    }
    void queue(Channel channel, std::span<const std::int16_t> samples) override {
        if (platform::AudioOutput* out = get(channel)) {
            guarded("queue", [&] { out->queue(samples); });
        }
    }
    void stop(Channel channel) override {
        if (platform::AudioOutput* out = get(channel)) {
            out->stop();
        }
    }
    [[nodiscard]] std::size_t queued_samples(Channel channel) const override {
        const platform::AudioOutput* out = channel == Channel::music ? music_.get() : effects_.get();
        return out != nullptr ? out->queued_samples() : 0;
    }
    void set_volume(Channel channel, float gain) override {
        if (platform::AudioOutput* out = get(channel)) {
            out->set_volume(gain);
        }
    }

private:
    [[nodiscard]] platform::AudioOutput* get(Channel channel) const noexcept {
        return channel == Channel::music ? music_.get() : effects_.get();
    }
    // A failing write costs the sound, never the game.
    template <typename F>
    static void guarded(const char* what, const F& f) {
        try {
            f();
        } catch (const std::exception& e) {
            OA4_LOG_WARN("audio", "audio {} failed: {}", what, e.what());
        }
    }

    std::unique_ptr<platform::AudioOutput> effects_;
    std::unique_ptr<platform::AudioOutput> music_;
};

}  // namespace oa4::app::audio
