#include "oa4/ui/picture_show.hpp"

#include <algorithm>
#include <array>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::ui {

std::int64_t PictureShow::frame_us(const formats::Flic& flic) noexcept {
    if (flic.speed == 0) {
        return kFrameUs;
    }
    const std::int64_t speed = flic.speed;
    return flic.is_flc() ? speed * 1'000 : speed * 1'000'000 / 70;
}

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
    waits_left_ = 1;
    decoder_.reset();
    animation_ = false;
    animating_ = false;
    cursor_was_visible_ = desktop.cursor().visible();
    desktop.hide_cursor();  // 2965:1107(0): no pointer over the picture
    desktop.hover().clear(desktop.canvas());
    desktop.stack().save(desktop.canvas(), kSaveId, origin.x, origin.y, kWidth, kHeight);
    desktop.canvas().picture(image, origin.x, origin.y);
    // wait_any_event (2965:006d): any key, a right click (= Esc) or a left click above y 400 of the picture.
    wait_table_ = {make_box(kHitAbsolute, 32, origin.x, origin.y, origin.x + kWidth - 1, origin.y + 399), HitEntry{}};
    state_ = State::wait;
    if (options.animation) {
        // 2767:08ae video path: the wait inside it, then the common one (both skipped by an aborted clip).
        waits_left_ = 2;
        start_animation(desktop, *options.animation);
    }
    // 2767:03b6 plays the clip only when the first frame was read (2767:024e).
    const bool clip_allowed = !options.animation || animating_;
    if (clip_allowed && !options.clip.empty() && voice_ != nullptr && voice_->start) {
        voice_->start(options.clip);
        if (voice_->playing && voice_->playing()) {
            aborted_ = false;  // voice_play clears the abort flag when it plays (sound on)
            state_ = State::voice;
        }
    }
    if (state_ == State::wait && animating_) {
        state_ = State::animate;  // sound off: the frames run on their own (2767:042e loop)
    }
    if (state_ == State::wait && (!wait_ || aborted_)) {
        state_ = State::done;
    }
}

void PictureShow::start_animation(Desktop& desktop, const Animation& animation) {
    flic_ = animation.flic;
    palette_ = animation.palette;
    frame_us_ = std::max<std::int64_t>(1, animation.frame_us);
    clock_us_ = 0;
    next_frame_ = 0;
    frames_ = 0;
    palette_pending_ = false;
    animation_ = true;
    if (flic_ == nullptr) {
        OA4_LOG_WARN("ui", "picture show: no animation file; the picture stays still and no clip plays");
        return;
    }
    decoder_ = std::make_unique<formats::FlicDecoder>(*flic_, formats::FlicChunkSet::artdink);
    frames_ = std::min<std::size_t>(flic_->frame_count, flic_->frames.size());
    OA4_LOG_DEBUG("ui", "picture show: animation {} ({}x{}, {} frames, {} us per frame)", flic_->name, flic_->width,
                  flic_->height, frames_, frame_us_);
    if (frames_ == 0) {
        OA4_LOG_WARN("ui", "picture show: {} has no frames; the picture stays still", flic_->name);
        return;
    }
    animating_ = true;
    decode(desktop);  // 2767:024e reads and draws the first frame before the clip starts
}

void PictureShow::decode(Desktop& desktop) {
    formats::FlicDecoder::Changes changes;
    try {
        changes = decoder_->apply(next_frame_);
    } catch (const formats::FormatError& e) {
        OA4_LOG_ERROR("ui", "picture show: frame {} of {}: {}; the animation stops", next_frame_, flic_->name,
                      e.what());
        animating_ = false;
        return;
    }
    ++next_frame_;
    palette_pending_ = palette_pending_ || changes.palette;
    if (!changes.pixels) {
        return;
    }
    // 2823:000a / 2767:0002: 196 lines of 266 pixels, each line at (270, 90 + line); a larger frame is cut.
    const auto w = static_cast<std::uint32_t>(std::min<std::int32_t>(kAnimationWidth, flic_->width));
    const auto h = static_cast<std::uint32_t>(std::min<std::int32_t>(kAnimationHeight, flic_->height));
    formats::IndexedImage part{w, h, std::vector<std::uint8_t>(static_cast<std::size_t>(w) * h)};
    const std::span<const std::uint8_t> src = decoder_->pixels();
    for (std::uint32_t y = 0; y < h; ++y) {
        std::copy_n(src.begin() + static_cast<std::ptrdiff_t>(y) * flic_->width, w,
                    part.pixels.begin() + static_cast<std::ptrdiff_t>(y) * w);
    }
    desktop.canvas().picture(part, origin_.x + kAnimationAt.x, origin_.y + kAnimationAt.y);
}

void PictureShow::apply_palette() {
    // 2962:000a(buffer, 0, 224): the FLC values are written to the DAC as v >> 2.
    const std::array<std::uint8_t, 768>& dac = decoder_->dac();
    for (std::size_t i = 0; i < kAnimationColors; ++i) {
        palette_.colors[i] = {formats::expand_6bit(dac[i * 3]), formats::expand_6bit(dac[i * 3 + 1]),
                              formats::expand_6bit(dac[i * 3 + 2])};
    }
    palette_pending_ = false;
}

void PictureShow::step(Desktop& desktop) {
    // One pass of the player loop: the palette of the last frame, then the next frame (2767:0376 / 2767:042e).
    if (palette_pending_) {
        apply_palette();
    }
    if (next_frame_ < frames_) {
        decode(desktop);
    } else {
        animating_ = false;
    }
}

void PictureShow::advance(Desktop& desktop, std::int64_t elapsed_us) {
    if (!animating_) {
        return;
    }
    constexpr int kMaxSteps = 4;  // after a stall the animation slows down instead of skipping frames
    clock_us_ += std::max<std::int64_t>(0, elapsed_us);
    for (int i = 0; i < kMaxSteps && animating_ && clock_us_ >= frame_us_; ++i) {
        clock_us_ -= frame_us_;
        step(desktop);
    }
    clock_us_ = std::min(clock_us_, frame_us_);
}

bool PictureShow::update(Desktop& desktop, std::int64_t elapsed_us) {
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
            if (!aborted_) {
                advance(desktop, elapsed_us);  // the frames advance inside voice_play's loop (2767:0376)
            }
            if (aborted_ || !voice_->playing || !voice_->playing()) {
                animating_ = false;
                state_ = aborted_ || !wait_ ? State::release : State::wait;
            }
            return false;
        }
        case State::animate: {
            // 2767:001e: Esc or the right button stops the frames; DS:0x2561 is not touched, so the waits follow
            // unless an earlier clip left it set.
            const std::array<const HitTable*, 1> tables{&wait_table_};
            if (desktop.poll({.tables = tables}).code == event::escape) {
                animating_ = false;
            } else {
                advance(desktop, elapsed_us);
            }
            if (!animating_) {
                state_ = aborted_ || !wait_ ? State::done : State::wait;
                return state_ == State::done;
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
                if (!aborted_ && wait_ && --waits_left_ > 0) {
                    state_ = State::wait;  // the animated show waits a second time (2767:0b47)
                    return false;
                }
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
    decoder_.reset();
    animation_ = false;
    animating_ = false;
    if (cursor_was_visible_) {
        desktop.show_cursor();
    }
}

}  // namespace oa4::ui
