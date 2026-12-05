// HD replacement art (D6 (b), docs/design/hd-art.md): paths, PNG rules and the layer rule, on synthetic art only.
#include <catch2/catch_test_macros.hpp>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "memory_layer.hpp"
#include "oa4/content/png_decode.hpp"
#include "oa4/content/replacements.hpp"
#include "oa4/formats/hd_image.hpp"
#include "oa4/formats/png.hpp"

namespace {

using namespace oa4;
using Bytes = std::vector<std::uint8_t>;
using content::HdArtPath;
using test::MemoryLayer;

formats::Palette grey_palette() {
    formats::Palette p;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const auto v = formats::expand_6bit(static_cast<std::uint8_t>(i / 4));
        p.colors[i] = {.r = v, .g = v, .b = static_cast<std::uint8_t>(255 - v)};
    }
    return p;
}

formats::IndexedImage image(std::uint32_t w, std::uint32_t h, std::uint8_t fill) {
    return {.width = w, .height = h, .pixels = Bytes(std::size_t{w} * h, fill)};
}

// w x h RGBA, every pixel (r, g, b, a).
Bytes rgba(std::uint32_t w, std::uint32_t h, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    Bytes out;
    for (std::size_t i = 0; i < std::size_t{w} * h; ++i) {
        out.insert(out.end(), {r, g, b, a});
    }
    return out;
}

std::shared_ptr<MemoryLayer> layer(std::string id, std::map<std::string, Bytes> files) {
    return std::make_shared<MemoryLayer>(std::move(id), std::move(files));
}

}  // namespace

TEST_CASE("HD art paths", "[content][mods][hd]") {
    CHECK(content::hd_picture_path("over05.256", 2) == "hd/2x/pictures/OVER05.256.png");
    CHECK(content::hd_sprite_path(67, 4) == "hd/4x/sprites/T02.X32/3.png");

    const auto pic = content::parse_hd_art_path("HD/3x/Pictures/stock.256.PNG");
    REQUIRE(pic);
    CHECK(pic->kind == HdArtPath::Kind::picture);
    CHECK(pic->scale == 3);
    CHECK(pic->file == "STOCK.256");
    const auto spr = content::parse_hd_art_path("hd/2x/sprites/T08.X32/63.png");
    REQUIRE(spr);
    CHECK(spr->kind == HdArtPath::Kind::sprite);
    CHECK(spr->sprite_id == 511);

    for (const char* bad :
         {"hd/1x/pictures/A.256.png", "hd/5x/pictures/A.256.png", "hd/2x/pictures/.png", "hd/2x/pictures/a/b.png",
          "hd/2x/sprites/T09.X32/0.png", "hd/2x/sprites/T01.X32/64.png", "hd/2x/sprites/T01.X32/07.png",
          "hd/2x/sprites/T01.X32/x.png", "hd/2x/fonts/A.png", "hd/2x/pictures/A.256.bmp", "pictures/A.256.png"}) {
        INFO(bad);
        CHECK_FALSE(content::parse_hd_art_path(bad));
    }
}

TEST_CASE("HD PNG rules without the original", "[content][mods][hd]") {
    const auto decode = [](const Bytes& b) { return content::decode_png(b, "t.png"); };
    // Sprites: 32 k wide, alpha 0 or 255.
    CHECK_FALSE(content::check_hd_png(decode(formats::encode_png_rgba(64, 4, rgba(64, 4, 1, 2, 3, 0))), 2, true));
    CHECK(content::check_hd_png(decode(formats::encode_png_rgba(64, 4, rgba(64, 4, 1, 2, 3, 128))), 2, true) ==
          "pixel (0, 0) has alpha 128; only 0 (transparent) and 255 are allowed");
    CHECK(content::check_hd_png(decode(formats::encode_png_rgba(66, 4, rgba(66, 4, 1, 2, 3, 255))), 2, true) ==
          "width 66; a sprite at 2x is 64 pixels wide");
    CHECK(content::check_hd_png(decode(formats::encode_png_rgba(64, 5, rgba(64, 5, 1, 2, 3, 255))), 2, true) ==
          "size 64 x 5 is not a multiple of the scale 2");
    // Pictures: opaque.
    CHECK(content::check_hd_png(decode(formats::encode_png_rgba(6, 3, rgba(6, 3, 1, 2, 3, 0))), 3, false)
              ->starts_with("pixel (0, 0) has alpha 0; pictures are opaque"));
    CHECK_FALSE(content::check_hd_png(decode(formats::encode_png_indexed(image(6, 3, 7), grey_palette())), 3, false));
    CHECK(content::check_hd_png(decode(formats::encode_png_gray1(image(6, 3, 1))), 3, false)->starts_with("greyscale"));
}

