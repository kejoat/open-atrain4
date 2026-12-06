// The HD window picture (HdComposer::flatten, D6 (b)): after random sequences of map redraws, pictures, UI drawing,
// pixels drawn without tags (cursor), palette and window-palette changes it must equal the CPU model of the layers
// under the canvas (the same model as hd_art_test.cpp), and a texture kept up to date with the `changed`
// rectangles only must equal it too. Synthetic pictures and palettes only.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <map>
#include <random>
#include <vector>

#include "oa4/app/hd_layers.hpp"
#include "oa4/formats/hd_image.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/hd_canvas.hpp"
#include "oa4/render/hd_map.hpp"
#include "oa4/render/magnify.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/layer_plane.hpp"

namespace {

using namespace oa4;
using Rng = std::mt19937;

int pick(Rng& rng, int lo, int hi) {
    return std::uniform_int_distribution<int>(lo, hi)(rng);
}

formats::Palette random_palette(Rng& rng) {
    formats::Palette p;
    for (formats::Rgb& c : p.colors) {
        c = {.r = static_cast<std::uint8_t>(pick(rng, 0, 255)),
             .g = static_cast<std::uint8_t>(pick(rng, 0, 255)),
             .b = static_cast<std::uint8_t>(pick(rng, 0, 255))};
    }
    return p;
}

class FakeArt final : public app::ArtSource {
public:
    std::map<const formats::IndexedImage*, formats::HdImage> pictures;
    formats::Palette reference;
    void apply_mods(const app::GameMods* /*mods*/) override {}
    [[nodiscard]] std::uint64_t generation() const noexcept override { return 1; }
    [[nodiscard]] std::vector<std::int32_t> sprite_scales() const override { return {2}; }
    [[nodiscard]] std::vector<std::int32_t> picture_scales() const override { return {2}; }
    [[nodiscard]] const render::HdSpriteSet* hd_sprites(std::int32_t /*scale*/) override { return nullptr; }
    [[nodiscard]] HdPicture hd_picture(const formats::IndexedImage& p, std::int32_t scale) override {
        const auto it = pictures.find(&p);
        if (it == pictures.end() || it->second.scale != scale) {
            return {};
        }
        return {.image = &it->second, .reference = &reference};
    }
};

// HD art of a picture at scale k: random indices, some pixels true colour.
formats::HdImage random_hd_picture(Rng& rng, const formats::IndexedImage& pic, std::int32_t k) {
    formats::HdImage img{.scale = k,
                         .width = pic.width * static_cast<std::uint32_t>(k),
                         .height = pic.height * static_cast<std::uint32_t>(k),
                         .indices = {},
                         .colours = {}};
    img.indices.resize(static_cast<std::size_t>(img.width) * img.height);
    img.colours.resize(img.indices.size());
    for (std::size_t i = 0; i < img.indices.size(); ++i) {
        img.indices[i] = static_cast<std::uint8_t>(pick(rng, 1, 255));
        if (pick(rng, 0, 2) == 0) {
            img.colours[i] = formats::pack_true_colour({.r = static_cast<std::uint8_t>(pick(rng, 0, 255)),
                                                        .g = static_cast<std::uint8_t>(pick(rng, 0, 255)),
                                                        .b = static_cast<std::uint8_t>(pick(rng, 0, 255))});
        }
    }
    return img;
}

// What platform::Window would show for the layers and the canvas over them (as hd_art_test.cpp's model): RGB per
// window pixel.
std::vector<std::uint32_t> model(const render::Rgba32Image& canvas, const std::vector<app::PresentedLayer>& layers,
                                 const render::Presentation& where) {
    const render::Size out{where.dest.w, where.dest.h};
    std::vector<std::uint32_t> px(static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h), 0);
    const auto pixel = [](const render::Rgba32Image& img, std::int32_t x, std::int32_t y) {
        const std::uint8_t* p =
            img.bytes.data() +
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(img.size.w) + static_cast<std::size_t>(x)) * 4;
        return std::array<std::uint8_t, 4>{p[0], p[1], p[2], p[3]};
    };
    const auto pack = [](const std::array<std::uint8_t, 4>& c) {
        return (std::uint32_t{c[0]} << 16U) | (std::uint32_t{c[1]} << 8U) | c[2];
    };
    for (const app::PresentedLayer& l : layers) {
        for (std::int32_t y = l.clip.y; y < l.clip.y + l.clip.h && y < out.h; ++y) {
            for (std::int32_t x = l.clip.x; x < l.clip.x + l.clip.w && x < out.w; ++x) {
                const auto c = pixel(*l.image, (x - l.dest.x) * l.image->size.w / l.dest.w,
                                     (y - l.dest.y) * l.image->size.h / l.dest.h);
                if (!l.blend || c[3] != 0) {
                    px[static_cast<std::size_t>(y) * static_cast<std::size_t>(out.w) + static_cast<std::size_t>(x)] =
                        pack(c);
                }
            }
        }
    }
    for (std::int32_t y = 0; y < out.h; ++y) {
        for (std::int32_t x = 0; x < out.w; ++x) {
            const auto c = pixel(canvas, x / where.scale, y / where.scale);
            if (c[3] != 0) {
                px[static_cast<std::size_t>(y) * static_cast<std::size_t>(out.w) + static_cast<std::size_t>(x)] =
                    pack(c);
            }
        }
    }
    return px;
}

