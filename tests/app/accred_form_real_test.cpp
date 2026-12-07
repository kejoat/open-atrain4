// The identification form against captures of the original (local only, never committed): A4_TEST_GAME_DIR = a game
// folder with ACCRED.LBM, SWITCH.VSC and ACCRED.EXE, A4_TEST_ACCRED_CAPTURES = a folder with raw 640 x 480 DOSBox
// captures of ACCRED.EXE taken after the steps below (acc1, acc2, acc3, b2, b3 .png). Everything except the mouse
// arrow (the DOS driver's) and the blinking cursor cell must match pixel for pixel.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "oa4/app/accred_form.hpp"
#include "oa4/content/png_decode.hpp"
#include "oa4/formats/byte_source.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using ui::Key;
using ui::KeyInput;

std::string env(const char* name) {
    std::string value;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, name) == 0 && raw != nullptr) {
        value = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv(name)) {  // NOLINT(concurrency-mt-unsafe)
        value = v;
    }
#endif
    return value;
}

struct Step {
    app::AccredForm& form;
    render::Point pointer{1, 1};
    void apply(std::vector<KeyInput> keys, bool click) {
        form.update(0, {.keys = keys, .pointer = pointer, .left_pressed = click});
        if (const auto to = form.take_pointer_request()) {
            pointer = *to;
        }
    }
    void click(render::Point at) {
        pointer = at;
        apply({}, true);
    }
    void type(const std::string& s) {
        std::vector<KeyInput> keys;
        for (const char c : s) {
            keys.push_back({.key = Key::character, .ch = c});
        }
        apply(keys, false);
    }
    void enter() { apply({{.key = Key::enter}}, false); }
};

// Counts the pixels of `form` that differ from the capture, outside `skip` boxes (x, y, w, h).
int mismatches(const app::AccredForm& form, const fs::path& capture, const std::vector<render::Rect>& skip) {
    const formats::FileSource src(capture);
    const std::vector<std::uint8_t> bytes = src.read_vector(0, static_cast<std::size_t>(src.size()));
    const content::DecodedPng png = content::decode_png(bytes, capture.string());
    REQUIRE(png.image.width == 640);
    REQUIRE(png.image.height == 480);
    REQUIRE(png.true_colour());
    render::Framebuffer8 fb({640, 480});
    form.draw(fb);
    int bad = 0;
    for (int y = 0; y < 480; ++y) {
        for (int x = 0; x < 640; ++x) {
            bool skipped = false;
            for (const render::Rect& r : skip) {
                skipped = skipped || (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h);
            }
            if (skipped) {
                continue;
            }
            const formats::Rgb c = form.palette().colors[fb.at({x, y})];
            const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 4;
            if (png.rgba[at] != c.r || png.rgba[at + 1] != c.g || png.rgba[at + 2] != c.b) {
                ++bad;
            }
        }
    }
    return bad;
}

}  // namespace

TEST_CASE("accred form: pixel match with captures of the original (A4_TEST_GAME_DIR, A4_TEST_ACCRED_CAPTURES)",
          "[app][accred][real]") {
    const std::string game = env("A4_TEST_GAME_DIR");
    const std::string captures = env("A4_TEST_ACCRED_CAPTURES");
    if (game.empty() || captures.empty()) {
        SKIP("A4_TEST_GAME_DIR / A4_TEST_ACCRED_CAPTURES not set");
    }
    const auto find = [&game](std::string_view name) -> std::optional<fs::path> {
        const fs::path p = fs::path(game) / std::string(name);
        return fs::exists(p) ? std::optional<fs::path>(p) : std::nullopt;
    };
    std::optional<app::AccredAssets> assets = app::load_accred_assets(find);
    REQUIRE(assets.has_value());
    CHECK(assets->sprites.sprites.size() == 3);
    CHECK(assets->sprites.sprites[0].width == 20);
    CHECK(assets->sprites.sprites[2].height == 100);
    CHECK(assets->font.first == 0x20);
    app::AccredForm form(std::move(*assets), ui::CursorImage{});
    Step s{form};
    const auto arrow = [](render::Point p) { return render::Rect{p.x - 2, p.y - 2, 20, 20}; };
    // The 8x8 block cursor after the text of the field being edited may be in either blink state.
    const auto cursor_cell = [](int field_y) { return render::Rect{221, field_y, 321, 26}; };

    CHECK(mismatches(form, fs::path(captures) / "acc1.png", {arrow({0, 0})}) == 0);
    s.click({43, 244});  // Mrs
    CHECK(mismatches(form, fs::path(captures) / "acc2.png", {arrow({43, 244})}) == 0);
    s.click({380, 176});  // name
    s.type("Smith");
    CHECK(mismatches(form, fs::path(captures) / "acc3.png", {arrow({380, 176}), cursor_cell(163)}) == 0);
    s.type("Jo");
    s.enter();
    s.type("Main St 1");
    s.enter();
    s.type("Berlin");
    s.enter();
    s.type("Germany");
    s.enter();  // the code field is being edited
    CHECK(mismatches(form, fs::path(captures) / "b2.png", {arrow({380, 176}), cursor_cell(362)}) == 0);
    s.type("secret");
    s.enter();
    CHECK(s.pointer == render::Point{594, 235});
    CHECK(mismatches(form, fs::path(captures) / "b3.png", {arrow({596, 240}), arrow({594, 235})}) == 0);
    CHECK(form.name_dat() == std::string("feminin SECRET\0", 15));
}
