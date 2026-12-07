#include "oa4/app/accred_form.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/lbm.hpp"

namespace oa4::app {

namespace {

// Inclusive pixel rectangles of the original's regions (the 0x10bda calls at 0x10012 in ACCRED.EXE), as x, y, w, h.
constexpr render::Rect inclusive(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2) {
    return {x1, y1, x2 - x1 + 1, y2 - y1 + 1};
}
const std::array<AccredForm::Region, 8> kRegions{{
    {0, inclusive(23, 160, 100, 195)},   // Mr
    {1, inclusive(29, 231, 105, 265)},   // Mrs
    {2, inclusive(221, 163, 541, 188)},  // name
    {3, inclusive(221, 202, 541, 227)},  // forename
    {4, inclusive(221, 241, 541, 266)},  // address, line 1
    {5, inclusive(221, 272, 542, 297)},  // address, line 2 (one pixel wider than the others)
    {6, inclusive(359, 362, 541, 387)},  // personal save file
    {7, inclusive(565, 225, 630, 253)},  // OK
}};

constexpr render::Point kRadioAt{33, 167};      // the Mr / Mrs picture (20x90 incl. both rings)
constexpr render::Point kOkColumnAt{565, 183};  // the OK picture (64x100 incl. both rail lamps)
constexpr render::Point kPointerAtOk{594, 235};
constexpr render::Point kPointerAtMr{44, 178};
constexpr std::int32_t kTextLeft = 8;       // text starts 8 px right of the field ...
constexpr std::int32_t kTextBaseline = 20;  // ... and its baseline is 20 px below the field's top
constexpr int kMaxWidthText = 285;          // 0x11d: a key is refused once the text is this wide
constexpr int kMaxWidthCode = 150;          // 0x96
constexpr std::uint8_t kCursorGlyph = 0xDB;
constexpr std::int64_t kBlinkHalfUs = 71'429;  // the original toggles every 5 loop passes, one per 70 Hz frame
constexpr int kStep = 10;                      // an arrow key moves the pointer by 10
constexpr int kRightLimit = 0x275;             // the pointer only moves right / down below these
constexpr int kDownLimit = 0x1D5;

// The character an unmodified key types (US layout), like the BIOS gave it; nullopt when it is not a text key.
std::optional<std::uint8_t> typed_code(const ui::KeyInput& k) {
    if (k.key != ui::Key::character || k.ctrl || k.alt) {
        return std::nullopt;
    }
    const bool shift = k.shift_left || k.shift_right;
    unsigned char c = static_cast<unsigned char>(k.ch);
    if (shift) {
        static constexpr std::string_view kPlain = "1234567890-=[];',./`\\";
        static constexpr std::string_view kShifted = "!@#$%^&*()_+{}:\"<>?~|";
        if (const std::size_t at = kPlain.find(static_cast<char>(c)); at != std::string_view::npos) {
            c = static_cast<unsigned char>(kShifted[at]);
        }
    }
    if (c >= 'a' && c <= 'z') {
        c = static_cast<unsigned char>(c - 0x20);  // the form types capitals only
    }
    if (c < 0x20 || c > 0xA5) {
        return std::nullopt;
    }
    return static_cast<std::uint8_t>(c);
}

}  // namespace

std::optional<AccredAssets> load_accred_assets(const FindMediaFile& find) {
    if (!find) {
        return std::nullopt;
    }
    const auto open = [&find](std::string_view name) -> std::unique_ptr<formats::FileSource> {
        if (const auto path = find(name)) {
            return std::make_unique<formats::FileSource>(*path);
        }
        OA4_LOG_INFO("accred", "{} is not in the data folder: no identification form", name);
        return nullptr;
    };
    try {
        const auto lbm = open("ACCRED.LBM");
        const auto vsc = open("SWITCH.VSC");
        const auto exe = open("ACCRED.EXE");
        if (!lbm || !vsc || !exe) {
            return std::nullopt;
        }
        formats::Lbm picture = formats::read_lbm(*lbm);
        AccredAssets assets;
        assets.background = std::move(picture.image);
        assets.palette = picture.palette;
        assets.sprites = formats::read_switch_vsc(*vsc);
        assets.font = formats::read_accred_font(*exe);
        return assets;
    } catch (const std::exception& e) {
        OA4_LOG_WARN("accred", "identification form data cannot be read: {}", e.what());
        return std::nullopt;
    }
}

std::span<const AccredForm::Region> AccredForm::regions() noexcept {
    return kRegions;
}

AccredForm::AccredForm(AccredAssets assets, ui::CursorImage cursor)
    : assets_(std::move(assets)), cursor_(cursor), text_(kFields), touched_(kFields, false) {
    if (assets_.background.width != static_cast<std::uint32_t>(kSize.w) ||
        assets_.background.height != static_cast<std::uint32_t>(kSize.h) ||
        assets_.background.pixels.size() != std::size_t{640} * 480) {
        throw std::invalid_argument("accred form: the picture must be 640x480");
    }
    if (assets_.sprites.sprites.size() < 3) {
        throw std::invalid_argument("accred form: SWITCH.VSC needs 3 sprites, has " +
                                    std::to_string(assets_.sprites.sprites.size()));
    }
    if (assets_.font.glyphs.empty()) {
        throw std::invalid_argument("accred form: the font has no glyphs");
    }
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const formats::Rgb& c = assets_.palette.colors[i];
        shown_palette_.colors[i] = {formats::expand_6bit(static_cast<std::uint8_t>(c.r >> 2U)),
                                    formats::expand_6bit(static_cast<std::uint8_t>(c.g >> 2U)),
                                    formats::expand_6bit(static_cast<std::uint8_t>(c.b >> 2U))};
    }
}

