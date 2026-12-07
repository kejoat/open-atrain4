// The ACCRED.EXE identification form (docs/spec/formats/accred.md) on synthetic assets: regions, the chain of fields,
// when OK appears, what NAME.DAT holds, the drawing rules measured against the original's screen.
#include "oa4/app/accred_form.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "../formats/accred_writer.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/lbm.hpp"

namespace {

using namespace oa4;
namespace acc = oa4::test::accred;
using ui::Key;
using ui::KeyInput;

constexpr std::uint8_t kBackground = 100;

std::uint8_t bg(int x, int y) {
    for (const app::AccredForm::Region& r : app::AccredForm::regions()) {
        // The picture's own fields are as wide as their regions, except the second address line, whose region (and
        // fill) is one pixel wider.
        const int width = r.id == 5 ? r.rect.w - 1 : r.rect.w;
        if (r.id >= 2 && r.id <= 6 && x >= r.rect.x && x < r.rect.x + width && y >= r.rect.y &&
            y < r.rect.y + r.rect.h) {
            return 32;
        }
    }
    return kBackground;
}
std::uint8_t s0(int, int) {
    return 0xA0;
}
std::uint8_t s1(int, int) {
    return 0xA1;
}
std::uint8_t s2(int x, int y) {
    return static_cast<std::uint8_t>(0xB0 + ((x + y) & 7));
}

app::AccredAssets assets() {
    app::AccredAssets a;
    formats::Lbm lbm = formats::read_lbm(formats::MemorySource("a.lbm", acc::lbm_file(bg)));
    a.background = std::move(lbm.image);
    a.palette = lbm.palette;
    a.sprites = formats::read_switch_vsc(
        formats::MemorySource("s.vsc", acc::vsc_file({{20, 90, s0}, {20, 90, s1}, {64, 100, s2}})));
    a.font = formats::read_accred_font(formats::MemorySource("a.exe", acc::exe_with_font(64)));
    return a;
}

ui::CursorImage arrow() {
    ui::CursorImage c;
    c.mask.fill(0xFF);
    c.mask[0] = 0;  // one pixel at the image's corner
    c.colour[0] = 0x0F;
    return c;
}

struct Form {
    app::AccredForm form{assets(), arrow()};
    render::Point pointer{1, 1};

    void step(std::vector<KeyInput> keys = {}, bool click = false, bool right = false, std::int64_t us = 0) {
        form.update(us, {.keys = keys, .pointer = pointer, .left_pressed = click, .right_pressed = right});
        if (const auto to = form.take_pointer_request()) {
            pointer = *to;
        }
    }
    void click(render::Point at) {
        pointer = at;
        step({}, true);
    }
    void type(const std::string& s) {
        std::vector<KeyInput> keys;
        for (const char c : s) {
            keys.push_back({.key = Key::character, .ch = c});
        }
        step(keys);
    }
    void enter() { step({{.key = Key::enter}}); }
    [[nodiscard]] render::Framebuffer8 draw(std::optional<render::Point> at = std::nullopt) const {
        render::Framebuffer8 fb({640, 480});
        form.draw(fb, at);
        return fb;
    }
};

}  // namespace

TEST_CASE("accred form: the regions are the original's inclusive rectangles", "[app][accred]") {
    const auto regions = app::AccredForm::regions();
    REQUIRE(regions.size() == 8);
    CHECK(regions[2].rect == render::Rect{221, 163, 321, 26});  // (221,163)-(541,188)
    CHECK(regions[5].rect == render::Rect{221, 272, 322, 26});  // one pixel wider than the others
    CHECK(regions[7].rect == render::Rect{565, 225, 66, 29});
}

TEST_CASE("accred form: Mr / Mrs draw their picture at (33,167); the OK column needs the code and a choice",
          "[app][accred]") {
    Form f;
    CHECK(f.draw().at({33, 167}) == kBackground);
    f.click({30, 170});
    CHECK(f.form.gender() == 1);
    CHECK(f.draw().at({33, 167}) == 0xA0);
    CHECK(f.draw().at({52, 256}) == 0xA0);  // the picture is 20x90: it also covers the Mrs ring
    f.click({40, 240});
    CHECK(f.form.gender() == 2);
    CHECK(f.draw().at({33, 167}) == 0xA1);
    CHECK_FALSE(f.form.ok_shown());
    f.click({600, 240});  // OK before it exists does nothing
    CHECK_FALSE(f.form.finished());
}

