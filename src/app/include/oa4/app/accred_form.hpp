#pragma once
// The identification form of ACCRED.EXE, which the launcher runs between the two video lists of the start (docs/spec/
// formats/accred.md): ACCRED.LBM as the picture, the sprites of SWITCH.VSC for the Mr / Mrs choice and the OK
// button, a proportional font for the text fields. Without SDL: GameApp feeds the pointer, the keys and the time; the
// form draws into the canvas (640x480, centred) and shows its own palette.
//
// What the player enters is thrown away except the Mr / Mrs choice and the "personal save file" code, which the
// original writes to NAME.DAT (gender word + code + NUL); name, forename and address are never stored.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "oa4/app/video_player.hpp"
#include "oa4/formats/accred.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/cursor.hpp"
#include "oa4/ui/input.hpp"

namespace oa4::app {

struct AccredAssets {
    formats::IndexedImage background;  // ACCRED.LBM, 640x480
    formats::Palette palette;          // its CMAP, 8-bit values (shown through the VGA DAC: v >> 2)
    formats::SwitchLibrary sprites;    // SWITCH.VSC: Mr chosen, Mrs chosen, OK column
    formats::FormFont font;            // from ACCRED.EXE
};

// ACCRED.LBM, SWITCH.VSC and ACCRED.EXE from the data folder; nullopt (logged) when one is missing or unreadable,
// e.g. in an edition without the launcher's files.
[[nodiscard]] std::optional<AccredAssets> load_accred_assets(const FindMediaFile& find);

class AccredForm {
public:
    static constexpr render::Size kSize{640, 480};
    static constexpr int kFields = 5;  // name, forename, address 1, address 2, personal save file code

    // The form's regions (docs/spec/formats/accred.md; inclusive pixel rectangles, ids as in the original).
    struct Region {
        int id;
        render::Rect rect;  // x, y, w, h
    };
    [[nodiscard]] static std::span<const Region> regions() noexcept;

    // Throws std::invalid_argument when the assets do not fit the form (picture size, fewer than 3 sprites, no glyphs).
    AccredForm(AccredAssets assets, ui::CursorImage cursor);

    struct Input {
        std::span<const ui::KeyInput> keys;
        render::Point pointer;       // in form coordinates (canvas position minus the form's origin)
        bool left_pressed = false;   // a click since the last update
        bool right_pressed = false;  // Modern only (see skippable)
    };
    // Advances by `elapsed_us` (the cursor blinks).
    void update(std::int64_t elapsed_us, const Input& input);
    // Where the original moved the pointer (to the next button, or by an arrow key): form coordinates; read once.
    [[nodiscard]] std::optional<render::Point> take_pointer_request() noexcept;

    // Classic is exact: the form only ends with OK. A skippable form (Modern) also ends with Esc or a right click while
    // no field is being edited; nothing is written then.
    void set_skippable(bool skippable) noexcept { skippable_ = skippable; }
    [[nodiscard]] bool finished() const noexcept { return finished_; }
    [[nodiscard]] bool completed() const noexcept { return completed_; }  // ended with OK (NAME.DAT content valid)
    // NAME.DAT as the original writes it: "masculin " or "feminin ", the code, one NUL. Empty before the choice.
    [[nodiscard]] std::string name_dat() const;

    // The form on `canvas`, centred; the rest of the canvas is index 0. The pointer is drawn at `pointer` (canvas
    // coordinates) when it is given.
    void draw(render::Framebuffer8& canvas, std::optional<render::Point> pointer = std::nullopt) const;
    // The form's palette as the VGA DAC shows it.
    [[nodiscard]] const formats::Palette& palette() const noexcept { return shown_palette_; }

    // For tests and logs.
    [[nodiscard]] int active_field() const noexcept { return active_; }
    [[nodiscard]] const std::string& field_text(int field) const { return text_.at(static_cast<std::size_t>(field)); }
    [[nodiscard]] bool ok_shown() const noexcept { return ok_shown_; }
    [[nodiscard]] int gender() const noexcept { return gender_; }  // 0 none, 1 Mr, 2 Mrs

private:
    enum Id : int { mr = 0, mrs = 1, name = 2, forename = 3, address1 = 4, address2 = 5, code = 6, ok = 7 };

    void handle_click(int id);
    void activate_field(int field);
    void end_field();
    void field_key(const ui::KeyInput& key);
    void finish_codes();
    [[nodiscard]] int region_at(render::Point p) const noexcept;
    [[nodiscard]] static int max_width(int field) noexcept;
    void draw_text(render::Framebuffer8& canvas, render::Point origin, int x, int y, const std::string& text,
                   std::uint8_t colour) const;

    AccredAssets assets_;
    ui::CursorImage cursor_;
    formats::Palette shown_palette_;
    std::vector<std::string> text_;  // kFields entries
    std::vector<bool> touched_;      // a field that was edited once keeps its 0x20 fill (x2 of address 2 reaches 542)
    int active_ = -1;                // field in edit mode, -1 none
    int gender_ = 0;
    bool all_done_ = false;  // the code field has been left once
    bool ok_shown_ = false;
    bool finished_ = false;
    bool completed_ = false;
    bool skippable_ = false;
    std::int64_t blink_us_ = 0;
    std::optional<render::Point> pointer_request_;
};

// Indices of the form's colours (the original's palette entries).
inline constexpr std::uint8_t kAccredFieldIdle = 0x20;
inline constexpr std::uint8_t kAccredFieldActive = 0x22;
inline constexpr std::uint8_t kAccredTextActive = 0x29;
inline constexpr std::uint8_t kAccredTextDone = 0x2C;

}  // namespace oa4::app
