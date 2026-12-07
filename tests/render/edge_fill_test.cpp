// Title edge fill (render/edge_fill.hpp, approach A2): the production code against a per-pixel reference written
// like the mockup script that the owner chose (floating point, local/tmp/mockups/title/work/render.py edge_map), on a
// synthetic 640x480 picture at 16:9, 21:9, taller-than-4:3 windows and every whole-number scale.
#include "oa4/render/edge_fill.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstdint>
#include <vector>

#include "oa4/render/scaling.hpp"

namespace {

using oa4::formats::IndexedImage;
using oa4::formats::Palette;
using oa4::render::EdgeBand;
using oa4::render::Presentation;
using oa4::render::Rgba32Image;
using oa4::render::Size;

constexpr EdgeBand kBand{179, 96};  // the title picture's logo-free band (app::kTitleEdgeBand)

// Every pixel different from its neighbours, so a wrong column or row shows.
IndexedImage test_picture() {
    IndexedImage p{.width = 640, .height = 480, .pixels = {}};
    p.pixels.resize(640U * 480U);
    for (std::uint32_t y = 0; y < 480; ++y) {
        for (std::uint32_t x = 0; x < 640; ++x) {
            p.pixels[y * 640 + x] = static_cast<std::uint8_t>((x * 7U + y * 13U + (x * y) / 5U) & 0xFFU);
        }
    }
    return p;
}

Palette test_palette(int percent = 100) {
    Palette pal;
    for (std::size_t i = 0; i < pal.colors.size(); ++i) {
        const auto c = [&](std::size_t v) {
            return static_cast<std::uint8_t>((v & 0xFFU) * static_cast<std::size_t>(percent) / 100U);
        };
        pal.colors[i] = {c(i), c(255 - i), c(i * 3 + 17)};
    }
    return pal;
}

// The canvas as the presentation gets it: the picture through the palette.
Rgba32Image canvas_rgba(const IndexedImage& p, const Palette& pal) {
    Rgba32Image img{.size = {640, 480}, .bytes = {}};
    for (const std::uint8_t i : p.pixels) {
        img.bytes.insert(img.bytes.end(), {pal.colors[i].r, pal.colors[i].g, pal.colors[i].b, 0xFF});
    }
    return img;
}

// The mockup's edge_map, element by element in double precision.
std::vector<std::int32_t> reference_axis(int n_screen, int n_src, int start, int s, int margin) {
    std::vector<std::int32_t> src(static_cast<std::size_t>(n_screen));
    const int end = start + n_src * s;
    double big_before = 0;
    double big_after = 0;
    for (int pos = 0; pos < n_screen; ++pos) {
        big_before = std::max(big_before, start - pos - 0.5);
        big_after = std::max(big_after, pos - end + 0.5);
    }
    for (int pos = 0; pos < n_screen; ++pos) {
        const int inside = pos - start >= 0 ? (pos - start) / s : -1;
        src[static_cast<std::size_t>(pos)] = inside;
        for (int side = 0; side < 2; ++side) {
            const double dist = side == 0 ? start - pos - 0.5 : pos - end + 0.5;
            if (dist <= 0) {
                continue;
            }
            const double big = side == 0 ? big_before : big_after;
            double t = 0;
            if (big / s <= margin) {
                t = dist / s;
            } else {
                const double a = 1.0 / s;
                const double b = (margin - big * a) / (big * big);
                t = a * dist + b * (dist * dist);
            }
            const int ti = std::min(static_cast<int>(std::floor(t)), margin - 1);
            src[static_cast<std::size_t>(pos)] = side == 0 ? ti : n_src - 1 - ti;
        }
    }
    return src;
}

// Byte offset of window pixel (x, y) in an RGBA image `w` pixels wide.
std::size_t offset(int x, int y, int w) {
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4;
}

Presentation title_presentation(Size output, int zoom) {
    oa4::render::ScalingSettings s;
    s.mode = oa4::render::AspectMode::fixed;
    s.zoom = zoom;
    return oa4::render::compute_presentation(output, s);
}

}  // namespace

TEST_CASE("edge fill axis: plain mirror when the bar is narrower than the band, the canvas mapping inside",
          "[render][edge_fill]") {
    // 1920 wide, 640 x 2 at x 320: 320 window pixels = 160 source pixels per bar, band 179.
    const auto u = oa4::render::edge_fill_axis(1920, 640, 320, 2, 179);
    REQUIRE(u.size() == 1920);
    CHECK(u[320] == 0);
    CHECK(u[321] == 0);
    CHECK(u[322] == 1);
    CHECK(u[1599] == 639);
    // Mirrored at the seam at the same pixel size: 319, 318 = column 0; 317, 316 = column 1; ...
    CHECK(u[319] == 0);
    CHECK(u[318] == 0);
    CHECK(u[317] == 1);
    CHECK(u[0] == 159);
    CHECK(u[1600] == 639);
    CHECK(u[1601] == 639);
    CHECK(u[1602] == 638);
    CHECK(u[1919] == 640 - 160);
}