TEST_CASE("Replacements: HD sprites and pictures, indexed and true colour", "[content][mods][hd]") {
    const formats::Palette pal = grey_palette();
    const formats::Sprite sprite{.image = image(32, 2, 4), .y_offset = 0};
    const formats::IndexedImage picture = image(5, 2, 1);

    Bytes tc = rgba(64, 4, 200, 10, 10, 255);
    tc[3] = 0;  // pixel (0, 0) transparent
    content::Vfs vfs;
    vfs.mount(layer("m", {{"hd/2x/sprites/T01.X32/3.png", formats::encode_png_indexed(image(64, 4, 9), pal)},
                          {"hd/2x/sprites/T01.X32/4.png", formats::encode_png_rgba(64, 4, tc)},
                          {"hd/3x/sprites/T01.X32/4.png", formats::encode_png_rgba(96, 9, rgba(96, 9, 1, 1, 1, 255))},
                          {"hd/4x/pictures/A.256.png", formats::encode_png_rgba(20, 8, rgba(20, 8, 7, 7, 7, 255))}}));
    content::Replacements r(vfs);

    const auto indexed = r.hd_sprite(3, sprite, pal, 2);
    REQUIRE(indexed);
    CHECK(indexed->image.scale == 2);
    CHECK_FALSE(indexed->image.true_colour());
    CHECK(indexed->image.indices[0] == 9);

    const auto tcs = r.hd_sprite(4, sprite, pal, 2);
    REQUIRE(tcs);
    REQUIRE(tcs->image.true_colour());
    CHECK(tcs->image.indices[0] == 0);  // transparent
    CHECK(tcs->image.colours[0] == 0);
    CHECK(tcs->image.indices[1] != 0);  // anchored, never to the transparent index
    CHECK(tcs->image.colours[1] == formats::pack_true_colour({.r = 200, .g = 10, .b = 10}));

    CHECK_FALSE(r.hd_sprite(4, sprite, pal, 3));  // 96 x 9 for 32 x 2 at 3x
    CHECK(r.rejections().back().reason == "size 96 x 9; at 3x the original's 32 x 2 is 96 x 6");
    CHECK_FALSE(r.hd_sprite(5, sprite, pal, 2));  // none
    CHECK_FALSE(r.hd_sprite(3, sprite, pal, 1));  // 1x is not HD art

    const auto pic = r.hd_picture("a.256", picture, pal, 4);
    REQUIRE(pic);
    CHECK(pic->image.width == 20);
    CHECK(pic->image.colours[0] == formats::pack_true_colour({.r = 7, .g = 7, .b = 7}));
    CHECK(r.used() == 3);
}

TEST_CASE("Replacements: HD art below the layer of the 1x art in use is ignored", "[content][mods][hd]") {
    const formats::Palette pal = grey_palette();
    const formats::Sprite sprite{.image = image(32, 2, 4), .y_offset = 0};
    content::Vfs vfs;
    vfs.mount(layer("low", {{"hd/2x/sprites/T01.X32/1.png", formats::encode_png_indexed(image(64, 4, 5), pal)}}));
    vfs.mount(layer("high", {{"sprites/T01.X32/1.png", formats::encode_png_indexed(image(32, 2, 6), pal)}}));
    vfs.mount(layer("top", {{"sprites/T01.X32/2.png", formats::encode_png_indexed(image(32, 2, 6), pal)},
                            {"hd/2x/sprites/T01.X32/2.png", formats::encode_png_indexed(image(64, 4, 8), pal)}}));
    content::Replacements r(vfs);

    const auto one = r.sprite(1, sprite, pal);
    REQUIRE(one);
    CHECK(one->source.mod == "high");
    CHECK(one->source.layer_index == 1);
    CHECK_FALSE(r.hd_sprite(1, sprite, pal, 2, one->source.layer_index));  // low's HD art: below "high"
    CHECK(r.hd_sprite(1, sprite, pal, 2));                                 // without the rule it would be used

    const auto two = r.sprite(2, sprite, pal);
    REQUIRE(two);
    const auto hd = r.hd_sprite(2, sprite, pal, 2, two->source.layer_index);  // the same layer: used
    REQUIRE(hd);
    CHECK(hd->source.mod == "top");
    CHECK(r.rejections().empty());
}
