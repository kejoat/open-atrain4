#include "oa4/platform/frame_pacer.hpp"

#include <SDL3/SDL_timer.h>

namespace oa4::platform {
namespace {

constexpr std::uint64_t kNsPerSecond = 1'000'000'000;
constexpr std::uint64_t kFpsWindowNs = kNsPerSecond / 2;

}  // namespace

FramePacer::FramePacer(std::int32_t target_fps) {
    set_target_fps(target_fps);
    last_ns_ = SDL_GetTicksNS();
    window_start_ns_ = last_ns_;
    next_ns_ = last_ns_ + period_ns_;
}

void FramePacer::set_target_fps(std::int32_t target_fps) noexcept {
    target_fps_ = target_fps > 0 ? target_fps : 0;
    period_ns_ = target_fps_ > 0 ? kNsPerSecond / static_cast<std::uint64_t>(target_fps_) : 0;
}

void FramePacer::wait() {
    std::uint64_t now = SDL_GetTicksNS();
    if (period_ns_ > 0) {
        if (now < next_ns_) {
            SDL_DelayPrecise(next_ns_ - now);
            now = SDL_GetTicksNS();
        }
        // Fixed slots keep the average exact; after a long stall (more than one frame late) start over instead of
        // rushing frames to catch up.
        next_ns_ += period_ns_;
        if (now > next_ns_) {
            next_ns_ = now + period_ns_;
        }
    }
    frame_ms_ = static_cast<double>(now - last_ns_) / 1e6;
    last_ns_ = now;
    ++frames_;
    ++window_frames_;
    if (now - window_start_ns_ >= kFpsWindowNs) {
        fps_ = static_cast<double>(window_frames_) * 1e9 / static_cast<double>(now - window_start_ns_);
        window_start_ns_ = now;
        window_frames_ = 0;
    }
}

}  // namespace oa4::platform