TEST_CASE("edge fill axis: progressive stretch ends at the band, monotonic, never leaves it", "[render][edge_fill]") {
    // 5120 x 2160: canvas x4 at 1280; 320 source pixels per bar squeezed into the band of 179.
    const auto u = oa4::render::edge_fill_axis(5120, 640, 1280, 4, 179);
    CHECK(u[1279] == 0);
    CHECK(u[0] == 178);
    CHECK(u[5119] == 640 - 179);
    for (std::size_t x = 1; x < 1280; ++x) {
        CHECK(u[x - 1] >= u[x]);  // further out = deeper into the band
        CHECK(u[x] <= 178);
    }
    for (std::size_t x = 3841; x < 5120; ++x) {
        CHECK(u[x] <= u[x - 1]);
        CHECK(u[x] >= 640 - 179);
    }
}

TEST_CASE("edge fill matches the A2 reference at 16:9, 21:9, taller than 4:3 and every whole-number scale",
          "[render][edge_fill]") {
    const auto [w, h, zoom] = GENERATE(table<int, int, int>({
        {1920, 1080, 0},  // 16:9, x2, plain mirror on all sides
        {3840, 2160, 0},  // 16:9, x4
        {2560, 1440, 3},  // 16:9, x3 (the map screen's zoom), top and bottom bars too
        {2560, 1080, 0},  // 21:9, x2
        {3440, 1440, 0},  // 21:9, x3
        {5120, 2160, 0},  // 21:9, x4
        {5120, 2160, 2},  // 21:9 at a smaller zoom: wide bars on all sides
        {1080, 1920, 0},  // portrait (taller than 4:3), x1
        {1920, 1200, 0},  // 16:10
        {640, 600, 0},    // 4:3 width, bars above and below only
    }));
    CAPTURE(w, h, zoom);
    const Size out{w, h};
    const Presentation where = title_presentation(out, zoom);
    const IndexedImage pic = test_picture();
    const Palette pal = test_palette();
    const Rgba32Image canvas = canvas_rgba(pic, pal);

    Rgba32Image fill;
    REQUIRE(oa4::render::draw_edge_fill(pic, pal, out, where, kBand, fill));
    Rgba32Image shown;
    oa4::render::compose_window(&fill, canvas, out, where, shown);
    REQUIRE(shown.size == out);

    const auto u = reference_axis(w, 640, where.dest.x, where.scale, kBand.x);
    const auto v = reference_axis(h, 480, where.dest.y, where.scale, kBand.y);
    CHECK(u == oa4::render::edge_fill_axis(w, 640, where.dest.x, where.scale, kBand.x));
    CHECK(v == oa4::render::edge_fill_axis(h, 480, where.dest.y, where.scale, kBand.y));
    std::size_t wrong = 0;
    std::size_t centre_wrong = 0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::uint8_t* got = shown.bytes.data() + offset(x, y, w);
            if (where.dest.contains({x, y})) {
                // Centre: byte-identical to the canvas scaled by the whole-number factor.
                const std::uint8_t* c = canvas.bytes.data() +
                                        offset((x - where.dest.x) / where.scale, (y - where.dest.y) / where.scale, 640);
                centre_wrong += std::equal(got, got + 4, c) ? 0U : 1U;
                continue;
            }
            const auto& col = pal.colors[pic.pixels[static_cast<std::size_t>(v[static_cast<std::size_t>(y)]) * 640 +
                                                    static_cast<std::size_t>(u[static_cast<std::size_t>(x)])]];
            wrong += got[0] == col.r && got[1] == col.g && got[2] == col.b && got[3] == 0xFF ? 0U : 1U;
        }
    }
    CHECK(centre_wrong == 0);
    CHECK(wrong == 0);
}

