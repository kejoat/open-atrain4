// A4.FMT `I` map pictures (docs/spec/ui.md 2.10) with a recording sprite drawer: composition rules, draw order,
// placement, the built-in office rows and the cache. No game data.
#include "oa4/ui/tile_picture.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

#include "oa4/ui/fmt_window.hpp"
#include "ui_test_support.hpp"

using namespace oa4::ui;
using oa4::render::Framebuffer8;
using oa4::render::Point;
using oa4::render::Rect;

namespace {

struct Call {
    std::uint16_t id = 0;
    Point at{};
    int frame = 0;
    bool operator==(const Call&) const = default;
};

// Records every sprite call and stamps one pixel of index (id & 0xFF) at the call position (clipped).
struct Recorder {
    std::vector<Call> calls;
    TileSpriteDrawer drawer() {
        return [this](Framebuffer8& fb, std::uint16_t id, Point at, int frame, Rect clip) {
            calls.push_back({id, at, frame});
            if (clip.contains(at)) {
                fb.put(at, static_cast<std::uint8_t>(id & 0xFF));
            }
        };
    }
    [[nodiscard]] std::vector<Call> without_ground() const {
        std::vector<Call> out;
        std::ranges::copy_if(calls, std::back_inserter(out),
                             [](const Call& c) { return c.id != 0x33 && c.id != 0x34; });
        return out;
    }
};

std::array<std::uint16_t, kPictureCells> empty_cells() {
    std::array<std::uint16_t, kPictureCells> c{};
    c.fill(kEmptyCell);
    return c;
}

}  // namespace

TEST_CASE("tile picture modes and shifts", "[ui][picture]") {
    CHECK(tile_picture_mode(0) == 0);
    CHECK(tile_picture_mode(6) == 2);
    CHECK(tile_picture_mode(7) == 1);
    CHECK(tile_picture_mode(8) == 13);
    CHECK(tile_picture_mode(20) == 12);
    CHECK(tile_picture_mode(21) == 3);
    CHECK(tile_picture_mode(26) == 3);
    CHECK(tile_picture_mode(27) == 6);
    CHECK(tile_picture_mode(28) == 5);
    CHECK(tile_picture_mode(29) == 4);
    CHECK(tile_picture_mode(30) == 9);
    CHECK(tile_picture_mode(31) == 10);
    CHECK(tile_picture_mode(32) == 11);
    CHECK(tile_picture_mode(25) == 0);
    CHECK(tile_picture_shift(12) == 12);
    CHECK(tile_picture_shift(99) == 99);
    CHECK(tile_picture_shift(100) == 0);
    CHECK(tile_picture_shift(104) == -4);
}

TEST_CASE("single tile picture: 32 x 32, no ground, centred and shifted", "[ui][picture]") {
    Recorder rec;
    const Framebuffer8 work = compose_tile_picture(rec.drawer(), 240, {}, {32, 34});
    CHECK(work.size() == oa4::render::Size{32, 32});
    REQUIRE(rec.calls == std::vector<Call>{{240, {0, 0}, 0}});
    CHECK(work.at({0, 0}) == 240);
    CHECK(work.at({5, 5}) == 0x0B);  // the work image's background

    Framebuffer8 fb({64, 64}, 0x77);
    Canvas canvas(fb);
    // Box (10, 20) 32 x 34: centring (0, 1), p2 = 102 -> -2: work corner at (10, 19), row 19 clipped by the box.
    place_tile_picture(canvas, work, {10, 20, 32, 34}, 0, 102);
    CHECK(fb.at({10, 19}) == 0x77);
    CHECK(fb.at({11, 20}) == 0x0B);
    CHECK(fb.at({10, 50}) == 0x0B);  // work row 31
    CHECK(fb.at({10, 51}) == 0x77);  // below the work image, still inside the box: untouched
    CHECK(fb.at({42, 30}) == 0x77);  // right of the box
}

