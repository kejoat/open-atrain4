#pragma once
// Fixed frame rate: wait() sleeps until the next frame slot (precise sleep, then a short spin), so the loop runs at
// the target rate even when vsync is off or unavailable. With vsync on, present() already blocks and wait() mostly
// returns at once. Also measures the frame rate for diagnostics.
#include <cstdint>

namespace oa4::platform {

class FramePacer {
public:
    // target_fps <= 0: no limit (only vsync paces).
    explicit FramePacer(std::int32_t target_fps);

    void set_target_fps(std::int32_t target_fps) noexcept;
    [[nodiscard]] std::int32_t target_fps() const noexcept { return target_fps_; }

    // Call once per frame after presenting.
    void wait();

    // Frames per second, averaged over the last full half second.
    [[nodiscard]] double fps() const noexcept { return fps_; }
    // Duration of the last frame (wait() to wait()), milliseconds.
    [[nodiscard]] double frame_ms() const noexcept { return frame_ms_; }
    [[nodiscard]] std::uint64_t frames() const noexcept { return frames_; }

private:
    std::int32_t target_fps_ = 0;
    std::uint64_t period_ns_ = 0;
    std::uint64_t next_ns_ = 0;  // deadline of the next frame
    std::uint64_t last_ns_ = 0;  // time of the last wait() return
    std::uint64_t window_start_ns_ = 0;
    std::uint64_t window_frames_ = 0;
    std::uint64_t frames_ = 0;
    double fps_ = 0;
    double frame_ms_ = 0;
};

}  // namespace oa4::platform