// The focus view (#110) stretches the 640x480 picture to the window height (1080 / 480 = 2.25): the fill follows the
// same formula with that scale. Against the mockup reference in double precision with s = 2.25 (an exact binary
// fraction, so the floating-point reference is exact too), and the axis whole-number overload unchanged.
TEST_CASE("edge fill: a picture stretched to the window height (fit, focus view) gets its fill too",
          "[render][edge_fill]") {
    const IndexedImage pic = test_picture();
    const Palette pal = test_palette();
    oa4::render::ScalingSettings fit;
    fit.mode = oa4::render::AspectMode::fit;
    const Presentation where = oa4::render::compute_presentation({1920, 1080}, fit);
    REQUIRE(where.dest == oa4::render::Rect{240, 0, 1440, 1080});
    REQUIRE(where.smooth);
    Rgba32Image fill;
    REQUIRE(oa4::render::draw_edge_fill(pic, pal, {1920, 1080}, where, kBand, fill));
    const auto u =
        oa4::render::edge_fill_axis(1920, 640, 240, oa4::render::ScaleRatio{.num = 1440, .den = 640}, kBand.x);
    // The reference with a fractional scale: inside floor((pos - start) / s), the bars by the header's formula.
    const double s = 2.25;
    const int end = 240 + 1440;
    const double big = 240 - 0.5;
    std::size_t wrong = 0;
    for (int pos = 0; pos < 1920; ++pos) {
        int want = 0;
        if (pos < 240 || pos >= end) {
            const double dist = pos < 240 ? 240 - pos - 0.5 : pos - end + 0.5;
            const double t = big / s <= kBand.x ? dist / s : dist / s + (kBand.x - big / s) * dist * dist / (big * big);
            const int ti = std::min(static_cast<int>(std::floor(t)), kBand.x - 1);
            want = pos < 240 ? ti : 639 - ti;
        } else {
            want = static_cast<int>(std::floor((pos - 240) / s));
        }
        wrong += u[static_cast<std::size_t>(pos)] == want ? 0U : 1U;
    }
    CHECK(wrong == 0);
    // The seam: the window pixel left of the picture shows its column 0, the one right of it column 639.
    CHECK(u[239] == 0);
    CHECK(u[1680] == 639);
    // The fill's left bar pixel at mid height is that column of the picture row the presentation shows there.
    const auto v = oa4::render::edge_fill_axis(1080, 480, 0, oa4::render::ScaleRatio{.num = 1080, .den = 480}, kBand.y);
    const auto& c = pal.colors[pic.pixels[static_cast<std::size_t>(v[540]) * 640 + static_cast<std::size_t>(u[100])]];
    CHECK(fill.bytes[offset(100, 540, 1920)] == c.r);
    CHECK(fill.bytes[offset(100, 540, 1920) + 1] == c.g);
    // The whole-number overload is the ratio n / 1.
    CHECK(oa4::render::edge_fill_axis(1920, 640, 320, 2, 179) ==
          oa4::render::edge_fill_axis(1920, 640, 320, oa4::render::ScaleRatio{.num = 2, .den = 1}, 179));
}

TEST_CASE("edge fill: does not apply without bars or to another picture size", "[render][edge_fill]") {
    const IndexedImage pic = test_picture();
    const Palette pal = test_palette();
    Rgba32Image fill;
    // 640x480 window: the canvas covers it.
    CHECK_FALSE(oa4::render::draw_edge_fill(pic, pal, {640, 480}, title_presentation({640, 480}, 0), kBand, fill));
    // A canvas of another size (the map screen).
    const Presentation map = oa4::render::compute_presentation({1920, 1080}, {});
    CHECK_FALSE(oa4::render::draw_edge_fill(pic, pal, {1920, 1080}, map, kBand, fill));
    CHECK_FALSE(
        oa4::render::draw_edge_fill(pic, pal, {1920, 1080}, title_presentation({1920, 1080}, 0), {0, 96}, fill));
    // Without a backdrop the bars of the composed window are black, as before.
    Rgba32Image shown;
    const Presentation where = title_presentation({1920, 1080}, 0);
    oa4::render::compose_window(nullptr, canvas_rgba(pic, pal), {1920, 1080}, where, shown);
    CHECK(shown.bytes[0] == 0);
    CHECK(shown.bytes[3] == 0xFF);
}

