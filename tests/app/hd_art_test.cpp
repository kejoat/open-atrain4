// HD art in the game window (D6 (b), app/hd_layers.hpp): the composer's layers and the canvas alpha, checked against
// a CPU model of the window's drawing (layers, then the canvas blended over them), and the game's wiring (layer plane,
// HD map picture, vanilla canvas unchanged). Synthetic pictures and palettes only.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "../ui/ui_test_support.hpp"
#include "oa4/app/game_app.hpp"
#include "oa4/app/hd_layers.hpp"
#include "oa4/app/news_notices.hpp"
#include "oa4/formats/hd_image.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/hd_canvas.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/layer_plane.hpp"
#include "oa4/ui/map_scroll.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using namespace oa4::ui::test;

formats::Palette test_palette(int shift = 0) {
    formats::Palette p;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const int v = static_cast<int>(i);
        p.colors[i] = {.r = static_cast<std::uint8_t>((v * 3 + shift) & 0xFF),
                       .g = static_cast<std::uint8_t>((v * 7) & 0xFF),
                       .b = static_cast<std::uint8_t>((255 - v) & 0xFF)};
    }
    return p;
}

// Nearest-neighbour upscale of an indexed picture (what a 2x "HD" copy of 1x art looks like).
formats::HdImage upscaled(const formats::IndexedImage& img, std::int32_t k) {
    formats::IndexedImage big{img.width * static_cast<std::uint32_t>(k), img.height * static_cast<std::uint32_t>(k),
                              std::vector<std::uint8_t>(img.pixels.size() * static_cast<std::size_t>(k * k))};
    for (std::uint32_t y = 0; y < big.height; ++y) {
        for (std::uint32_t x = 0; x < big.width; ++x) {
            big.pixels[static_cast<std::size_t>(y) * big.width + x] =
                img.pixels[static_cast<std::size_t>(y / static_cast<std::uint32_t>(k)) * img.width +
                           x / static_cast<std::uint32_t>(k)];
        }
    }
    return formats::make_hd_image(big, k);
}

class FakeArt final : public app::ArtSource {
public:
    std::map<const formats::IndexedImage*, formats::HdImage> pictures;
    formats::Palette reference = test_palette();
    std::vector<std::int32_t> picture_k{2};
    std::vector<std::int32_t> sprite_k;
    render::HdSpriteSet sprites{.scale = 2, .sprites = {}, .reference = &reference};
    std::uint64_t gen = 1;

    void apply_mods(const app::GameMods* /*mods*/) override { ++gen; }
    [[nodiscard]] std::uint64_t generation() const noexcept override { return gen; }
    [[nodiscard]] std::vector<std::int32_t> sprite_scales() const override { return sprite_k; }
    [[nodiscard]] std::vector<std::int32_t> picture_scales() const override { return picture_k; }
    [[nodiscard]] const render::HdSpriteSet* hd_sprites(std::int32_t scale) override {
        return scale == sprites.scale && !sprite_k.empty() ? &sprites : nullptr;
    }
    [[nodiscard]] HdPicture hd_picture(const formats::IndexedImage& p, std::int32_t scale) override {
        const auto it = pictures.find(&p);
        if (it == pictures.end() || it->second.scale != scale) {
            return {};
        }
        return {.image = &it->second, .reference = &reference};
    }
};