int AccredForm::region_at(render::Point p) const noexcept {
    for (const Region& r : kRegions) {
        if (p.x >= r.rect.x && p.x < r.rect.x + r.rect.w && p.y >= r.rect.y && p.y < r.rect.y + r.rect.h) {
            return r.id;
        }
    }
    return -1;
}

int AccredForm::max_width(int field) noexcept {
    return field == kFields - 1 ? kMaxWidthCode : kMaxWidthText;
}

std::optional<render::Point> AccredForm::take_pointer_request() noexcept {
    return std::exchange(pointer_request_, std::nullopt);
}

std::string AccredForm::name_dat() const {
    if (gender_ == 0) {
        return {};
    }
    std::string out = gender_ == 1 ? "masculin " : "feminin ";
    out += text_[kFields - 1];
    out.push_back('\0');
    return out;
}

void AccredForm::activate_field(int field) {
    active_ = field;
    touched_[static_cast<std::size_t>(field)] = true;
    blink_us_ = 0;
    OA4_LOG_TRACE("accred", "field {} active", field);
}

void AccredForm::finish_codes() {
    // The code field was left: with the gender chosen the OK button appears and the pointer jumps onto it, else the
    // pointer jumps to Mr.
    all_done_ = true;
    if (gender_ != 0) {
        ok_shown_ = true;
        pointer_request_ = kPointerAtOk;
    } else {
        pointer_request_ = kPointerAtMr;
    }
}

void AccredForm::end_field() {
    const int field = active_;
    OA4_LOG_DEBUG("accred", "field {} done: '{}'", field, text_[static_cast<std::size_t>(field)]);
    if (field + 1 < kFields) {
        activate_field(field + 1);  // Enter goes on to the next field, up to the code
        return;
    }
    active_ = -1;
    finish_codes();
}

void AccredForm::field_key(const ui::KeyInput& key) {
    std::string& text = text_[static_cast<std::size_t>(active_)];
    switch (key.key) {
        case ui::Key::enter:
            end_field();
            return;
        case ui::Key::escape:
            text.clear();  // Esc empties the field and stays in it
            return;
        case ui::Key::backspace:
            if (!text.empty()) {
                text.pop_back();
            }
            return;
        default:
            break;
    }
    if (const auto typed = typed_code(key)) {
        if (assets_.font.text_width(text) < max_width(active_)) {
            text.push_back(static_cast<char>(*typed));
        }
    }
}

void AccredForm::handle_click(int id) {
    switch (id) {
        case mr:
        case mrs:
            gender_ = id == mr ? 1 : 2;
            if (all_done_) {
                ok_shown_ = true;
                pointer_request_ = kPointerAtOk;
            }
            OA4_LOG_DEBUG("accred", "gender {}", gender_);
            return;
        case name:
        case forename:
        case address1:
        case address2:
        case code:
            activate_field(id - name);
            return;
        case ok:
            if (ok_shown_) {
                finished_ = true;
                completed_ = true;
                OA4_LOG_INFO("accred", "OK: NAME.DAT would hold {} bytes (gender {}, code '{}')", name_dat().size(),
                             gender_, text_[kFields - 1]);
            }
            return;
        default:
            return;
    }
}

void AccredForm::update(std::int64_t elapsed_us, const Input& input) {
    if (finished_) {
        return;
    }
    blink_us_ += std::max<std::int64_t>(0, elapsed_us);
    render::Point pointer = input.pointer;
    bool click = input.left_pressed;
    for (const ui::KeyInput& key : input.keys) {
        if (finished_) {
            break;
        }
        if (active_ >= 0) {
            field_key(key);
            click = false;  // a click during an edit is ignored (the original's edit loop reads keys only)
            continue;
        }
        const bool plain = !key.shift_left && !key.shift_right && !key.ctrl && !key.alt;
        if (key.key == ui::Key::escape && skippable_) {
            finished_ = true;
        } else if (key.key == ui::Key::left) {
            pointer.x = std::max(0, pointer.x - kStep);
        } else if (key.key == ui::Key::right && pointer.x < kRightLimit) {
            pointer.x = std::min(kSize.w - 1, pointer.x + kStep);
        } else if (key.key == ui::Key::up) {
            pointer.y = std::max(0, pointer.y - kStep);
        } else if (key.key == ui::Key::down && pointer.y < kDownLimit) {
            pointer.y = std::min(kSize.h - 1, pointer.y + kStep);
        } else if (plain && (key.key == ui::Key::enter || (key.key == ui::Key::character && key.ch == ' '))) {
            handle_click(region_at(pointer));
        }
    }
    if (pointer != input.pointer) {
        pointer_request_ = pointer;
    }
    if (finished_) {
        return;
    }
    if (click && active_ < 0) {
        handle_click(region_at(pointer));
    } else if (skippable_ && input.right_pressed && active_ < 0) {
        finished_ = true;
    }
}