TEST_CASE("edge fill follows palette changes (fades) and redraws only when something changed", "[render][edge_fill]") {
    const IndexedImage pic = test_picture();
    const Size out{2560, 1080};
    const Presentation where = title_presentation(out, 0);
    oa4::render::EdgeFill fill;
    const Rgba32Image* first = fill.update(pic, test_palette(), out, where, kBand);
    REQUIRE(first != nullptr);
    const std::uint64_t g1 = fill.generation();
    CHECK(fill.update(pic, test_palette(), out, where, kBand) == first);
    CHECK(fill.generation() == g1);  // nothing changed: no new upload
    // Every step of a fade to black: the fill is the same index picture through the darker palette.
    for (const int percent : {75, 50, 25, 0}) {
        const Palette dark = test_palette(percent);
        const Rgba32Image* f = fill.update(pic, dark, out, where, kBand);
        REQUIRE(f != nullptr);
        CHECK(fill.generation() > g1);
        Rgba32Image expected;
        REQUIRE(oa4::render::draw_edge_fill(pic, dark, out, where, kBand, expected));
        for (const auto& r : oa4::render::bar_rects(out, where.dest)) {
            for (int y = r.y; y < r.y + r.h; y += 7) {
                for (int x = r.x; x < r.x + r.w; x += 5) {
                    const std::size_t i = offset(x, y, out.w);
                    REQUIRE(std::equal(f->bytes.begin() + static_cast<std::ptrdiff_t>(i),
                                       f->bytes.begin() + static_cast<std::ptrdiff_t>(i + 4),
                                       expected.bytes.begin() + static_cast<std::ptrdiff_t>(i)));
                }
            }
        }
        if (percent == 0) {
            CHECK(f->bytes[0] == 0);  // faded out completely: black bars
        }
    }
    // A changed picture (cosmetic mod) or window size is noticed too.
    const std::uint64_t g2 = fill.generation();
    IndexedImage other = pic;
    other.pixels[0] ^= 1U;
    CHECK(fill.update(other, test_palette(0), out, where, kBand) != nullptr);
    CHECK(fill.generation() == g2 + 1);
    CHECK(fill.update(other, test_palette(0), {640, 480}, title_presentation({640, 480}, 0), kBand) == nullptr);
    fill.clear();
    CHECK(fill.update(pic, test_palette(), out, where, kBand) != nullptr);
}

TEST_CASE("bar rectangles: up to four, none when the canvas covers the window", "[render][edge_fill]") {
    using oa4::render::Rect;
    CHECK(oa4::render::bar_rects({640, 480}, {0, 0, 640, 480}).empty());
    CHECK(oa4::render::bar_rects({800, 600}, {-10, -10, 900, 700}).empty());
    CHECK(oa4::render::bar_rects({1920, 1080}, {320, 60, 1280, 960}) ==
          std::vector<Rect>{{0, 0, 1920, 60}, {0, 1020, 1920, 60}, {0, 60, 320, 960}, {1600, 60, 320, 960}});
    CHECK(oa4::render::bar_rects({3440, 1440}, {760, 0, 1920, 1440}) ==
          std::vector<Rect>{{0, 0, 760, 1440}, {2680, 0, 760, 1440}});
}

TEST_CASE("edge fill in the canvas: outside the area the mirrored picture or black, the area untouched",
          "[render][edge_fill]") {
    const IndexedImage pic = test_picture();
    // A 960 x 540 map screen with the picture at the centred 640 x 480 area (160, 30).
    const oa4::render::Rect area{160, 30, 640, 480};
    oa4::render::Framebuffer8 fb({960, 540}, 77);
    for (int y = 0; y < 480; ++y) {
        for (int x = 0; x < 640; ++x) {
            fb.put({160 + x, 30 + y}, pic.pixels[static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)]);
        }
    }
    const oa4::render::Framebuffer8 before = fb;
    const auto u = oa4::render::edge_fill_axis(960, 640, 160, 1, kBand.x);
    const auto v = oa4::render::edge_fill_axis(540, 480, 30, 1, kBand.y);
    REQUIRE(oa4::render::fill_canvas_outside(&pic, fb, area, kBand, 0));
    for (int y = 0; y < 540; ++y) {
        for (int x = 0; x < 960; ++x) {
            const bool inside = x >= 160 && x < 800 && y >= 30 && y < 510;
            const std::uint8_t expect =
                inside ? before.at({x, y})
                       : pic.pixels[static_cast<std::size_t>(v[static_cast<std::size_t>(y)]) * 640 +
                                    static_cast<std::size_t>(u[static_cast<std::size_t>(x)])];
            REQUIRE(fb.at({x, y}) == expect);
        }
    }
    // The seam mirrors the picture edge: the pixel left of the area equals the area's first column.
    CHECK(fb.at({159, 100}) == fb.at({160, 100}));
    CHECK(fb.at({100, 29}) == fb.at({100, 30}));

    // Edge fill off: black outside, the picture untouched.
    oa4::render::Framebuffer8 plain = before;
    REQUIRE(oa4::render::fill_canvas_outside(nullptr, plain, area, kBand, 5));
    CHECK(plain.at({0, 0}) == 5);
    CHECK(plain.at({959, 539}) == 5);
    CHECK(plain.at({159, 300}) == 5);
    CHECK(plain.at({160, 300}) == before.at({160, 300}));
    CHECK(plain.at({799, 509}) == before.at({799, 509}));
    CHECK(plain.at({800, 300}) == 5);

    // Not applicable: wrong picture size, an area outside the canvas.
    CHECK_FALSE(oa4::render::fill_canvas_outside(&pic, fb, {0, 0, 320, 240}, kBand, 0));
    CHECK_FALSE(oa4::render::fill_canvas_outside(&pic, fb, {500, 0, 640, 480}, kBand, 0));
}
