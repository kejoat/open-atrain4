// The HD map kept between frames (render/hd_map.hpp): after random sequences of map changes, moving vehicles,
// scrolling, cut levels and partial repaints, the recorded and partly redrawn HD picture must equal a full draw with
// MapRenderer::set_hd, and a converted copy kept up to date from changes_since() must equal a full conversion.
// Synthetic graphics, tables and maps only.
#include "oa4/render/hd_map.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <random>
#include <tuple>
#include <vector>

#include "oa4/formats/hd_image.hpp"
#include "oa4/render/hd_canvas.hpp"
#include "oa4/render/map_view.hpp"

using namespace oa4;

namespace {

using Rng = std::mt19937;

int pick(Rng& rng, int lo, int hi) {
    return std::uniform_int_distribution<int>(lo, hi)(rng);
}

// Sprites of random height with transparent pixels and livery colours (0x10-0x13, 0xEC-0xEF); masks 0..3 with
// values 0, 1 and 2.
render::MapGraphics random_graphics(Rng& rng) {
    render::MapGraphics g;
    g.sprites.resize(formats::kSpriteCount);
    for (formats::Sprite& s : g.sprites) {
        s.y_offset = static_cast<std::uint16_t>(pick(rng, 0, 6));
        s.image.width = 32;
        s.image.height = static_cast<std::uint32_t>(pick(rng, 0, 4) == 0 ? 0 : pick(rng, 1, 40));
        s.image.pixels.resize(static_cast<std::size_t>(32) * s.image.height);
        for (std::uint8_t& p : s.image.pixels) {
            const int r = pick(rng, 0, 9);
            p = r < 3 ? std::uint8_t{0}
                      : static_cast<std::uint8_t>(r == 3 ? 0x10 + pick(rng, 0, 3) : pick(rng, 1, 255));
        }
    }
    g.masks.assign(render::kSlopeMaskCount * render::kSlopeMaskBytes, 0);
    for (std::size_t m = 0; m < 4; ++m) {
        for (std::size_t i = 0; i < render::kSlopeMaskBytes; ++i) {
            g.masks[m * render::kSlopeMaskBytes + i] = static_cast<std::uint8_t>(pick(rng, 0, 2));
        }
    }
    g.tv.assign(world::kTotalSpriteIds, world::kNoMirror);
    for (std::size_t id = 0x20; id < 0x40; id += 3) {
        g.tv[id] = static_cast<std::uint8_t>(id - 1);  // a few mirrored sprites
    }
    return g;
}

world::GameTables random_tables(Rng& rng) {
    world::GameTables t;
    world::ViewTables& v = t.view;
    for (auto& s : v.slope_shape) {
        s = static_cast<std::uint16_t>(pick(rng, 0, 3));
    }
    for (auto& y : v.shape_y) {
        y = static_cast<std::int16_t>(pick(rng, 0, 6));
    }
    for (auto& h : v.shape_height) {
        h = static_cast<std::int16_t>(pick(rng, 2, 16));
    }
    v.wall_left = {24, 20, 16, 12, 8};
    v.wall_right = {24, 20, 16, 12, 8};
    v.wall_bottom = {32, 28, 24, 20, 16};
    for (std::size_t i = 0; i < v.slope_colours.size(); ++i) {
        v.slope_colours[i] = static_cast<std::uint16_t>(0x80 + i);
    }
    for (std::size_t i = 0; i < v.slope_colour_index.size(); ++i) {
        v.slope_colour_index[i] = static_cast<std::int16_t>(i % 17);
    }
    v.terrain_ids = {0x0D, 0x0E, 0x2E, 0x2F, 0x10, 0x11, 0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0x34, 0x35};
    for (std::size_t i = 0; i < v.water_rows.size(); ++i) {
        v.water_rows[i] = static_cast<std::uint16_t>(i % 4);
    }
    v.track_kind[0x60] = 1;
    v.track_kind[0x62] = 5;
    v.season_shift = 4;
    for (std::size_t i = 0; i < v.rotate_remap.size(); ++i) {
        v.rotate_remap[i] = static_cast<std::uint8_t>(i);
    }
    // Liveries: model 1 and 2 recolour 0x10-0x13.
    v.car_colour[1] = 0xDB;
    v.car_colour[2] = 0xCE;
    for (std::size_t i = 0; i < v.recolour_low.size(); ++i) {
        v.recolour_low[i] = static_cast<std::uint8_t>(0x40 + i);
        v.recolour_high[i] = static_cast<std::uint8_t>(0x70 + i);
    }
    return t;
}

// HD art at scale k for about half the sprites: random silhouettes (not the 8-bit one), some true colour.
render::HdSpriteSet random_hd(Rng& rng, const render::MapGraphics& g, std::int32_t k, const formats::Palette* ref) {
    render::HdSpriteSet set{.scale = k, .sprites = std::vector<formats::HdImage>(g.sprites.size()), .reference = ref};
    for (std::size_t id = 0; id < g.sprites.size(); ++id) {
        const formats::Sprite& s = g.sprites[id];
        if (s.image.height == 0 || pick(rng, 0, 1) == 0) {
            continue;
        }
        formats::HdImage img{.scale = k,
                             .width = s.image.width * static_cast<std::uint32_t>(k),
                             .height = s.image.height * static_cast<std::uint32_t>(k),
                             .indices = {},
                             .colours = {}};
        img.indices.resize(static_cast<std::size_t>(img.width) * img.height);
        const bool tc = pick(rng, 0, 2) == 0;
        if (tc) {
            img.colours.resize(img.indices.size());
        }
        for (std::size_t i = 0; i < img.indices.size(); ++i) {
            const bool hole = pick(rng, 0, 4) == 0;
            img.indices[i] =
                hole ? 0 : static_cast<std::uint8_t>(pick(rng, 0, 3) == 0 ? 0x10 + pick(rng, 0, 3) : pick(rng, 1, 255));
            if (tc && !hole && pick(rng, 0, 1) == 0) {
                img.colours[i] = formats::pack_true_colour({.r = static_cast<std::uint8_t>(pick(rng, 0, 255)),
                                                            .g = static_cast<std::uint8_t>(pick(rng, 0, 255)),
                                                            .b = static_cast<std::uint8_t>(pick(rng, 0, 255))});
            }
        }
        set.sprites[id] = std::move(img);
    }
    return set;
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

// A map with random cell types, heights, tracks and vehicles around the cells the views below show.
struct World {
    world::MapFiles f;

    explicit World(Rng& rng) {
        f.mb.assign(world::kMapCells, 1);
        f.mr.assign(world::kMapCells * 2, 0);
        f.mh.assign(world::kMapCells, 12);
        f.ma.assign(world::kMapCells, 0);
        f.db.assign(512 * 16, 0xFF);
        f.dr.assign(1024 * 12, 0xFF);
        f.dc.assign(3072, 0);
        f.av.assign(7168, 0);
        f.at.assign(world::kVehicleSlots * world::kVehicleRecordSize, 0);
        for (std::size_t type = 1; type < 24; ++type) {
            for (std::size_t level = 0; level < 16; ++level) {
                f.db[type * 16 + level] = pick(rng, 0, 2) == 0 ? static_cast<std::uint8_t>(pick(rng, 0, 0x6F)) : 0xFF;
            }
        }
        for (std::size_t entry = 1; entry < 4; ++entry) {
            f.dr[entry * 12 + 3] = entry == 3 ? 0x62 : 0x60;  // a track at the ground level: vehicles are drawn
        }
        for (int i = 0; i < 400; ++i) {
            change_cell(rng);
        }
        for (std::size_t slot = 0; slot < 8; ++slot) {
            std::uint8_t* r = f.at.data() + slot * world::kVehicleRecordSize;
            r[0] = 1;
            r[1] = static_cast<std::uint8_t>(pick(rng, 0, 3));
            r[0x17] = 2;
        }
        move_vehicles(rng);
    }

    void change_cell(Rng& rng) {
        const auto i = static_cast<std::size_t>(pick(rng, 0, 40) * 128 + pick(rng, 4, 36));
        f.mb[i] = static_cast<std::uint8_t>(pick(rng, 1, 23));
        f.mh[i] = static_cast<std::uint8_t>(pick(rng, 10, 16) | (pick(rng, 0, 3) << 6));
        const std::uint16_t entry = pick(rng, 0, 2) == 0 ? static_cast<std::uint16_t>(pick(rng, 1, 3)) : 0;
        f.mr[2 * i] = static_cast<std::uint8_t>(entry & 0xFF);
        f.mr[2 * i + 1] = static_cast<std::uint8_t>(entry >> 8);
    }

    // Every car to a random cell, mostly one with a track (only those draw vehicles).
    void move_vehicles(Rng& rng) {
        std::vector<int> tracks;
        for (int y = 0; y <= 40; ++y) {
            for (int x = 4; x <= 36; ++x) {
                if (f.mr[2 * static_cast<std::size_t>(y * 128 + x)] != 0) {
                    tracks.push_back(y * 128 + x);
                }
            }
        }
        for (std::size_t slot = 0; slot < 8; ++slot) {
            std::uint8_t* r = f.at.data() + slot * world::kVehicleRecordSize;
            for (std::size_t j = 0; j < 2; ++j) {
                const int cell =
                    !tracks.empty() && pick(rng, 0, 3) != 0
                        ? tracks[static_cast<std::size_t>(pick(rng, 0, static_cast<int>(tracks.size()) - 1))]
                        : pick(rng, 0, 40) * 128 + pick(rng, 4, 36);
                r[2 + 3 * j] = static_cast<std::uint8_t>(cell % 128);
                r[3 + 3 * j] = static_cast<std::uint8_t>(cell / 128);
                r[4 + 3 * j] = 3;
                r[0x27 + j] = static_cast<std::uint8_t>(pick(rng, 0, 0x5F));
            }
        }
    }
};

std::vector<std::uint32_t> colours_of(const render::HdCanvas& c) {
    std::vector<std::uint32_t> out(c.indices().size(), 0);
    std::ranges::copy(c.colours(), out.begin());
    return out;
}

struct Setup {
    std::int32_t scale = 2;
    render::Rect area{32, 16, 448, 432};  // the classic main view
};

void run_sequence(std::uint32_t seed, const Setup& setup) {
    INFO("seed " << seed << ", scale " << setup.scale << ", area x " << setup.area.x);
    Rng rng(seed);
    const render::MapGraphics graphics = random_graphics(rng);
    const world::GameTables tables = random_tables(rng);
    const formats::Palette reference = random_palette(rng);
    const formats::Palette palette = random_palette(rng);
    const render::HdSpriteSet sprites = random_hd(rng, graphics, setup.scale, &reference);
    World w(rng);

    render::MapRenderer full_renderer(graphics, tables);
    render::MapRenderer rec_renderer(graphics, tables);
    render::Framebuffer8 fb_full({640, 480});
    render::Framebuffer8 fb_rec({640, 480});
    render::HdCanvas expected;
    render::HdMap hd;
    const render::HdMapKey key{.area = setup.area, .scale = setup.scale, .sprites = &sprites, .generation = 1};
    render::Rgba32Image kept;  // converted from hd.canvas() with changes_since() only
    std::uint64_t kept_version = 0;
    render::MapViewport view{.cell_x = 8, .cell_y = 2, .origin = {setup.area.x, setup.area.y}, .redraw = setup.area};
    render::MapViewState state{};
    std::size_t redrawn = 0;
    std::size_t tiles = 0;
    std::size_t cars = 0;  // what the sequence drew: vehicles, terrain, sprites with HD art
    std::size_t terrain = 0;
    std::size_t hd_art = 0;

    for (int frame = 0; frame < 30; ++frame) {
        INFO("frame " << frame);
        // What changes this frame.
        const int what = pick(rng, 0, 9);
        if (what <= 2) {
            w.move_vehicles(rng);
        } else if (what <= 4) {
            for (int i = pick(rng, 1, 6); i > 0; --i) {
                w.change_cell(rng);
            }
        } else if (what <= 6) {
            // Scroll: whole cells and the remake's pixel scroll.
            view.cell_x = std::clamp(view.cell_x + pick(rng, -1, 1), 0, 20);
            view.cell_y = std::clamp(view.cell_y + pick(rng, -2, 2), 0, 20);
            view.scroll = {pick(rng, 0, 1) == 0 ? 0 : pick(rng, 0, 31), pick(rng, 0, 7)};
        } else if (what == 7) {
            view.deepest_level = pick(rng, 0, 3) == 0 ? pick(rng, 2, 14) : 15;
        } else if (what == 8) {
            state.mesh = state.mesh == 4 ? 0 : 4;
        }
        const world::MapData map = world::MapData::from_files(w.f, "synthetic");

        // The full draw.
        fb_full.fill(0);
        expected.reset(setup.area, setup.scale);
        full_renderer.set_hd(&expected, &sprites);
        full_renderer.draw(fb_full, map, view, state);
        full_renderer.set_hd(nullptr);

        // The recorded draw.
        fb_rec.fill(0);
        render::HdMapRecording& rec = hd.begin(key, view);
        rec_renderer.record_hd(&rec);
        rec_renderer.draw(fb_rec, map, view, state);
        rec_renderer.record_hd(nullptr);
        for (const render::HdMapOp& op : rec.ops) {
            cars += op.car ? 1U : 0U;
            terrain += op.kind == render::HdMapOp::Kind::terrain ? 1U : 0U;
            hd_art += op.kind == render::HdMapOp::Kind::sprite && sprites.find(op.id) != nullptr ? 1U : 0U;
        }
        hd.finish(rec_renderer);
        redrawn += hd.tiles_drawn();
        tiles += hd.tile_count();

        // Now and then a part repainted with its own clip (a window closed over the map), drawn into both.
        if (pick(rng, 0, 5) == 0) {
            const render::Rect part{setup.area.x + pick(rng, 0, 200), setup.area.y + pick(rng, 0, 200),
                                    pick(rng, 8, 200), pick(rng, 8, 200)};
            render::MapViewport pv = view;
            pv.redraw = part;
            for (auto [fb, canvas, r] :
                 {std::tuple{&fb_full, &expected, &full_renderer}, std::tuple{&fb_rec, &hd.canvas(), &rec_renderer}}) {
                fb->fill_rect(part, 0);
                canvas->fill(part, 0);
                r->set_hd(canvas, &sprites);
                r->draw(*fb, map, pv, state);
                r->set_hd(nullptr);
            }
            // Terrain clips in 8-pixel columns: it may reach up to 7 pixels left of the part.
            hd.drawn_directly({part.x - 7, part.y, part.w + 7, part.h});
        }

        REQUIRE(std::ranges::equal(fb_rec.pixels(), fb_full.pixels()));  // the 8-bit picture is untouched
        REQUIRE(std::ranges::equal(hd.canvas().indices(), expected.indices()));
        REQUIRE(colours_of(hd.canvas()) == colours_of(expected));

        // A converted copy kept with the changes only.
        const render::HdMapChanges ch = hd.changes_since(kept_version);
        if (ch.all || kept.size != hd.canvas().size()) {
            render::to_rgba32(hd.canvas(), palette, reference, {}, kept);
        } else {
            render::Rgba32Image moved = kept;
            for (std::int32_t y = 0; y < kept.size.h; ++y) {
                for (std::int32_t x = 0; x < kept.size.w; ++x) {
                    const std::int32_t sx = x - ch.shift.x;
                    const std::int32_t sy = y - ch.shift.y;
                    if (sx >= 0 && sy >= 0 && sx < kept.size.w && sy < kept.size.h) {
                        std::copy_n(kept.bytes.begin() + (static_cast<std::ptrdiff_t>(sy) * kept.size.w + sx) * 4, 4,
                                    moved.bytes.begin() + (static_cast<std::ptrdiff_t>(y) * kept.size.w + x) * 4);
                    }
                }
            }
            kept = std::move(moved);
            render::to_rgba32_part(hd.canvas(), palette, reference, ch.rects, kept);
        }
        kept_version = hd.version();
        render::Rgba32Image all;
        render::to_rgba32(hd.canvas(), palette, reference, {}, all);
        REQUIRE(kept.bytes == all.bytes);
    }
    // Most frames redraw only a part (the point of it all), and the sequence drew every kind of operation.
    CHECK(redrawn < tiles);
    CHECK(cars > 0);
    CHECK(terrain > 0);
    CHECK(hd_art > 0);
}

}  // namespace

TEST_CASE("HD map: recorded drawing equals a full draw through changes, vehicles and scrolling",
          "[render][hd][hdmap]") {
    // Small views keep the sanitizer run short; one full main view.
    run_sequence(1, {});
    run_sequence(2, {.scale = 2, .area = {32, 16, 256, 200}});
    run_sequence(3, {.scale = 2, .area = {32, 16, 256, 200}});
    // 3x art, and views whose edges are not on the 8-pixel terrain columns.
    run_sequence(11, {.scale = 3, .area = {37, 21, 230, 170}});
    run_sequence(12, {.scale = 2, .area = {5, 3, 300, 220}});
}

TEST_CASE("map view (#185): pixel_clip keeps terrain inside a clip off the 8-pixel grid and fills it to its edges",
          "[render][mapview][clip]") {
    Rng rng(185);
    render::MapGraphics graphics = random_graphics(rng);
    graphics.wide.assign(world::kTotalSpriteIds, 0);  // the half-size view's tables
    graphics.masks16.assign(render::kSlopeMaskCount * render::kHalfMaskBytes, 0);
    for (std::uint8_t& m : graphics.masks16) {
        m = static_cast<std::uint8_t>(pick(rng, 0, 2));
    }
    const world::GameTables tables = random_tables(rng);
    World w(rng);
    const world::MapData map = world::MapData::from_files(w.f, "synthetic");
    render::MapRenderer renderer(graphics, tables);
    constexpr std::uint8_t kUntouched = 0xFE;
    const render::Rect clip{37, 21, 229, 170};  // both x edges off the grid (37, 266)
    const render::Rect whole{0, 0, 400, 300};
    std::size_t outside_without = 0;  // the original's columns reach past the clip
    for (const int zoom : {1, 2}) {
        for (int sx = 0; sx < 32; sx += 3) {  // small pixel-scroll steps, 0 included
            INFO("zoom " << zoom << ", scroll " << sx);
            render::MapViewport view{.cell_x = 8, .cell_y = 2, .origin = {32, 16}, .redraw = clip};
            view.zoom = zoom;
            view.scroll = {sx, sx % 8};
            render::Framebuffer8 fb({400, 300});
            render::Framebuffer8 full({400, 300});
            for (const bool pixel : {false, true}) {
                view.pixel_clip = pixel;
                view.redraw = clip;
                fb.fill(kUntouched);
                renderer.draw(fb, map, view, {});
                view.redraw = whole;
                full.fill(kUntouched);
                renderer.draw(full, map, view, {});
                std::size_t outside = 0;
                std::size_t differ = 0;
                // Rows only (half size spills one below by design); away from the top and bottom edge, where cells are
                // cut by rows of their own (maps.md "Terrain" step 6).
                for (std::int32_t y = clip.y; y < clip.y + clip.h; ++y) {
                    const bool inner_row = y >= clip.y + 40 && y < clip.y + clip.h - 40;
                    for (std::int32_t x = 0; x < 400; ++x) {
                        if (!clip.contains({x, y})) {
                            outside += fb.at({x, y}) != kUntouched ? 1U : 0U;
                        } else if (inner_row) {
                            differ += fb.at({x, y}) != full.at({x, y}) ? 1U : 0U;
                        }
                    }
                }
                if (pixel) {
                    CHECK(outside == 0);
                    CHECK(differ == 0);  // the clip shows exactly what a larger view shows there
                } else {
                    outside_without += outside;
                }
            }
        }
    }
    CHECK(outside_without > 0);  // without it the terrain columns stick out (what Classic keeps)
}

TEST_CASE("HD map: images and HD canvases move like their pixels", "[render][hd][hdmap]") {
    Rng rng(3);
    render::Rgba32Image img{.size = {13, 9}, .bytes = {}};
    img.bytes.resize(13 * 9 * 4);
    render::HdCanvas canvas;
    canvas.reset({0, 0, 13, 9}, 1);
    for (int round = 0; round < 50; ++round) {
        for (std::size_t i = 0; i < img.bytes.size(); ++i) {
            img.bytes[i] = static_cast<std::uint8_t>(pick(rng, 0, 255));
        }
        for (std::int32_t y = 0; y < 9; ++y) {
            for (std::int32_t x = 0; x < 13; ++x) {
                canvas.put({x, y}, static_cast<std::uint8_t>(pick(rng, 0, 255)));
            }
        }
        const render::Point by{pick(rng, -14, 14), pick(rng, -10, 10)};
        render::Rgba32Image moved = img;
        render::shift(moved, by);
        render::HdCanvas moved_canvas = canvas;
        moved_canvas.shift(by);
        for (std::int32_t y = 0; y < 9; ++y) {
            for (std::int32_t x = 0; x < 13; ++x) {
                const std::int32_t sx = x - by.x;
                const std::int32_t sy = y - by.y;
                if (sx < 0 || sy < 0 || sx >= 13 || sy >= 9) {
                    continue;  // uncovered: stale
                }
                if (std::abs(by.x) < 13 && std::abs(by.y) < 9) {
                    CHECK(std::equal(moved.bytes.begin() + (y * 13 + x) * 4, moved.bytes.begin() + (y * 13 + x) * 4 + 4,
                                     img.bytes.begin() + (sy * 13 + sx) * 4));
                    CHECK(moved_canvas.index_at({x, y}) == canvas.index_at({sx, sy}));
                }
            }
        }
    }
}

TEST_CASE("HD map: a new key starts a new picture, an unknown version asks for everything", "[render][hd][hdmap]") {
    Rng rng(7);
    const render::MapGraphics graphics = random_graphics(rng);
    const world::GameTables tables = random_tables(rng);
    World w(rng);
    const render::HdSpriteSet sprites = random_hd(rng, graphics, 2, nullptr);
    render::MapRenderer renderer(graphics, tables);
    render::Framebuffer8 fb({640, 480});
    render::HdMap hd;
    const render::MapViewport view{.cell_x = 8, .cell_y = 2};
    const world::MapData map = world::MapData::from_files(w.f, "synthetic");
    const auto draw = [&](const render::HdMapKey& key) {
        render::HdMapRecording& rec = hd.begin(key, view);
        renderer.record_hd(&rec);
        renderer.draw(fb, map, view);
        renderer.record_hd(nullptr);
        hd.finish(renderer);
    };
    const render::HdMapKey key{.area = view.redraw, .scale = 2, .sprites = &sprites, .generation = 1};
    draw(key);
    CHECK(hd.tiles_drawn() == hd.tile_count());
    const std::uint64_t v1 = hd.version();
    draw(key);
    CHECK(hd.tiles_drawn() == 0);  // nothing changed
    CHECK(hd.changes_since(v1).rects.empty());
    CHECK_FALSE(hd.changes_since(v1).all);
    CHECK(hd.changes_since(0).all);

    render::HdMapKey other = key;
    other.generation = 2;  // the art was replaced in place
    draw(other);
    CHECK(hd.tiles_drawn() == hd.tile_count());
    CHECK(hd.changes_since(hd.version() - 1).all);

    // A draw that throws leaves no half-recorded picture behind: the next one draws everything.
    static_cast<void>(hd.begin(other, view));
    hd.abort();
    draw(other);
    CHECK(hd.tiles_drawn() == hd.tile_count());
}