TEST_CASE("accred form: Enter walks through the fields, the code ends them, OK appears and the pointer jumps to it",
          "[app][accred]") {
    Form f;
    f.click({40, 170});   // Mr
    f.click({300, 175});  // name
    CHECK(f.form.active_field() == 0);
    f.type("smith");
    CHECK(f.form.field_text(0) == "SMITH");  // capitals only
    f.enter();
    CHECK(f.form.active_field() == 1);
    f.enter();
    CHECK(f.form.active_field() == 2);
    f.enter();
    CHECK(f.form.active_field() == 3);
    f.enter();
    CHECK(f.form.active_field() == 4);  // the personal save file code
    f.type("Sec ret");
    CHECK_FALSE(f.form.ok_shown());
    f.enter();
    CHECK(f.form.active_field() == -1);
    CHECK(f.form.ok_shown());
    CHECK(f.pointer == render::Point{594, 235});  // the original puts the pointer on OK
    CHECK(f.draw().at({565, 183}) == 0xB0);       // the OK column (64x100) at (565,183)
    CHECK(f.draw().at({565 + 3, 183 + 2}) == 0xB5);
    CHECK_FALSE(f.form.finished());
    f.step({}, true);  // the click at the pointer
    CHECK(f.form.finished());
    CHECK(f.form.completed());
    CHECK(f.form.name_dat() == std::string("masculin SEC RET\0", 17));
}

TEST_CASE("accred form: without a choice the pointer goes to Mr; the choice afterwards shows OK", "[app][accred]") {
    Form f;
    f.click({300, 175});
    for (int i = 0; i < 5; ++i) {
        f.enter();
    }
    CHECK_FALSE(f.form.ok_shown());
    CHECK(f.pointer == render::Point{44, 178});
    f.step({}, true);  // the pointer is on Mr: a click chooses it
    CHECK(f.form.gender() == 1);
    CHECK(f.form.ok_shown());
    CHECK(f.pointer == render::Point{594, 235});
    f.click({40, 240});  // Mrs instead; OK stays
    CHECK(f.form.gender() == 2);
    CHECK(f.form.ok_shown());
    f.step({{.key = Key::enter}});  // Enter acts as a click at the pointer (on OK)
    CHECK(f.form.finished());
    CHECK(f.form.name_dat() == std::string("feminin \0", 9));
}

TEST_CASE("accred form: field editing keys", "[app][accred]") {
    Form f;
    f.click({300, 175});
    f.type("ab");
    f.step({{.key = Key::backspace}});
    CHECK(f.form.field_text(0) == "A");
    f.step({{.key = Key::character, .ch = '1', .shift_left = true}});
    CHECK(f.form.field_text(0) == "A!");  // US layout: shift+1
    f.step({{.key = Key::other}, {.key = Key::left}, {.key = Key::character, .ch = 'x', .ctrl = true}});
    CHECK(f.form.field_text(0) == "A!");  // keys without a character do nothing, Tab included
    f.step({{.key = Key::escape}});
    CHECK(f.form.field_text(0).empty());  // Esc empties the field and stays in it
    CHECK(f.form.active_field() == 0);
    f.step({{.key = Key::backspace}});
    CHECK(f.form.field_text(0).empty());
    f.step({}, true);  // a click while editing is ignored
    CHECK(f.form.active_field() == 0);
}

TEST_CASE("accred form: a key is refused once the text is as wide as 285 (code: 150) pixels", "[app][accred]") {
    Form f;
    f.click({300, 175});
    f.type(std::string(60, 'w'));
    // 7 pixels per glyph (advance 6 + 1): 40 glyphs are 279 wide (< 285) and take one more; 41 glyphs = 286 stop it.
    CHECK(f.form.field_text(0).size() == 41);
    for (int i = 0; i < 4; ++i) {
        f.enter();
    }
    CHECK(f.form.active_field() == 4);
    f.type(std::string(60, 'w'));
    CHECK(f.form.field_text(4).size() == 22);  // 21 glyphs = 146 < 150 take one more
}

TEST_CASE("accred form: the arrow keys move the pointer by 10 with the original's limits, Enter and Space click",
          "[app][accred]") {
    Form f;
    f.pointer = {100, 100};
    f.step({{.key = Key::right}});
    CHECK(f.pointer == render::Point{110, 100});
    f.step({{.key = Key::down}, {.key = Key::down}});
    CHECK(f.pointer == render::Point{110, 120});
    f.step({{.key = Key::left}, {.key = Key::up}});
    CHECK(f.pointer == render::Point{100, 110});
    f.pointer = {629, 469};
    f.step({{.key = Key::right}, {.key = Key::down}});
    CHECK(f.pointer == render::Point{629, 469});  // right and down stop at 0x275 / 0x1D5
    f.pointer = {5, 3};
    f.step({{.key = Key::left}, {.key = Key::up}});
    CHECK(f.pointer == render::Point{0, 0});
    f.pointer = {40, 240};  // on Mrs
    f.step({{.key = Key::character, .ch = ' '}});
    CHECK(f.form.gender() == 2);
    f.pointer = {300, 175};  // on the name field
    f.step({{.key = Key::enter}});
    CHECK(f.form.active_field() == 0);
}

