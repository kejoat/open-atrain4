#pragma once
// Full-screen picture shows (docs/spec/ui.md 3.1): the news picture show `2767:08ae` (newspaper NEWS<n>.256, its
// .PAL palette, the clip NEWS.VOC played to the end, then a wait for any event) and the still picture under the
// secretary's message after the first new game. The picture covers the 640x480 area at `origin`; its background is
// saved and restored on close. The palette is the caller's business (the picture's own palette inside the area),
// except for the animated variant (ui.md 3.2): RE_<n>.FLC plays inside the picture RE_<n>.256 and changes the
// palette as it goes (palette()).
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "oa4/formats/flic.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/hit.hpp"
#include "oa4/ui/message.hpp"

namespace oa4::ui {

class PictureShow {
public:
    static constexpr std::int32_t kSaveId = 0x2767;  // background slot id (the routine's segment, any unused id works)
    static constexpr std::int32_t kWidth = 640;
    static constexpr std::int32_t kHeight = 480;

    // The news animation of 2767:08ae with video on (ui.md 3.2): frames of 266 x 196 at (270, 90) of the picture.
    static constexpr render::Point kAnimationAt{270, 90};
    static constexpr std::int32_t kAnimationWidth = 266;
    static constexpr std::int32_t kAnimationHeight = 196;
    static constexpr std::size_t kAnimationColors = 224;  // the FLC sets palette entries 0..223 (2767:042e)
    // One frame per 125 ms (8 per second) when the file gives no speed (all game files store 0). The original has
    // no frame clock: it reads each frame from the CD and decodes it as fast as the PC allows, which on a 1995 PC
    // with a double- to quad-speed drive gave about 6..12 frames per second; 8 is the slowest round rate at which
    // every animation (up to 61 frames) still ends before NEWS.VOC does (ui.md 3.2, issue #30).
    static constexpr std::int64_t kFrameUs = 125'000;
    // The frame time of `flic`: its header speed when set (FLC ms, FLI 1/70 s, so modded files play as authored),
    // else kFrameUs.
    [[nodiscard]] static std::int64_t frame_us(const formats::Flic& flic) noexcept;

    struct Animation {
        const formats::Flic* flic = nullptr;  // must outlive the show; null = the file could not be read
        formats::Palette palette{};           // the picture's palette (PLTJ.COL bank 3); entries 224..255 stay
        std::int64_t frame_us = kFrameUs;
    };

    struct Options {
        std::string clip{};  // voice clip played first (NEWS.VOC); empty = none
        bool wait = true;    // wait for an event after the clip; false = the picture stays until close()
        // DS:0x2561 as the last clip left it: a clip stopped with Esc / right click skips the wait. With no clip
        // started (sound off, clip missing) the old value decides (quirk of voice_play, which resets it only when it
        // plays).
        bool aborted_before = false;
        // RE_<n>.FLC over the picture; the clip plays while it runs and the show waits twice afterwards.
        std::optional<Animation> animation{};
    };

    // Draws `image` opaque at `origin` (the cursor is hidden while the picture is up), starts the clip.
    void open(Desktop& desktop, const formats::IndexedImage& image, render::Point origin, const VoiceHooks* voice,
              const Options& options);
    // One poll; `elapsed_us` drives the animation. Returns true once the show is over (clip ended or stopped, the
    // wait answered, the buttons released); the picture is still on screen then (close() removes it). A show without
    // wait returns true at once after its clip.
    bool update(Desktop& desktop, std::int64_t elapsed_us = 0);
    // Restores the background and the cursor.
    void close(Desktop& desktop);

    [[nodiscard]] bool is_open() const noexcept { return state_ != State::closed; }
    [[nodiscard]] render::Point origin() const noexcept { return origin_; }
    // DS:0x2561 after the show (true: the clip was stopped early).
    [[nodiscard]] bool voice_aborted() const noexcept { return aborted_; }
    // The animated show's palette (the picture's with the FLC entries applied so far); null for a still picture.
    [[nodiscard]] const formats::Palette* palette() const noexcept { return animation_ ? &palette_ : nullptr; }
    // Frames of the animation drawn so far (tests, logging).
    [[nodiscard]] std::size_t frames_shown() const noexcept { return next_frame_; }
    [[nodiscard]] bool animating() const noexcept { return animating_; }

private:
    enum class State : std::uint8_t { closed, voice, animate, wait, release, done };

    void start_animation(Desktop& desktop, const Animation& animation);
    void advance(Desktop& desktop, std::int64_t elapsed_us);
    void step(Desktop& desktop);
    void decode(Desktop& desktop);
    void apply_palette();

    State state_ = State::closed;
    render::Point origin_{};
    const VoiceHooks* voice_ = nullptr;
    bool wait_ = true;
    bool aborted_ = false;
    bool cursor_was_visible_ = false;
    int waits_left_ = 1;
    HitTable wait_table_;
    // Animation state (2767:03b6).
    std::unique_ptr<formats::FlicDecoder> decoder_;
    const formats::Flic* flic_ = nullptr;
    formats::Palette palette_{};
    std::size_t frames_ = 0;      // frames of one pass (header count; the ring frame is not played)
    std::size_t next_frame_ = 0;  // next frame record to decode
    bool animation_ = false;      // an animated show (its palette applies even when the file failed)
    bool animating_ = false;      // frames are still to come
    bool palette_pending_ = false;
    std::int64_t frame_us_ = kFrameUs;
    std::int64_t clock_us_ = 0;
};

}  // namespace oa4::ui