TEST_CASE("grid picture: ground cover first, then the cells row by row", "[ui][picture]") {
    Recorder rec;
    auto cells = empty_cells();
    cells[6] = 0x43;   // row 0, column 6
    cells[7] = 0x44;   // row 1, column 0
    cells[34] = 0x45;  // row 4, column 6
    const Framebuffer8 work = compose_tile_picture(rec.drawer(), 512, cells, {99, 48});
    CHECK(work.size() == oa4::render::Size{192, 112});
    // Box 99 x 48: 12 ground rows from y -16, 10 columns from x -32, odd rows 16 px to the right.
    REQUIRE(rec.calls.size() == 120 + 3);
    CHECK(rec.calls[0] == Call{0x33, {-32, -16}, 0});
    CHECK(rec.calls[1] == Call{0x33, {0, -16}, 0});
    CHECK(rec.calls[10] == Call{0x33, {-16, -8}, 0});
    CHECK(rec.calls[119] == Call{0x33, {272, 72}, 0});
    // Cells: x = (r - c) * 16 + 96, y = 8 r + 8 c.
    CHECK(rec.without_ground() == std::vector<Call>{{0x43, {0, 48}, 0}, {0x44, {112, 8}, 0}, {0x45, {64, 80}, 0}});
}

TEST_CASE("grid picture: box size sets the ground range", "[ui][picture]") {
    Recorder rec;
    (void)compose_tile_picture(rec.drawer(), 512, empty_cells(), {49, 88});
    // h 88: r1 = 6 -> (6 + 1 + 2) * 2 = 18 rows; w 49: c1 = 0 -> 8 columns.
    CHECK(rec.calls.size() == 18U * 8U);
}

TEST_CASE("grid picture: wide spacing of modes 1 and 2", "[ui][picture]") {
    {
        Recorder rec;
        auto cells = empty_cells();
        cells[7 * 4 + 1] = 0x20;                                                                 // row 4, column 1
        const Framebuffer8 work = compose_tile_picture(rec.drawer(), 512 + 7, cells, {49, 42});  // k 7 -> mode 1
        CHECK(work.size() == oa4::render::Size{192, 4 * 24 + 6 * 8 + 32});
        CHECK(rec.without_ground() == std::vector<Call>{{0x20, {144, 104}, 0}});
    }
    {
        Recorder rec;
        auto cells = empty_cells();
        cells[7 * 4 + 1] = 0x20;
        const Framebuffer8 work = compose_tile_picture(rec.drawer(), 512 + 6, cells, {49, 42});  // k 6 -> mode 2
        CHECK(work.size() == oa4::render::Size{192, 4 * 8 + 6 * 24 + 32});
        CHECK(rec.without_ground() == std::vector<Call>{{0x20, {144, 56}, 0}});
    }
}

TEST_CASE("grid picture: the second ground tile of modes 9, 10 and 13", "[ui][picture]") {
    const auto ground_at = [](const Recorder& rec, std::size_t cols, int r, int c) {
        return rec.calls.at(static_cast<std::size_t>(r) * cols + static_cast<std::size_t>(c)).id;
    };
    Recorder rec9;
    (void)compose_tile_picture(rec9.drawer(), 512 + 30, empty_cells(), {99, 48});  // mode 9, 12 x 10
    CHECK(ground_at(rec9, 10, 0, 0) == 0x34);                                      // c < r / 2 + 1
    CHECK(ground_at(rec9, 10, 0, 1) == 0x33);
    CHECK(ground_at(rec9, 10, 5, 2) == 0x34);
    CHECK(ground_at(rec9, 10, 5, 3) == 0x33);
    Recorder rec13;
    (void)compose_tile_picture(rec13.drawer(), 512 + 8, empty_cells(), {99, 48});  // mode 13
    CHECK(ground_at(rec13, 10, 0, 9) == 0x34);                                     // c < (20 - r) / 2
    CHECK(ground_at(rec13, 10, 11, 3) == 0x34);
    CHECK(ground_at(rec13, 10, 11, 4) == 0x33);
}