// What platform::Window::present shows: the layers (bottom first, clipped, nearest neighbour, alpha 0 skipped when
// blending), then the canvas at `where`, blended (alpha 0 shows what is below).
std::vector<std::uint32_t> present(const render::Rgba32Image& canvas, const std::vector<app::PresentedLayer>& layers,
                                   const render::Presentation& where) {
    const render::Size out{where.dest.x + where.dest.w, where.dest.y + where.dest.h};
    std::vector<std::uint32_t> px(static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h), 0);
    const auto at = [](std::int32_t x, std::int32_t y, std::int32_t w) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
    };
    const auto pixel = [&at](const render::Rgba32Image& img, std::int32_t x, std::int32_t y) {
        const std::uint8_t* p = img.bytes.data() + at(x, y, img.size.w) * 4;
        return std::array<std::uint8_t, 4>{p[0], p[1], p[2], p[3]};
    };
    const auto pack = [](const std::array<std::uint8_t, 4>& c) {
        return (std::uint32_t{c[0]} << 16U) | (std::uint32_t{c[1]} << 8U) | c[2];
    };
    for (const app::PresentedLayer& l : layers) {
        for (std::int32_t y = l.clip.y; y < l.clip.y + l.clip.h && y < out.h; ++y) {
            for (std::int32_t x = l.clip.x; x < l.clip.x + l.clip.w && x < out.w; ++x) {
                const std::int32_t tx = (x - l.dest.x) * l.image->size.w / l.dest.w;
                const std::int32_t ty = (y - l.dest.y) * l.image->size.h / l.dest.h;
                const auto c = pixel(*l.image, tx, ty);
                if (!l.blend || c[3] != 0) {
                    px[at(x, y, out.w)] = pack(c);
                }
            }
        }
    }
    for (std::int32_t y = where.dest.y; y < out.h; ++y) {
        for (std::int32_t x = where.dest.x; x < out.w; ++x) {
            const auto c = pixel(canvas, (x - where.dest.x) / where.scale, (y - where.dest.y) / where.scale);
            if (c[3] != 0) {
                px[at(x, y, out.w)] = pack(c);
            }
        }
    }
    return px;
}

render::Presentation at_scale(render::Size logical, std::int32_t s) {
    return {.logical = logical, .dest = {0, 0, logical.w * s, logical.h * s}, .scale = s, .smooth = false};
}

std::uint32_t rgb(formats::Rgb c) {
    return (std::uint32_t{c.r} << 16U) | (std::uint32_t{c.g} << 8U) | c.b;
}

}  // namespace

TEST_CASE("HD composer: without HD art the canvas converts exactly as before", "[app][hd]") {
    render::Framebuffer8 fb({40, 30});
    for (std::size_t i = 0; i < fb.pixels().size(); ++i) {
        fb.pixels()[i] = static_cast<std::uint8_t>(i * 13);
    }
    const formats::Palette pal = test_palette();
    const formats::Palette win = test_palette(50);
    const std::vector<render::Rect> areas{{5, 5, 10, 10}};
    render::Rgba32Image expected;
    const std::vector<render::PaletteRegion> regions{{.rect = areas[0], .palette = &win}};
    render::to_rgba32(fb, pal, regions, expected);

    FakeArt art;
    app::HdComposer composer(&art);
    render::Rgba32Image out;
    composer.compose(fb, {}, {.base = &pal, .window = &win, .window_areas = areas}, out);
    CHECK(out.bytes == expected.bytes);
    CHECK(composer.layers(at_scale(fb.size(), 2)).empty());

    // A plane with only plain tags (no HD art drawn): the same bytes, no layers.
    ui::LayerPlane plane;
    plane.reset(fb.size());
    composer.compose(fb, {.plane = &plane, .map = {}, .picture_scale = 2},
                     {.base = &pal, .window = &win, .window_areas = areas}, out);
    CHECK(out.bytes == expected.bytes);
    CHECK(composer.layers(at_scale(fb.size(), 2)).empty());
}

TEST_CASE("HD composer: an HD picture equal to the upscaled original shows the same picture", "[app][hd]") {
    render::Framebuffer8 fb({32, 16}, 3);
    ui::LayerPlane plane;
    plane.reset(fb.size());
    ui::Canvas canvas(fb);
    canvas.set_layers(&plane);
    formats::IndexedImage pic{8, 4, std::vector<std::uint8_t>(32)};
    for (std::size_t i = 0; i < pic.pixels.size(); ++i) {
        pic.pixels[i] = static_cast<std::uint8_t>(40 + i);
    }
    canvas.picture(pic, 4, 4);
    FakeArt art;
    art.pictures[&pic] = upscaled(pic, 2);
    const formats::Palette pal = art.reference;

    app::HdComposer composer(&art);
    render::Rgba32Image out;
    composer.compose(fb, {.plane = &plane, .map = {}, .picture_scale = 2}, {.base = &pal}, out);
    CHECK(composer.has_pictures());
    CHECK(composer.hd_pixels() == 32);
    render::Rgba32Image plain;
    render::to_rgba32(fb, pal, plain);
    const render::Presentation where = at_scale(fb.size(), 2);
    CHECK(present(out, composer.layers(where), where) == present(plain, {}, where));

    // A pixel drawn over the picture without a tag (the cursor): the canvas shows it.
    fb.put({5, 5}, 200);
    composer.compose(fb, {.plane = &plane, .map = {}, .picture_scale = 2}, {.base = &pal}, out);
    CHECK(composer.hd_pixels() == 31);
    render::to_rgba32(fb, pal, plain);
    CHECK(present(out, composer.layers(where), where) == present(plain, {}, where));

    // Presentation at 1x, or pictures at another scale: no layers, alpha everywhere 255.
    composer.compose(fb, {.plane = &plane, .map = {}, .picture_scale = 1}, {.base = &pal}, out);
    CHECK_FALSE(composer.has_pictures());
    CHECK(out.bytes == plain.bytes);
}