TEST_CASE("accred form: fields are filled 0x22 while edited, then 0x20 with the text in 0x2C; the cursor blinks",
          "[app][accred]") {
    Form f;
    f.click({300, 175});
    f.type("A");
    // text at (field x + 8, baseline field y + 20); the glyph reaches 8 rows above the baseline: a 5x8 box
    render::Framebuffer8 active = f.draw();
    CHECK(active.at({222, 164}) == app::kAccredFieldActive);
    CHECK(active.at({229, 175}) == app::kAccredTextActive);
    CHECK(active.at({233, 182}) == app::kAccredTextActive);
    CHECK(active.at({234, 175}) == app::kAccredFieldActive);
    CHECK(active.at({229 + 7, 175}) == app::kAccredTextActive);  // the block cursor after "A" (advance 6 + 1)
    f.step({}, false, false, 71'429);                            // half a period later the cursor is a blank
    CHECK(f.draw().at({229 + 7, 175}) == app::kAccredFieldActive);
    f.step({}, false, false, 71'429);
    CHECK(f.draw().at({229 + 7, 175}) == app::kAccredTextActive);
    f.enter();  // on to the forename: the name field is idle now
    render::Framebuffer8 idle = f.draw();
    CHECK(idle.at({222, 164}) == app::kAccredFieldIdle);
    CHECK(idle.at({229, 175}) == app::kAccredTextDone);
    CHECK(idle.at({229 + 7, 175}) == app::kAccredFieldIdle);  // no cursor any more
    CHECK(idle.at({222, 203}) == app::kAccredFieldActive);
}

TEST_CASE("accred form: an untouched field is the picture's own; the second address line reaches x = 542 once used",
          "[app][accred]") {
    Form f;
    CHECK(f.draw().at({542, 285}) == kBackground);
    f.click({300, 285});  // address, line 2
    CHECK(f.draw().at({542, 285}) == app::kAccredFieldActive);
    f.enter();  // leaves it for the code field
    CHECK(f.draw().at({542, 285}) == app::kAccredFieldIdle);
    CHECK(f.draw().at({542, 175}) == kBackground);  // the name field was never used
}

TEST_CASE("accred form: Classic only ends with OK, a skippable form also with Esc or a right click", "[app][accred]") {
    {
        Form f;
        f.step({{.key = Key::escape}}, false, true);
        CHECK_FALSE(f.form.finished());
    }
    {
        Form f;
        f.form.set_skippable(true);
        f.step({{.key = Key::escape}});
        CHECK(f.form.finished());
        CHECK_FALSE(f.form.completed());
        CHECK(f.form.name_dat().empty());
    }
    {
        Form f;
        f.form.set_skippable(true);
        f.step({}, false, true);
        CHECK(f.form.finished());
    }
    {
        Form f;
        f.form.set_skippable(true);
        f.click({300, 175});
        f.step({{.key = Key::escape}}, false, true);  // while a field is edited both belong to the field
        CHECK_FALSE(f.form.finished());
    }
}

TEST_CASE("accred form: the palette is shown through the VGA DAC (value >> 2, widened) and the pointer is drawn",
          "[app][accred]") {
    Form f;
    // CMAP entry i = (i, 2i, 3i) mod 256: index 100 = (100, 200, 44)
    CHECK(f.form.palette().colors[100] ==
          formats::Rgb{formats::expand_6bit(25), formats::expand_6bit(50), formats::expand_6bit(11)});
    render::Framebuffer8 fb = f.draw(render::Point{200, 50});
    CHECK(fb.at({199, 49}) == 0x0F);  // the arrow's image is drawn at pointer - 1
    CHECK(fb.at({200, 50}) == kBackground);
}

TEST_CASE("accred form: assets that do not fit are refused", "[app][accred]") {
    app::AccredAssets bad = assets();
    bad.background.width = 320;
    CHECK_THROWS_AS(app::AccredForm(bad, arrow()), std::invalid_argument);
    app::AccredAssets few = assets();
    few.sprites.sprites.resize(2);
    CHECK_THROWS_AS(app::AccredForm(few, arrow()), std::invalid_argument);
    app::AccredAssets nofont = assets();
    nofont.font.glyphs.clear();
    CHECK_THROWS_AS(app::AccredForm(nofont, arrow()), std::invalid_argument);
}

TEST_CASE("accred form: drawn centred on a wider canvas", "[app][accred]") {
    Form f;
    render::Framebuffer8 wide({960, 540}, 9);
    f.form.draw(wide);
    CHECK(wide.at({160, 30}) == kBackground);  // the picture's corner at ((960-640)/2, (540-480)/2)
    CHECK(wide.at({10, 10}) == 0);             // outside: index 0
}
