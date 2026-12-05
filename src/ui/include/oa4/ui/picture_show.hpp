#pragma once
// Full-screen picture shows (docs/spec/ui.md 3.1): the news picture show `2767:08ae` (newspaper NEWS<n>.256, its
// .PAL palette, the clip NEWS.VOC played to the end, then a wait for any event) and the still picture under the
// secretary's message after the first new game. The picture covers the 640x480 area at `origin`; its background is
// saved and restored on close. The palette is the caller's business (the picture's own palette inside the area).
#include <cstdint>
#include <string>

#include "oa4/formats/indexed_image.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/hit.hpp"
#include "oa4/ui/message.hpp"

namespace oa4::ui {

class PictureShow {
public:
    static constexpr std::int32_t kSaveId = 0x2767;  // background slot id (the routine's segment, any unused id works)
    static constexpr std::int32_t kWidth = 640;
    static constexpr std::int32_t kHeight = 480;

    struct Options {
        std::string clip{};  // voice clip played first (NEWS.VOC); empty = none
        bool wait = true;    // wait for an event after the clip; false = the picture stays until close()
        // DS:0x2561 as the last clip left it: a clip stopped with Esc / right click skips the wait. With no clip
        // started (sound off, clip missing) the old value decides (quirk of voice_play, which resets it only when it
        // plays).
        bool aborted_before = false;
    };

    // Draws `image` opaque at `origin` (the cursor is hidden while the picture is up), starts the clip.
    void open(Desktop& desktop, const formats::IndexedImage& image, render::Point origin, const VoiceHooks* voice,
              const Options& options);
    // One poll. Returns true once the show is over (clip ended or stopped, the wait answered, the buttons released);
    // the picture is still on screen then (close() removes it). A show without wait returns true at once after its
    // clip.
    bool update(Desktop& desktop);
    // Restores the background and the cursor.
    void close(Desktop& desktop);

    [[nodiscard]] bool is_open() const noexcept { return state_ != State::closed; }
    [[nodiscard]] render::Point origin() const noexcept { return origin_; }
    // DS:0x2561 after the show (true: the clip was stopped early).
    [[nodiscard]] bool voice_aborted() const noexcept { return aborted_; }

private:
    enum class State : std::uint8_t { closed, voice, wait, release, done };

    State state_ = State::closed;
    render::Point origin_{};
    const VoiceHooks* voice_ = nullptr;
    bool wait_ = true;
    bool aborted_ = false;
    bool cursor_was_visible_ = false;
    HitTable wait_table_;
};

}  // namespace oa4::ui