void AccredForm::draw_text(render::Framebuffer8& canvas, render::Point origin, int x, int y, const std::string& text,
                           std::uint8_t colour) const {
    for (const char ch : text) {
        const formats::FormGlyph* g = assets_.font.glyph(static_cast<std::uint8_t>(ch));
        if (g == nullptr) {
            continue;  // the original skips codes without a glyph
        }
        if (!g->pixels.empty()) {
            for (int row = 0; row < g->height; ++row) {
                for (int col = 0; col < g->width; ++col) {
                    const std::uint8_t v = g->pixels[static_cast<std::size_t>(row * g->width + col)];
                    if (v == 0) {
                        continue;
                    }
                    // Glyph pixels use colour slot 2; the original maps that slot to the field's text colour.
                    canvas.put({origin.x + x - g->left + col, origin.y + y - g->top + row}, v == 2 ? colour : v);
                }
            }
        }
        x += g->advance + formats::FormFont::kSpacing;
    }
}

void AccredForm::draw(render::Framebuffer8& canvas, std::optional<render::Point> pointer) const {
    const render::Point origin{(canvas.width() - kSize.w) / 2, (canvas.height() - kSize.h) / 2};
    canvas.fill(0);
    for (std::int32_t y = 0; y < kSize.h; ++y) {
        const std::int32_t cy = origin.y + y;
        if (cy < 0 || cy >= canvas.height()) {
            continue;
        }
        std::span<std::uint8_t> out = canvas.row(cy);
        for (std::int32_t x = 0; x < kSize.w; ++x) {
            const std::int32_t cx = origin.x + x;
            if (cx >= 0 && cx < canvas.width()) {
                out[static_cast<std::size_t>(cx)] =
                    assets_.background.pixels[static_cast<std::size_t>(y * kSize.w + x)];
            }
        }
    }
    const auto blit = [&](const formats::SwitchSprite& s, render::Point at) {
        for (std::uint32_t y = 0; y < s.height; ++y) {
            for (std::uint32_t x = 0; x < s.width; ++x) {
                canvas.put(
                    {origin.x + at.x + static_cast<std::int32_t>(x), origin.y + at.y + static_cast<std::int32_t>(y)},
                    s.pixels[y * s.width + x]);
            }
        }
    };
    if (gender_ != 0) {
        blit(assets_.sprites.sprites[static_cast<std::size_t>(gender_ - 1)], kRadioAt);
    }
    if (ok_shown_) {
        blit(assets_.sprites.sprites[2], kOkColumnAt);
    }
    for (int f = 0; f < kFields; ++f) {
        const bool active = f == active_;
        if (!active && !touched_[static_cast<std::size_t>(f)]) {
            continue;  // untouched: the picture's own field
        }
        const Region& r = kRegions[static_cast<std::size_t>(name + f)];
        canvas.fill_rect({origin.x + r.rect.x, origin.y + r.rect.y, r.rect.w, r.rect.h},
                         active ? kAccredFieldActive : kAccredFieldIdle);
        std::string shown = text_[static_cast<std::size_t>(f)];
        if (active) {
            // The cursor is a block character appended to the text, replaced by a blank half of the time.
            const bool on = (blink_us_ / kBlinkHalfUs) % 2 == 0;
            shown.push_back(on ? static_cast<char>(kCursorGlyph) : ' ');
        }
        draw_text(canvas, origin, r.rect.x + kTextLeft, r.rect.y + kTextBaseline, shown,
                  active ? kAccredTextActive : kAccredTextDone);
    }
    if (pointer) {
        // The game's own arrow (the original shows the DOS mouse driver's), tip at the pointer.
        for (int i = 0; i < ui::CursorImage::kSize * ui::CursorImage::kSize; ++i) {
            if (cursor_.mask[static_cast<std::size_t>(i)] != 0) {
                continue;
            }
            canvas.put({pointer->x - ui::CursorImage::kHotspotOffset + i % ui::CursorImage::kSize,
                        pointer->y - ui::CursorImage::kHotspotOffset + i / ui::CursorImage::kSize},
                       cursor_.colour[static_cast<std::size_t>(i)]);
        }
    }
}

}  // namespace oa4::app
