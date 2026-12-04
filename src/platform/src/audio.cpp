#include "oa4/platform/audio.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <climits>
#include <format>

#include "oa4/core/log.hpp"
#include "sdl_error.hpp"

namespace oa4::platform {
namespace {

SDL_AudioSpec to_spec(AudioFormat f) {
    return SDL_AudioSpec{.format = SDL_AUDIO_S16, .channels = f.channels, .freq = f.sample_rate};
}

void check_format(AudioFormat f) {
    if (f.sample_rate < 1000 || f.sample_rate > 384000 || f.channels < 1 || f.channels > 8) {
        OA4_LOG_ERROR("platform", "unsupported audio format: {} Hz, {} channels", f.sample_rate, f.channels);
        throw PlatformError("AudioOutput", "",
                            std::format("unsupported audio format: {} Hz, {} channels", f.sample_rate, f.channels));
    }
}

}  // namespace

struct AudioOutput::Impl {
    SDL_AudioStream* stream = nullptr;
    AudioFormat format;
    float gain = 1.0F;
    std::string device;
    bool subsystem = false;

    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;
    ~Impl() {
        if (stream != nullptr) {
            SDL_DestroyAudioStream(stream);  // also closes the device opened with it
        }
        if (subsystem) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
    }

    void put(std::span<const std::int16_t> samples) const {
        if (samples.empty()) {
            return;
        }
        const std::size_t bytes = samples.size_bytes();
        if (bytes > static_cast<std::size_t>(INT_MAX)) {
            OA4_LOG_ERROR("platform", "audio buffer too large: {} samples", samples.size());
            throw PlatformError("SDL_PutAudioStreamData", "", "audio buffer too large");
        }
        if (!SDL_PutAudioStreamData(stream, samples.data(), static_cast<int>(bytes))) {
            detail::throw_sdl_error("SDL_PutAudioStreamData", std::format("{} samples, {} Hz, {} ch", samples.size(),
                                                                          format.sample_rate, format.channels));
        }
    }
};

AudioOutput::AudioOutput(AudioFormat format) : impl_(std::make_unique<Impl>()) {
    OA4_LOG_SCOPE("AudioOutput::AudioOutput", "rate={} channels={}", format.sample_rate, format.channels);
    check_format(format);
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        detail::throw_sdl_error(
            "SDL_InitSubSystem",
            std::format("AUDIO, SDL_AUDIO_DRIVER={}",
                        SDL_getenv("SDL_AUDIO_DRIVER") != nullptr ? SDL_getenv("SDL_AUDIO_DRIVER") : "(unset)"));
    }
    impl_->subsystem = true;
    impl_->format = format;
    const SDL_AudioSpec spec = to_spec(format);
    impl_->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (impl_->stream == nullptr) {
        detail::throw_sdl_error(
            "SDL_OpenAudioDeviceStream",
            std::format("default playback, S16 {} Hz {} ch, driver {}", format.sample_rate, format.channels,
                        SDL_GetCurrentAudioDriver() != nullptr ? SDL_GetCurrentAudioDriver() : "(none)"));
    }
    const SDL_AudioDeviceID device = SDL_GetAudioStreamDevice(impl_->stream);
    const char* name = SDL_GetAudioDeviceName(device);
    impl_->device = name != nullptr ? name : "?";
    SDL_AudioSpec device_spec{};
    int frames = 0;
    if (!SDL_GetAudioDeviceFormat(device, &device_spec, &frames)) {
        detail::warn_sdl_error("SDL_GetAudioDeviceFormat", impl_->device);
    }
    // Streams opened this way start paused.
    if (!SDL_ResumeAudioStreamDevice(impl_->stream)) {
        detail::throw_sdl_error("SDL_ResumeAudioStreamDevice", impl_->device);
    }
    OA4_LOG_INFO("platform", "audio driver '{}', device '{}' ({} Hz, {} ch, {} frames buffer); input S16 {} Hz {} ch",
                 SDL_GetCurrentAudioDriver() != nullptr ? SDL_GetCurrentAudioDriver() : "?", impl_->device,
                 device_spec.freq, device_spec.channels, frames, format.sample_rate, format.channels);
}

AudioOutput::~AudioOutput() = default;

void AudioOutput::play(std::span<const std::int16_t> samples, AudioFormat format) {
    OA4_LOG_SCOPE("AudioOutput::play", "samples={} rate={} channels={}", samples.size(), format.sample_rate,
                  format.channels);
    check_format(format);
    stop();
    if (format != impl_->format) {
        const SDL_AudioSpec spec = to_spec(format);
        if (!SDL_SetAudioStreamFormat(impl_->stream, &spec, nullptr)) {
            detail::throw_sdl_error("SDL_SetAudioStreamFormat",
                                    std::format("S16 {} Hz {} ch", format.sample_rate, format.channels));
        }
        impl_->format = format;
    }
    impl_->put(samples);
    OA4_LOG_DEBUG("platform", "playing {} samples ({:.2f} s)", samples.size(),
                  static_cast<double>(samples.size()) / format.channels / format.sample_rate);
}

void AudioOutput::queue(std::span<const std::int16_t> samples) {
    impl_->put(samples);
}

void AudioOutput::stop() {
    if (!SDL_ClearAudioStream(impl_->stream)) {
        detail::warn_sdl_error("SDL_ClearAudioStream", impl_->device);
    }
}

void AudioOutput::set_volume(float gain) {
    const float g = std::clamp(gain, 0.0F, 4.0F);
    if (!SDL_SetAudioStreamGain(impl_->stream, g)) {
        detail::warn_sdl_error("SDL_SetAudioStreamGain", std::format("{:.2f}", g));
        return;
    }
    impl_->gain = g;
}

float AudioOutput::volume() const noexcept {
    return impl_->gain;
}

std::size_t AudioOutput::queued_samples() const {
    const int bytes = SDL_GetAudioStreamQueued(impl_->stream);
    return bytes > 0 ? static_cast<std::size_t>(bytes) / sizeof(std::int16_t) : 0;
}

AudioFormat AudioOutput::format() const noexcept {
    return impl_->format;
}

const std::string& AudioOutput::device_name() const noexcept {
    return impl_->device;
}

}  // namespace oa4::platform