std::vector<std::uint32_t> rgb_of(const render::Rgba32Image& img) {
    std::vector<std::uint32_t> px(img.bytes.size() / 4);
    for (std::size_t i = 0; i < px.size(); ++i) {
        px[i] = (std::uint32_t{img.bytes[i * 4]} << 16U) | (std::uint32_t{img.bytes[i * 4 + 1]} << 8U) |
                img.bytes[i * 4 + 2];
    }
    return px;
}

struct Config {
    std::int32_t scale = 2;    // presentation scale s
    std::int32_t magnify = 1;  // map magnifier m
    std::int32_t map_k = 2;    // map art scale (divides s * m)
};

void run(std::uint32_t seed, const Config& cfg) {
    INFO("seed " << seed << ", s " << cfg.scale << ", m " << cfg.magnify << ", k " << cfg.map_k);
    Rng rng(seed);
    render::Framebuffer8 fb({48, 36}, 5);
    ui::LayerPlane plane;
    plane.reset(fb.size());
    ui::Canvas canvas(fb);
    canvas.set_layers(&plane);
    FakeArt art;
    art.reference = random_palette(rng);
    std::vector<formats::IndexedImage> pics;
    pics.reserve(2);
    for (const auto& [w, h] : {std::pair{8U, 6U}, std::pair{5U, 4U}}) {
        formats::IndexedImage p{w, h, std::vector<std::uint8_t>(static_cast<std::size_t>(w) * h)};
        for (std::uint8_t& v : p.pixels) {
            v = static_cast<std::uint8_t>(pick(rng, 0, 255));
        }
        pics.push_back(std::move(p));
    }
    art.pictures[&pics[0]] = random_hd_picture(rng, pics[0], 2);  // pics[1] has no HD art

    const render::Magnifier mag{{6, 4, 31, 23}, cfg.magnify};
    const render::Rect area = cfg.magnify > 1 ? mag.source_rect() : mag.view;
    render::Framebuffer8 source(mag.source_size());  // the 8-bit map picture (snapshot)
    render::HdMap hd;
    hd.reset({.area = area, .scale = cfg.map_k, .sprites = nullptr, .generation = 1});
    const auto draw_map = [&](render::Rect part) {  // part in source pixels
        part = render::intersect(part, mag.source_rect());
        for (std::int32_t y = part.y; y < part.y + part.h; ++y) {
            for (std::int32_t x = part.x; x < part.x + part.w; ++x) {
                const auto v = static_cast<std::uint8_t>(pick(rng, 0, 255));
                source.put({x, y}, v);
                const render::Point at{area.x + x, area.y + y};
                hd.canvas().put(at, v);
                if (pick(rng, 0, 3) == 0) {  // an HD detail inside the block
                    hd.canvas().blit(
                        formats::HdImage{
                            .scale = cfg.map_k,
                            .width = 1,
                            .height = 1,
                            .indices = {static_cast<std::uint8_t>(pick(rng, 1, 255))},
                            .colours = {pick(rng, 0, 1) == 0 ? 0U
                                                             : formats::pack_true_colour({.r = 9, .g = 99, .b = 199})}},
                        at, {at.x, at.y, 1, 1}, {.transparent_zero = false});
                }
            }
        }
        hd.drawn_directly({area.x + part.x, area.y + part.y, part.w, part.h});
        render::blit_magnified(source, fb, mag);
        plane.fill(mag.view, ui::kMapTag);
    };
    draw_map(mag.source_rect());

    formats::Palette base = art.reference;
    const formats::Palette window = random_palette(rng);
    std::vector<render::Rect> areas;
    app::HdComposer composer(&art);
    render::Rgba32Image out;
    std::vector<render::Rect> changed;
    const render::Presentation where{.logical = fb.size(),
                                     .dest = {0, 0, fb.width() * cfg.scale, fb.height() * cfg.scale},
                                     .scale = cfg.scale,
                                     .smooth = false};
    std::vector<std::uint32_t> texture(static_cast<std::size_t>(where.dest.w) * static_cast<std::size_t>(where.dest.h),
                                       0);

    for (int frame = 0; frame < 60; ++frame) {
        INFO("frame " << frame);
        switch (pick(rng, 0, 7)) {
            case 0:
                draw_map({pick(rng, 0, 20), pick(rng, 0, 15), pick(rng, 1, 12), pick(rng, 1, 10)});
                break;
            case 1:
                canvas.picture(pics[static_cast<std::size_t>(pick(rng, 0, 1))], pick(rng, -4, 44), pick(rng, -3, 33));
                break;
            case 2:  // drawn without tags (the cursor, a hover inversion)
                for (int i = 0; i < 6; ++i) {
                    fb.put({pick(rng, 0, 47), pick(rng, 0, 35)}, static_cast<std::uint8_t>(pick(rng, 0, 255)));
                }
                break;
            case 3:
                canvas.box(pick(rng, 0, 40), pick(rng, 0, 30), pick(rng, 0, 47), pick(rng, 0, 35),
                           static_cast<std::uint8_t>(pick(rng, 0, 255)));
                break;
            case 4:
                base = pick(rng, 0, 1) == 0 ? art.reference : render::dimmed_palette(art.reference, pick(rng, 10, 90));
                break;
            case 5:
                areas.clear();
                if (pick(rng, 0, 1) == 0) {
                    areas.push_back({pick(rng, 0, 20), pick(rng, 0, 15), pick(rng, 5, 25), pick(rng, 5, 20)});
                }
                break;
            default:
                break;  // nothing changed
        }
        const app::HdFrame f{.plane = &plane,
                             .map = {.canvas = &hd.canvas(),
                                     .snapshot = &source,
                                     .magnifier = mag,
                                     .reference = &art.reference,
                                     .version = hd.version(),
                                     .history = &hd},
                             .picture_scale = 2};
        composer.compose(fb, f, {.base = &base, .window = areas.empty() ? nullptr : &window, .window_areas = areas},
                         out);
        const render::Rgba32Image& flat = composer.flatten(out, cfg.scale, changed);
        const std::vector<std::uint32_t> expected = model(out, composer.layers(where), where);
        REQUIRE(flat.size == render::Size{where.dest.w, where.dest.h});
        REQUIRE(rgb_of(flat) == expected);
        // A texture that only gets the changed rectangles.
        const std::vector<std::uint32_t> now = rgb_of(flat);
        for (const render::Rect& r : changed) {
            for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
                for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                    const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(where.dest.w) +
                                          static_cast<std::size_t>(x);
                    texture[i] = now[i];
                }
            }
        }
        REQUIRE(texture == expected);
    }
}

}  // namespace

