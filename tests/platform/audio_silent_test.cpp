// #448: automated runs open no real audio device: silent mode selects SDL's dummy driver, a headless Platform turns
// it on, and the stream bookkeeping (queue, volume) still works so the mixer logic stays testable.
#include <SDL3/SDL.h>

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>

#include "oa4/platform/audio.hpp"
#include "oa4/platform/platform.hpp"

namespace {

struct SilentGuard {
    explicit SilentGuard(bool on) { oa4::platform::set_audio_silent(on); }
    ~SilentGuard() { oa4::platform::set_audio_silent(false); }
};

}  // namespace

TEST_CASE("silent mode opens the dummy audio driver", "[platform][audio]") {
    const SilentGuard guard(true);
    REQUIRE(oa4::platform::audio_silent());
    oa4::platform::AudioOutput out({.sample_rate = 22050, .channels = 1});
    CHECK(out.driver_name() == "dummy");
    const std::array<std::int16_t, 64> samples{};
    out.play(samples, {.sample_rate = 22050, .channels = 1});
    CHECK(out.queued_samples() <= samples.size());  // the dummy device may already have drained it
    out.set_volume(0.5F);
    CHECK(out.volume() == 0.5F);
}

TEST_CASE("a headless Platform turns silent mode on", "[platform][audio]") {
    {
        const oa4::platform::Platform platform({.app_name = "oa4-audio-test", .headless = true});
        CHECK(oa4::platform::audio_silent());
        oa4::platform::AudioOutput out({.sample_rate = 44100, .channels = 2});
        CHECK(out.driver_name() == "dummy");
    }
    // The Platform's end switches it off again (unless OA4_MUTE is set, as in ctest).
    CHECK(oa4::platform::audio_silent() == (SDL_getenv("OA4_MUTE") != nullptr));
}