TEST_CASE("HD composer: true-colour pictures are exact in their palette and follow palette effects", "[app][hd]") {
    render::Framebuffer8 fb({16, 8}, 0);
    ui::LayerPlane plane;
    plane.reset(fb.size());
    ui::Canvas canvas(fb);
    canvas.set_layers(&plane);
    const formats::IndexedImage pic{2, 2, {20, 20, 20, 20}};
    canvas.picture(pic, 2, 2);
    FakeArt art;
    const formats::Rgb colour{.r = 10, .g = 200, .b = 77};
    formats::HdImage hd = upscaled(pic, 2);
    hd.colours.assign(hd.indices.size(), formats::pack_true_colour(colour));
    art.pictures[&pic] = hd;

    app::HdComposer composer(&art);
    render::Rgba32Image out;
    const render::Presentation where = at_scale(fb.size(), 2);
    composer.compose(fb, {.plane = &plane, .map = {}, .picture_scale = 2}, {.base = &art.reference}, out);
    auto shown = present(out, composer.layers(where), where);
    CHECK(shown[static_cast<std::size_t>(4 * 32 + 4)] == rgb(colour));

    // Dimmed (the map around the Börse): the detail darkens with its anchor.
    const formats::Palette dim = render::dimmed_palette(art.reference, 50);
    composer.compose(fb, {.plane = &plane, .map = {}, .picture_scale = 2}, {.base = &dim}, out);
    shown = present(out, composer.layers(where), where);
    CHECK(shown[static_cast<std::size_t>(4 * 32 + 4)] ==
          rgb(render::hd_pixel_colour(colour, art.reference.colors[20], dim.colors[20])));

    // Inside a window area the window palette applies.
    const formats::Palette win = test_palette(90);
    const std::vector<render::Rect> areas{{0, 0, 16, 8}};
    composer.compose(fb, {.plane = &plane, .map = {}, .picture_scale = 2},
                     {.base = &dim, .window = &win, .window_areas = areas}, out);
    shown = present(out, composer.layers(where), where);
    CHECK(shown[static_cast<std::size_t>(4 * 32 + 4)] ==
          rgb(render::hd_pixel_colour(colour, art.reference.colors[20], win.colors[20])));
}