TEST_CASE("HD composer: the flattened window picture is the layers under the canvas, also when only parts change",
          "[app][hd]") {
    for (std::uint32_t seed = 1; seed <= 3; ++seed) {
        run(seed, {});
    }
    run(4, {.scale = 4, .magnify = 1, .map_k = 2});  // HD map pixels of 2 x 2 window pixels
    run(5, {.scale = 2, .magnify = 2, .map_k = 2});  // magnified view
    run(6, {.scale = 2, .magnify = 3, .map_k = 3});
}

TEST_CASE("HD composer: a frame that is not flattened makes the next flatten draw everything", "[app][hd]") {
    Rng rng(9);
    render::Framebuffer8 fb({16, 8}, 3);
    ui::LayerPlane plane;
    plane.reset(fb.size());
    ui::Canvas canvas(fb);
    canvas.set_layers(&plane);
    FakeArt art;
    art.reference = random_palette(rng);
    const formats::IndexedImage pic{4, 4, std::vector<std::uint8_t>(16, 40)};
    art.pictures[&pic] = random_hd_picture(rng, pic, 2);
    canvas.picture(pic, 2, 2);
    app::HdComposer composer(&art);
    render::Rgba32Image out;
    std::vector<render::Rect> changed;
    const app::HdFrame f{.plane = &plane, .map = {}, .picture_scale = 2};
    composer.compose(fb, f, {.base = &art.reference}, out);
    static_cast<void>(composer.flatten(out, 2, changed));
    CHECK(changed == std::vector<render::Rect>{{0, 0, 32, 16}});
    composer.compose(fb, f, {.base = &art.reference}, out);
    static_cast<void>(composer.flatten(out, 2, changed));
    CHECK(changed.empty());  // nothing changed
    fb.put({0, 0}, 9);
    composer.compose(fb, f, {.base = &art.reference}, out);
    composer.compose(fb, f, {.base = &art.reference}, out);  // the first one was not flattened
    static_cast<void>(composer.flatten(out, 2, changed));
    CHECK(changed == std::vector<render::Rect>{{0, 0, 32, 16}});
}
