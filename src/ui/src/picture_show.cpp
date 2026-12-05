#include "oa4/ui/picture_show.hpp"

#include <array>

#include "oa4/core/log.hpp"

namespace oa4::ui {

void PictureShow::open(Desktop& desktop, const formats::IndexedImage& image, render::Point origin,
                       const VoiceHooks* voice, const Options& options) {
    OA4_LOG_SCOPE("PictureShow::open", "at={},{} size={}x{} clip={} wait={}", origin.x, origin.y, image.width,
                  image.height, options.clip, options.wait);
    if (is_open()) {
        close(desktop);
    }
    origin_ = origin;
    voice_ = voice;
    wait_ = options.wait;
    aborted_ = options.aborted_before;
    cursor_was_visible_ = desktop.cursor().visible();
    desktop.hide_cursor();  // 2965:1107(0): no pointer over the picture
    desktop.hover().clear(desktop.canvas());
    desktop.stack().save(desktop.canvas(), kSaveId, origin.x, origin.y, kWidth, kHeight);
    desktop.canvas().picture(image, origin.x, origin.y);
    // wait_any_event (2965:006d): any key, a right click (= Esc) or a left click above y 400 of the picture.
    wait_table_ = {make_box(kHitAbsolute, 32, origin.x, origin.y, origin.x + kWidth - 1, origin.y + 399), HitEntry{}};
    state_ = State::wait;
    if (!options.clip.empty() && voice_ != nullptr && voice_->start) {
        voice_->start(options.clip);
        if (voice_->playing && voice_->playing()) {
            aborted_ = false;  // voice_play clears the abort flag when it plays (sound on)
            state_ = State::voice;
        }
    }
    if (state_ == State::wait && (!wait_ || aborted_)) {
        state_ = State::done;
    }
}

bool PictureShow::update(Desktop& desktop) {
    switch (state_) {
        case State::closed:
        case State::done:
            return true;
        case State::voice: {
            // voice_play plays to the end; only Esc / a right click (voice_abort_check 1000:0000) stop it early.
            const std::array<const HitTable*, 1> tables{&wait_table_};
            const PollResult r = desktop.poll({.tables = tables});
            if (r.code == event::escape && voice_->stop) {
                voice_->stop();
                aborted_ = true;
            }
            if (aborted_ || !voice_->playing || !voice_->playing()) {
                state_ = aborted_ || !wait_ ? State::release : State::wait;
            }
            return false;
        }
        case State::wait: {
            const std::array<const HitTable*, 1> tables{&wait_table_};
            if (desktop.poll({.tables = tables}).code != 0) {
                state_ = State::release;
            }
            return false;
        }
        case State::release:
            // 2965:00fd: wait until the buttons are up, so the answering click reaches nothing else.
            (void)desktop.poll({});
            if (!desktop.input().button_down()) {
                state_ = State::done;
                return true;
            }
            return false;
    }
    return true;
}

void PictureShow::close(Desktop& desktop) {
    if (state_ == State::closed) {
        return;
    }
    if (voice_ != nullptr && voice_->playing && voice_->playing() && voice_->stop) {
        voice_->stop();
    }
    if (!desktop.stack().restore(desktop.canvas(), kSaveId, origin_.x, origin_.y)) {
        OA4_LOG_WARN("ui", "picture show at {},{}: no saved background to restore", origin_.x, origin_.y);
    }
    state_ = State::closed;
    if (cursor_was_visible_) {
        desktop.show_cursor();
    }
}

}  // namespace oa4::ui