TEST_CASE("HD composer: the map layer shows where the canvas still shows the map", "[app][hd]") {
    render::Framebuffer8 fb({40, 30}, 1);
    const render::Rect view{4, 4, 24, 16};
    for (std::int32_t y = view.y; y < view.y + view.h; ++y) {
        for (std::int32_t x = view.x; x < view.x + view.w; ++x) {
            fb.put({x, y}, static_cast<std::uint8_t>(x * 5 + y));
        }
    }
    render::Framebuffer8 snapshot({view.w, view.h});
    for (std::int32_t y = 0; y < view.h; ++y) {
        for (std::int32_t x = 0; x < view.w; ++x) {
            snapshot.put({x, y}, fb.at({x + view.x, y + view.y}));
        }
    }
    render::HdCanvas hd;
    hd.reset(view, 2);
    hd.upscale(fb, view);
    ui::LayerPlane plane;
    plane.reset(fb.size());
    plane.fill(view, ui::kMapTag);
    FakeArt art;
    const formats::Palette pal = art.reference;
    const app::HdFrame frame{.plane = &plane,
                             .map = {.canvas = &hd,
                                     .snapshot = &snapshot,
                                     .magnifier = {view, 1},
                                     .reference = &art.reference,
                                     .version = 1},
                             .picture_scale = 1};
    app::HdComposer composer(&art);
    render::Rgba32Image out;
    render::Rgba32Image plain;
    const render::Presentation where = at_scale(fb.size(), 2);
    composer.compose(fb, frame, {.base = &pal}, out);
    REQUIRE(composer.has_map());
    CHECK(composer.hd_pixels() == static_cast<std::size_t>(view.w * view.h));
    render::to_rgba32(fb, pal, plain);
    CHECK(present(out, composer.layers(where), where) == present(plain, {}, where));

    // HD detail: one HD pixel of logical (10, 10) differs; the window shows it.
    hd.blit(formats::HdImage{.scale = 2, .width = 1, .height = 1, .indices = {99}, .colours = {}}, {10, 10},
            {0, 0, 40, 30}, {.transparent_zero = false});
    app::HdFrame f2 = frame;
    f2.map.version = 2;
    composer.compose(fb, f2, {.base = &pal}, out);
    auto shown = present(out, composer.layers(where), where);
    CHECK(shown[static_cast<std::size_t>(20 * 80 + 20)] == rgb(pal.colors[99]));
    // An overlay pixel there (drawn without a tag, different from the map): the canvas wins for the whole block.
    fb.put({10, 10}, 250);
    composer.compose(fb, f2, {.base = &pal}, out);
    shown = present(out, composer.layers(where), where);
    CHECK(shown[static_cast<std::size_t>(20 * 80 + 20)] == rgb(pal.colors[250]));
    CHECK(shown[static_cast<std::size_t>(21 * 80 + 21)] == rgb(pal.colors[250]));
}

TEST_CASE("HD composer: a magnified map layer covers the view at the window's density", "[app][hd]") {
    FakeArt art;
    app::HdComposer composer(&art);
    render::Framebuffer8 fb({60, 40}, 0);
    const render::Rect view{10, 4, 31, 21};  // odd sizes: the source picture is rounded up
    const render::Magnifier m{view, 2};
    render::Framebuffer8 snapshot(m.source_size());
    render::HdCanvas hd;
    hd.reset(m.source_rect(), 4);  // s = 2, m = 2: density 4
    ui::LayerPlane plane;
    plane.reset(fb.size());
    plane.fill(view, ui::kMapTag);
    render::Rgba32Image out;
    composer.compose(
        fb,
        {.plane = &plane,
         .map = {.canvas = &hd, .snapshot = &snapshot, .magnifier = m, .reference = &art.reference, .version = 1},
         .picture_scale = 1},
        {.base = &art.reference}, out);
    const auto layers = composer.layers(at_scale(fb.size(), 2));
    REQUIRE(layers.size() == 1);
    CHECK(layers[0].dest == render::Rect{20, 8, 16 * 4, 11 * 4});  // source 16 x 11 at 4 window pixels each
    CHECK(layers[0].clip == render::Rect{20, 8, 62, 42});
    CHECK_FALSE(layers[0].blend);
}

namespace {

fs::path write_test_map(const fs::path& root) {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.stammkapital = 4000;
    set.set_av(av, save::AvWriteMode::preserve);
    const fs::path folder = root / "MAP01";
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    return folder;
}

// Draws a pattern into the view; with an HD target the same pixels as 2x blocks (like MapRenderer::set_hd).
class PatternPainter final : public app::MapPainter {
public:
    void draw(render::Framebuffer8& fb, const world::MapData& /*map*/, const render::MapViewport& view) override {
        const render::Rect& r = view.redraw;
        for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                fb.put({x, y}, static_cast<std::uint8_t>(32 + (x + y) % 64));
            }
        }
        if (hd_ != nullptr) {
            hd_->upscale(fb, r);
            ++hd_draws;
        }
    }
    void set_hd(render::HdCanvas* canvas, const render::HdSpriteSet* /*sprites*/) override { hd_ = canvas; }
    int hd_draws = 0;

private:
    render::HdCanvas* hd_ = nullptr;
};

