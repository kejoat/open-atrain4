#include "oa4/ui/message.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "oa4/core/log.hpp"

namespace oa4::ui {
namespace {

bool soft_end(char c) noexcept {
    return c == ',' || c == '.' || c == ':' || c == ';' || c == '!' || c == '?' || c == ')';
}

}  // namespace

std::vector<std::string> wrap_message(std::string_view text, std::size_t max_lines) {
    std::string flat;
    for (const char c : text) {
        if (!(c == ' ' && !flat.empty() && flat.back() == ' ')) {
            flat.push_back(c);
        }
    }
    std::vector<std::string> lines;
    std::size_t pos = 0;
    while (pos < flat.size() && lines.size() < max_lines) {
        if (flat[pos] == ' ') {
            ++pos;
        }
        const std::size_t rest = flat.size() - pos;
        std::size_t take = 0;
        if (rest <= kMessageColumns) {
            take = rest;
        } else {
            for (std::size_t n = kMessageColumns + 1; n > 0; --n) {
                const bool boundary = pos + n == flat.size() || flat[pos + n] == ' ';
                const bool fits = n <= kMessageColumns || soft_end(flat[pos + n - 1]);
                if (boundary && fits) {
                    take = n;
                    break;
                }
            }
            if (take == 0) {
                take = kMessageColumns;  // one word longer than a line: cut
            }
        }
        lines.push_back(flat.substr(pos, take));
        pos += take;
    }
    return lines;
}

bool message_text_fits(std::string_view text) {
    const auto lines = wrap_message(text, kMessageMaxLines + 4);
    if (lines.size() > kMessageFitLines) {
        return false;
    }
    return std::ranges::all_of(
        lines, [](const std::string& l) { return static_cast<std::int32_t>(l.size()) * 8 <= kMessageRowPixels; });
}

bool message_record_fits(std::string_view text) {
    return wrap_message(text, kMessageMaxLines + 4).size() <= kMessageMaxLines;
}

std::optional<ResolvedMessage> resolve_message(const MessageRequest& request, const formats::MessageTable& dial,
                                               const formats::MessageTable& pname, bool messages_on,
                                               PortraitRemap remap) {
    if (!messages_on || request.dialog == 0xA0) {
        return std::nullopt;
    }
    int speaker = request.speaker;
    unsigned variant = 0;
    std::string text;
    int clip_dialog = request.dialog;
    if (speaker >= 1000) {
        speaker -= 1000;
        if (speaker >= 100) {
            speaker -= 100;
            variant = 1;
        }
        text = request.own_text;
        if (!message_text_fits(text)) {
            OA4_LOG_WARN("ui", "own message text does not fit the box (max {} lines of {} px): '{}'", kMessageFitLines,
                         kMessageRowPixels, text);
        }
        clip_dialog += 990;
    } else {
        const auto& record = dial.at(static_cast<std::size_t>(request.dialog));
        text = record.text;
        variant = record.prefix2;
    }
    const auto& who = pname.at(static_cast<std::size_t>(speaker));
    unsigned portrait = who.prefix_number();
    bool remapped = false;
    const auto swap = [&](bool flag, unsigned from, unsigned to) {
        if (flag && portrait == from) {
            portrait = to;
            remapped = true;
        }
    };
    swap(remap.f2557, 0x11, 0x1F);
    swap(remap.f2559, 0x13, 0x14);
    swap(remap.f2558, 0x1C, 0x12);
    swap(remap.f2556, 0x1E, 0x0C);

    ResolvedMessage out;
    out.title = who.text;
    out.portrait = portrait;
    out.variant = variant;
    out.picture = std::format("F{:02}{}.256", portrait, variant);
    if (!remapped) {
        out.voice_clip = std::format("1{:02}{}.CD", portrait, clip_dialog);
    }
    out.lines = wrap_message(text);
    return out;
}

void MessageBox::open(Desktop& desktop, const ResolvedMessage& message, const VoiceHooks* voice) {
    OA4_LOG_SCOPE("MessageBox::open", "title={} portrait={} lines={}", message.title, message.portrait,
                  message.lines.size());
    const render::Rect screen = desktop.screen_area();
    origin_ = {screen.x + screen.w - kWidthOffset, screen.y + kY};
    desktop.hide_cursor();
    desktop.open_window(kWindowId, origin_.x, origin_.y);
    {
        const CursorPause pause(desktop);
        if (const auto* pic = desktop.resources().pictures != nullptr
                                  ? desktop.resources().pictures->picture(message.picture)
                                  : nullptr) {
            desktop.canvas().picture(*pic, origin_.x + 2, origin_.y + 6);
        } else {
            OA4_LOG_WARN("ui", "portrait picture {} is missing", message.picture);
        }
        const auto* font = desktop.resources().fonts.asc16l;
        if (font != nullptr) {
            draw_text16(desktop.canvas(), *font, message.title, origin_.x + 104, origin_.y + 28, colour::black);
            for (std::size_t i = 0; i < message.lines.size(); ++i) {
                draw_text16(desktop.canvas(), *font, message.lines[i], origin_.x + 104,
                            origin_.y + 47 + 19 * static_cast<std::int32_t>(i), colour::black);
            }
        }
    }
    desktop.show_cursor();
    wait_table_ = {make_box(kHitAbsolute, 32, screen.x, screen.y, screen.x + 639, screen.y + 399)};
    if (one_click_) {
        // The lower part of the box (y >= 400) is outside the original's wait table; one click there closes it too.
        const formats::FmtWindow& w = desktop.resources().fmt->window(kWindowId);
        wait_table_.push_back(make_box(kHitAbsolute, 32, origin_.x, origin_.y,
                                       origin_.x + static_cast<std::int32_t>(w.width) - 1,
                                       origin_.y + static_cast<std::int32_t>(w.height) - 1));
    }
    wait_table_.push_back(HitEntry{});
    voice_ = voice;
    open_ = true;
    if (voice_ != nullptr && voice_->start && !message.voice_clip.empty()) {
        voice_->start(message.voice_clip);
    }
}

void MessageBox::close(Desktop& desktop) {
    if (!open_) {
        return;
    }
    desktop.close_window(kWindowId, origin_.x, origin_.y);
    open_ = false;
}

bool MessageBox::update(Desktop& desktop) {
    if (!open_) {
        return true;
    }
    const std::array<const HitTable*, 1> tables{&wait_table_};
    const bool right_before = desktop.input().right_pressed_pending();
    const PollResult r = desktop.poll({.tables = tables});
    if (r.code == 0) {
        return false;
    }
    if (voice_ != nullptr && voice_->playing && voice_->playing()) {
        // voice_play (1000:0190) polls the held right button (INT 33 fn 3) and drains the keyboard, stopping on Esc.
        const bool right_click = r.code == event::escape && right_before && !desktop.input().right_pressed_pending();
        if (!one_click_ && r.code != event::escape) {
            return false;  // left clicks and other keys are lost while the clip plays
        }
        if (voice_->stop) {
            voice_->stop();
        }
        if (!one_click_ && !right_click) {
            OA4_LOG_DEBUG("ui", "message voice stopped by Esc; the box waits");
            return false;
        }
    }
    close(desktop);
    return true;
}

}  // namespace oa4::ui