TEST_CASE("grid picture: codes 700 and 800 up", "[ui][picture]") {
    Recorder rec;
    auto cells = empty_cells();
    cells[0] = 705;  // sprite 255
    cells[1] = 804;  // ground 0x0B, then sprite 254
    (void)compose_tile_picture(rec.drawer(), 512 + 1, cells, {99, 50});
    CHECK(rec.without_ground() == std::vector<Call>{{255, {96, 0}, 0}, {0x0B, {80, 8}, 0}, {254, {80, 8}, 0}});
}

TEST_CASE("grid picture: buildings (k >= 20)", "[ui][picture]") {
    SECTION("mode 3 borrows the height byte (-1 - r) << 6 and draws the base tile") {
        Recorder rec;
        auto cells = empty_cells();
        cells[7 * 0 + 3] = 0x70;
        cells[7 * 2 + 3] = 0x70;
        (void)compose_tile_picture(rec.drawer(), 512 + 21, cells, {99, 60});
        CHECK(rec.without_ground() ==
              std::vector<Call>{{4, {48, 24}, 3}, {0x70, {48, 24}, 3}, {4, {80, 40}, 1}, {0x70, {80, 40}, 1}});
    }
    SECTION("mode 6: frame (c - 1) & 3") {
        Recorder rec;
        auto cells = empty_cells();
        cells[7 * 3 + 0] = 0x73;
        (void)compose_tile_picture(rec.drawer(), 512 + 22, cells, {99, 44});
        CHECK(rec.without_ground() == std::vector<Call>{{4, {144, 24}, 3}, {0x73, {144, 24}, 3}});
    }
    SECTION("mode 12 (k 20) draws no base tile") {
        Recorder rec;
        auto cells = empty_cells();
        cells[0] = 0x43;
        (void)compose_tile_picture(rec.drawer(), 512 + 20, cells, {99, 48});
        CHECK(rec.without_ground() == std::vector<Call>{{0x43, {96, 0}, 0}});
    }
    SECTION("modes 5 and 4") {
        Recorder rec5;
        auto cells = empty_cells();
        cells[7 * 3 + 2] = 0x71;
        (void)compose_tile_picture(rec5.drawer(), 512 + 23, cells, {99, 44});
        CHECK(rec5.without_ground() == std::vector<Call>{{4, {112, 40}, 3}, {0x71, {112, 40}, 3}});
        Recorder rec4;
        (void)compose_tile_picture(rec4.drawer(), 512 + 24, cells, {99, 44});
        CHECK(rec4.without_ground() == std::vector<Call>{{4, {112, 40}, 2}, {0x71, {112, 40}, 2}});
    }
    SECTION("stacks and excluded first sprites") {
        Recorder rec;
        auto cells = empty_cells();
        cells[0] = 0x101;  // three times the same storey
        cells[1] = 0x111;  // four consecutive sprites
        cells[2] = 0x53;   // no base tile
        cells[3] = 0x46;   // 0x46 + 0x47 at the same position
        (void)compose_tile_picture(rec.drawer(), 512 + 25, cells, {99, 48});
        CHECK(rec.without_ground() == std::vector<Call>{{4, {96, 0}, 0},
                                                        {0x101, {96, 0}, 0},
                                                        {0x101, {96, -16}, 0},
                                                        {0x101, {96, -32}, 0},
                                                        {4, {80, 8}, 0},
                                                        {0x111, {80, 8}, 0},
                                                        {0x112, {80, -8}, 0},
                                                        {0x113, {80, -24}, 0},
                                                        {0x114, {80, -40}, 0},
                                                        {0x53, {64, 16}, 0},
                                                        {4, {48, 24}, 0},
                                                        {0x46, {48, 24}, 0},
                                                        {0x47, {48, 24}, 0}});
    }
    SECTION("modes 9, 10 and 11 replace or carry the code") {
        auto cells = empty_cells();
        cells[0] = 103;
        Recorder rec9;
        (void)compose_tile_picture(rec9.drawer(), 512 + 30, cells, {99, 56});
        CHECK(rec9.without_ground() == std::vector<Call>{{61, {96, 0}, 0}, {67, {96, -16}, 0}});  // 61: bare
        Recorder rec10;
        (void)compose_tile_picture(rec10.drawer(), 512 + 31, cells, {99, 56});
        CHECK(rec10.without_ground() == std::vector<Call>{{55, {96, 0}, 0}, {141, {96, -16}, 0}});  // 55: bare
        Recorder rec11;
        (void)compose_tile_picture(rec11.drawer(), 512 + 32, cells, {49, 88});
        CHECK(rec11.without_ground() ==
              std::vector<Call>{{4, {96, 0}, 0}, {0x3F, {96, 0}, 0}, {0x3F, {96, -16}, 0}, {103, {96, -32}, 0}});
    }
}