struct AppFixture {
    AppFixture()
        : font(make_font(16, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")),
          f8(make_font(8, "")),
          fmt(make_fmt(100, {})),
          dial(82, std::vector<formats::MessageRecord>(120, {0, 0, "TEXT"})),
          pname(36, std::vector<formats::MessageRecord>(40, {2, 1, "SPRECHER:"})),
          root(oa4::test::unique_root("oa4-hd-art-test")) {
        fs::remove_all(root);
        fs::create_directories(root);
        pics.add("OVER05.256", 640, 480, 20);
        pics.add("MENUSYS2.256", 144, 192, 21);
        pics.add("MENURPT.256", 640, 32, 30);
        map = write_test_map(root);
    }
    app::AppResources resources(app::ArtSource* art, app::MapPainter* painter = nullptr) {
        app::AppResources r;
        r.ui = {.fmt = &fmt, .fonts = {&font, &font, &f8, &f8}, .dial = &dial, .pname = &pname, .pictures = &pics};
        r.cursor = test_cursor();
        r.art = art;
        r.painter = painter;
        return r;
    }
    app::AppConfig config() {
        return {.maps = {{.scenario = 1, .folder = map, .name = "TESTSTADT"}},
                .dirs = app::user_dirs_at(root / "user"),
                .edition_language = app::Language::de,
                .persist_settings = false};
    }
    formats::BitmapFont font;
    formats::BitmapFont f8;
    formats::A4Fmt fmt;
    formats::MessageTable dial;
    formats::MessageTable pname;
    FakePictures pics;
    fs::path root;
    fs::path map;
};

std::vector<std::uint8_t> bytes(const render::Framebuffer8& fb) {
    return {fb.pixels().begin(), fb.pixels().end()};
}

}  // namespace

TEST_CASE("game: HD art leaves the 8-bit canvas as it is and tags the title picture", "[app][hd]") {
    AppFixture fx;
    FakeArt art;
    art.pictures[fx.pics.picture("OVER05.256")] = upscaled(*fx.pics.picture("OVER05.256"), 2);
    app::GameApp vanilla(fx.resources(nullptr), fx.config(), app::Settings{});
    app::GameApp hd(fx.resources(&art), fx.config(), app::Settings{});
    vanilla.set_presentation_scale(2);
    hd.set_presentation_scale(2);
    vanilla.set_canvas({640, 480});
    hd.set_canvas({640, 480});
    vanilla.frame(0);
    hd.frame(0);
    CHECK(bytes(vanilla.framebuffer()) == bytes(hd.framebuffer()));
    CHECK(vanilla.hd_frame().plane == nullptr);
    const app::HdFrame frame = hd.hd_frame();
    REQUIRE(frame.plane != nullptr);
    CHECK(frame.picture_scale == 2);
    CHECK(frame.plane->tag_at({600, 400}) >= 2);  // OVER05, outside the System menu

    app::HdComposer composer(&art);
    render::Rgba32Image out;
    composer.compose(hd.framebuffer(), frame, {.base = &art.reference}, out);
    CHECK(composer.has_pictures());
    CHECK(composer.hd_pixels() > 200'000);  // most of the 640 x 480 picture (menu and cursor are canvas)

    // At 1x, or with the Classic canvas extra, there are no layers.
    hd.set_presentation_scale(1);
    CHECK(hd.hd_frame().plane == nullptr);
    app::Settings classic;
    classic.extras.classic_canvas = true;
    app::GameApp c(fx.resources(&art), fx.config(), classic);
    c.set_presentation_scale(2);
    c.set_canvas({640, 480});
    CHECK(c.hd_frame().plane == nullptr);
}

TEST_CASE("game: the map view gets an HD picture at full size and none at half size", "[app][hd]") {
    AppFixture fx;
    FakeArt art;
    art.sprite_k = {2};
    PatternPainter painter;
    PatternPainter vanilla_painter;
    app::GameApp vanilla(fx.resources(nullptr, &vanilla_painter), fx.config(), app::Settings{});
    app::GameApp a(fx.resources(&art, &painter), fx.config(), app::Settings{});
    for (app::GameApp* g : {&vanilla, &a}) {
        g->set_presentation_scale(2);
        g->set_canvas({800, 600});
        REQUIRE(g->new_game(0));
        g->set_presentation_scale(2);
        g->set_canvas({800, 600});
        g->frame(0);
    }
    CHECK(bytes(vanilla.framebuffer()) == bytes(a.framebuffer()));
    app::HdFrame f = a.hd_frame();
    REQUIRE(f.map.canvas != nullptr);
    CHECK(f.map.canvas->scale() == 2);
    CHECK(painter.hd_draws > 0);
    const render::Rect view = f.map.magnifier.view;
    CHECK(f.map.snapshot->size() == render::Size{view.w, view.h});
    CHECK(f.map.snapshot->at({5, 5}) == a.framebuffer().at({view.x + 5, view.y + 5}));
    CHECK(f.plane->tag_at({view.x + 5, view.y + 5}) == ui::kMapTag);

    app::HdComposer composer(&art);
    render::Rgba32Image out;
    composer.compose(a.framebuffer(), f, {.base = &art.reference}, out);
    CHECK(composer.has_map());
    CHECK(composer.hd_pixels() > 0);

    // Half size (wheel down over the map): the original sprites, no HD map.
    a.wheel(0, -1, false, {view.x + 100, view.y + 100});
    a.frame(0);
    REQUIRE(a.map_zoom() == ui::kMapZoomHalf);
    CHECK(a.hd_frame().map.canvas == nullptr);

    // Magnified 2x at presentation scale 2: density 4, the 2x art; the HD picture covers the source picture.
    a.wheel(0, 1, false, {view.x + 100, view.y + 100});
    a.frame(0);
    a.wheel(0, 1, false, {view.x + 100, view.y + 100});
    a.frame(0);
    REQUIRE(a.map_magnify() == 2);
    f = a.hd_frame();
    REQUIRE(f.map.canvas != nullptr);
    CHECK(f.map.canvas->area() == a.magnifier().source_rect());
    CHECK(f.map.magnifier.scale() == 2);
}

TEST_CASE("game: the intro picture on a widescreen canvas hides the HD map and panels around it (#48)", "[app][hd]") {
    // The canvas outside the centred 640 x 480 picture is filled (title edge fill or black) without the canvas
    // primitives; the HD layers must not show through where a fill pixel equals what the map or a panel drew there.
    AppFixture fx;
    FakeArt art;
    art.sprite_k = {2};
    PatternPainter painter;
    app::Settings settings;
    settings.messages = true;  // the first new game shows the intro picture OVER05 with its greeting
    // Zero-filled DGROUP windows (a new game needs them once tables are given) plus the greeting text.
    world::GameTables tables;
    for (const auto& r : sim::transport::kDsRanges) {
        tables.transport.windows.push_back({r.begin, std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    for (const auto& r : sim::city::kCityDsRanges) {
        tables.city_windows.push_back({r.begin, std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    const std::string greeting = "WILLKOMMEN";
    std::vector<std::uint8_t> text(greeting.begin(), greeting.end());
    text.push_back(0);
    tables.text_windows.push_back({static_cast<std::uint16_t>(app::kIntroText), std::move(text)});
    app::AppResources res = fx.resources(&art, &painter);
    res.tables = &tables;
    app::GameApp a(res, fx.config(), settings);
    a.set_presentation_scale(2);
    a.set_canvas({960, 540});
    REQUIRE(a.new_game(0));
    a.frame(0);
    REQUIRE(a.picture_open());
    const app::HdFrame f = a.hd_frame();
    REQUIRE(f.plane != nullptr);
    for (const render::Point p : {render::Point{10, 300}, {950, 300}, {480, 5}, {480, 535}, {0, 0}, {959, 539}}) {
        CAPTURE(p.x, p.y);
        CHECK(a.framebuffer().at(p) == 20);  // the edge fill of the one-colour picture
        CHECK(f.plane->tag_at(p) == ui::kNoTag);
    }
    app::HdComposer composer(&art);
    render::Rgba32Image out;
    composer.compose(a.framebuffer(), f, {.base = &art.reference}, out);
    const auto alpha = [&out](render::Point p) {
        return out.bytes[(static_cast<std::size_t>(p.y) * static_cast<std::size_t>(out.size.w) +
                          static_cast<std::size_t>(p.x)) *
                             4 +
                         3];
    };
    CHECK(alpha({10, 300}) == 0xFF);
    CHECK(alpha({950, 300}) == 0xFF);
}