TEST_CASE("built-in office row pictures", "[ui][picture]") {
    const auto table = [](std::size_t i) { return static_cast<std::uint8_t>(i); };  // byte value = offset
    auto c = builtin_picture_cells(60, table);
    CHECK(c[34] == 0x100);
    CHECK(std::ranges::count(c, kEmptyCell) == 34);
    c = builtin_picture_cells(70, table);  // entry 10: cells 34 and 33
    CHECK(c[34] == 0x100 + 90);
    CHECK(c[33] == 0x100 + 90);
    c = builtin_picture_cells(71, table);  // 11: 34 and 27
    CHECK(c[27] == 0x100 + 99);
    c = builtin_picture_cells(73, table);  // 13: 34, 27, 20
    CHECK(c[20] == 0x100 + 117);
    CHECK(std::ranges::count(c, kEmptyCell) == 32);
    c = builtin_picture_cells(74, table);  // 14: 26 from byte 0, 33 and 27 from byte 1
    CHECK(c[26] == 0x100 + 126);
    CHECK(c[33] == 0x100 + 127);
    CHECK(c[27] == 0x100 + 127);
    CHECK(c[34] == kEmptyCell);
    c = builtin_picture_cells(75, table);
    CHECK(std::ranges::count(c, kEmptyCell) == 35);
}

TEST_CASE("tile pictures are composed once per key and size", "[ui][picture]") {
    Recorder rec;
    TilePictures pictures(rec.drawer());
    Framebuffer8 fb({200, 200}, 0);
    Canvas canvas(fb);
    const int key = 0;
    pictures.draw(canvas, &key, 240, 0, 0, {}, {0, 0, 32, 34});
    pictures.draw(canvas, &key, 240, 0, 0, {}, {40, 0, 32, 34});
    CHECK(rec.calls.size() == 1);
    CHECK(pictures.cached() == 1);
    CHECK(fb.at({40, 1}) == 240);
    pictures.clear();
    pictures.draw(canvas, &key, 240, 0, 0, {}, {0, 0, 32, 34});
    CHECK(rec.calls.size() == 2);
}

TEST_CASE("A4.FMT I records draw their picture through the renderer", "[ui][picture][fmt]") {
    using namespace oa4::ui::test;
    const oa4::formats::A4Fmt fmt =
        make_fmt(2, {win(1, 60, 60, {rec('I', {4, 6, 32, 34, 7, 0, 0}), rec('I', {40, 6, 0, 34, 512, 0, 0})})});
    Framebuffer8 fb({100, 100}, 0);
    Canvas canvas(fb);
    {
        const FmtRenderer plain(fmt, {});
        const DrawnWindow d = plain.draw(canvas, 1, 10, 10);
        CHECK(d.skipped_records == 2);
        CHECK(fb.at({14, 16}) == colour::grey);
    }
    Recorder rec;
    TilePictures pictures(rec.drawer());
    const FmtRenderer renderer(fmt, {}, &pictures);
    const DrawnWindow d = renderer.draw(canvas, 1, 10, 10);
    CHECK(d.skipped_records == 0);
    CHECK(fb.at({14, 16}) == colour::grey);  // box 32 x 34: the work image is centred one row down
    CHECK(fb.at({14, 17}) == 7);             // the tile's pixel at the work image's corner
    REQUIRE(d.hits.size() == 2);             // the box with w 0 registers none
    CHECK(d.hits[0].flags == 0);
}
