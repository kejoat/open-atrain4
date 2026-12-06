// VFS layers, the PNG and WAV readers and asset replacements (M8.5), on synthetic data only.
#include "oa4/content/vfs.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "memory_layer.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/content/png_decode.hpp"
#include "oa4/content/replacements.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/formats/wav.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using Bytes = std::vector<std::uint8_t>;
using test::bytes_of;
using test::MemoryLayer;

formats::Palette test_palette() {
    formats::Palette p;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        p.colors[i] = {.r = formats::expand_6bit(static_cast<std::uint8_t>(i % 64)),
                       .g = formats::expand_6bit(static_cast<std::uint8_t>((i / 4) % 64)),
                       .b = formats::expand_6bit(static_cast<std::uint8_t>(63 - i % 64))};
    }
    return p;
}

formats::IndexedImage image(std::uint32_t w, std::uint32_t h, std::uint8_t fill) {
    return {.width = w, .height = h, .pixels = Bytes(std::size_t{w} * h, fill)};
}

std::shared_ptr<MemoryLayer> layer(std::string id, std::map<std::string, Bytes> files) {
    return std::make_shared<MemoryLayer>(std::move(id), std::move(files));
}

void write(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

}  // namespace

TEST_CASE("VFS: the topmost layer wins, lookups ignore case, content classes filter", "[content][vfs]") {
    content::Vfs vfs;
    vfs.mount(layer("base", {{"OVER05.256", bytes_of("base")}, {"maps/MAP01/AV.DAT", bytes_of("map")}}));
    vfs.mount(layer("a", {{"pictures/x.png", bytes_of("a")}, {"maps/new/AV.DAT", bytes_of("a-map")}}));
    vfs.mount(layer("b", {{"pictures/X.png", bytes_of("b")}, {"maps/new/AV.DAT", bytes_of("b-map")}}),
              content::kCosmeticContent);

    const auto hit = vfs.find("PICTURES/x.PNG");
    REQUIRE(hit);
    CHECK(hit->layer->id() == "b");
    CHECK(hit->path == "pictures/X.png");
    const auto all = vfs.find_all("pictures/x.png");
    REQUIRE(all.size() == 2);
    CHECK(all[0].layer->id() == "b");
    CHECK(all[1].layer->id() == "a");

    // Layer b contributes only cosmetic content (D3): its map is invisible, a's map is used.
    const auto map = vfs.find("maps/new/av.dat");
    REQUIRE(map);
    CHECK(map->layer->id() == "a");
    CHECK(content::content_class_of("maps/x") == content::kGameContent);
    CHECK(content::content_class_of("Rules/x.json") == content::kGameContent);
    CHECK(content::content_class_of("pictures/x.png") == content::kCosmeticContent);
    CHECK(content::content_class_of("mapsx/y") == content::kCosmeticContent);

    const auto maps = vfs.list("maps/");
    REQUIRE(maps.size() == 2);
    CHECK(maps[0].path == "maps/MAP01/AV.DAT");
    CHECK(maps[1].layer->id() == "a");
    Bytes out;
    CHECK_FALSE(vfs.read(*hit, out));
    CHECK(out == bytes_of("b"));
    CHECK_FALSE(vfs.find("nothing"));
}

TEST_CASE("VFS: the base layer over a plain and an imported data folder", "[content][vfs]") {
    const fs::path root = oa4::test::unique_root("oa4-vfs-test");
    fs::remove_all(root);
    write(root / "plain/game/over05.256", "p");
    write(root / "plain/MAP01/AV.DAT", "m");
    const content::DataLayer plain(root / "plain");
    CHECK(plain.files() == std::vector<std::string>{"OVER05.256", "maps/MAP01/AV.DAT"});
    Bytes out;
    CHECK_FALSE(plain.read("OVER05.256", out));
    CHECK(out == bytes_of("p"));

    write(root / "import/editions/zz/files/HD/A4.FMT", "late");
    write(root / "import/editions/aa/files/A4.FMT", "early");
    write(root / "import/editions/aa/files/MAP02/MB.DAT", "mb");
    const content::DataLayer imported(root / "import");
    CHECK_FALSE(imported.read("A4.FMT", out));
    CHECK(out == bytes_of("early"));  // unknown editions: by id
    CHECK(imported.disk_path("maps/MAP02/MB.DAT").has_value());
    CHECK_THROWS_AS(content::DataLayer(root / "missing"), content::ContentError);
    fs::remove_all(root);
}

TEST_CASE("PNG reader: indexed and 1-bit round trips, unsupported files rejected", "[content][png]") {
    formats::IndexedImage img = image(5, 3, 0);
    for (std::size_t i = 0; i < img.pixels.size(); ++i) {
        img.pixels[i] = static_cast<std::uint8_t>(i * 17);
    }
    const auto png = content::decode_png(formats::encode_png_indexed(img, test_palette()), "t.png");
    CHECK(png.color_type == 3);
    CHECK(png.image.pixels == img.pixels);
    CHECK(png.palette.size() == 256);

    formats::IndexedImage bits = image(11, 2, 0);
    bits.pixels[0] = 1;
    bits.pixels[10] = 1;
    bits.pixels[12] = 1;
    const auto gray = content::decode_png(formats::encode_png_gray1(bits), "g.png");
    CHECK(gray.bit_depth == 1);
    CHECK(gray.image.pixels == bits.pixels);

    // RGBA (HD art, D6 (b)) is read as RGBA bytes; only the size is set on the indexed image.
    const Bytes rgba_bytes{1,  2,  3,  4,  250, 251, 252, 0,  9,  8,   7,   255,
                           10, 20, 30, 40, 50,  60,  70,  80, 90, 100, 110, 120};
    const auto rgba = content::decode_png(formats::encode_png_rgba(3, 2, rgba_bytes), "rgba.png");
    CHECK(rgba.true_colour());
    CHECK(rgba.rgba == rgba_bytes);
    CHECK(rgba.image.width == 3);
    CHECK(rgba.image.pixels.empty());
    Bytes broken = formats::encode_png_indexed(img, test_palette());
    broken[20] ^= 0xFFU;  // inside IHDR: CRC mismatch
    CHECK_THROWS_AS(content::decode_png(broken, "b.png"), formats::FormatError);
    CHECK_THROWS_AS(content::decode_png(bytes_of("not a png"), "n.png"), formats::FormatError);
}

TEST_CASE("WAV reader: 16-bit round trip, other formats rejected", "[content][wav]") {
    formats::PcmSound s;
    s.sample_rate = 11025;
    s.channels = 2;
    s.samples = {1, -1, 300, -300};
    const formats::PcmSound back = formats::read_wav(formats::encode_wav(s), "s.wav");
    CHECK(back.sample_rate == 11025);
    CHECK(back.channels == 2);
    CHECK(back.samples == s.samples);
    Bytes bad = formats::encode_wav(s);
    bad[20] = 3;  // format 3 = float
    CHECK_THROWS_AS(formats::read_wav(bad, "f.wav"), formats::FormatError);
    CHECK_THROWS_AS(formats::read_wav(bytes_of("RIFF"), "x.wav"), formats::FormatError);
}

TEST_CASE("Replacements: size and palette checked, a rejected file falls back to the next layer", "[content][mods]") {
    const formats::Palette pal = test_palette();
    const formats::IndexedImage original = image(8, 4, 3);
    formats::Palette wrong = pal;
    wrong.colors[7].r = static_cast<std::uint8_t>(pal.colors[7].r ^ 0x40U);
    formats::Palette by_four = pal;  // v * 4 instead of the widened value: same 6-bit colour
    for (formats::Rgb& c : by_four.colors) {
        c = {.r = static_cast<std::uint8_t>((c.r * 63 + 127) / 255 * 4),
             .g = static_cast<std::uint8_t>((c.g * 63 + 127) / 255 * 4),
             .b = static_cast<std::uint8_t>((c.b * 63 + 127) / 255 * 4)};
    }

    content::Vfs vfs;
    vfs.mount(layer("base", {{"pictures/A.256.png", formats::encode_png_indexed(image(8, 4, 1), pal)}}));
    vfs.mount(layer("low", {{"pictures/A.256.png", formats::encode_png_indexed(image(8, 4, 9), by_four)},
                            {"pictures/B.256.png", formats::encode_png_indexed(image(8, 4, 9), wrong)}}));
    vfs.mount(layer("top", {{"pictures/a.256.png", formats::encode_png_indexed(image(9, 4, 2), pal)}}));
    content::Replacements r(vfs);

    const auto a = r.picture("a.256", original, pal);
    REQUIRE(a);
    CHECK(a->source.mod == "low");  // top has the wrong size, base is no replacement
    CHECK(a->image.pixels[0] == 9);
    REQUIRE(r.rejections().size() == 1);
    CHECK(r.rejections()[0].source.mod == "top");
    CHECK(r.rejections()[0].reason.ends_with("size 9 x 4, expected 8 x 4"));  // refused at the header

    CHECK_FALSE(r.picture("B.256", original, pal));
    REQUIRE(r.rejections().size() == 2);
    CHECK(r.rejections()[1].reason.starts_with("palette entry 7 is"));
    CHECK_FALSE(r.picture("C.256", original, pal));  // nothing to replace: no rejection
    CHECK(r.rejections().size() == 2);
    CHECK(r.used() == 1);
}

TEST_CASE("Replacements: sprites, palettes, fonts and sounds", "[content][mods]") {
    const formats::Palette pal = test_palette();
    formats::Palette greys;
    for (std::size_t i = 0; i < 256; ++i) {
        greys.colors[i] = {
            .r = static_cast<std::uint8_t>(i), .g = static_cast<std::uint8_t>(i), .b = static_cast<std::uint8_t>(i)};
    }
    Bytes transparent_sprite = formats::encode_png_indexed(image(32, 2, 0), pal);
    formats::IndexedImage glyphs = image(128, 8, 0);  // 3 glyphs of 8 x 8 -> one row of 16
    glyphs.pixels[1] = 1;                             // glyph 0, row 0, x 1
    formats::PcmSound sound;
    sound.sample_rate = 8000;
    sound.channels = 1;
    sound.samples.assign(800, 100);
    formats::PcmSound fast = sound;
    fast.sample_rate = 96000;

    content::Vfs vfs;
    vfs.mount(layer("m", {{"sprites/T01.X32/3.png", transparent_sprite},
                          {"sprites/T02.X32/0.png", formats::encode_png_indexed(image(32, 3, 1), pal)},
                          {"palettes/PLT1.COL/2.png", formats::encode_png_indexed(image(16, 16, 0), greys)},
                          {"palettes/NEWS01.PAL.png", formats::encode_png_gray1(image(1, 1, 0))},
                          {"fonts/ASC08L.M08.png", formats::encode_png_gray1(glyphs)},
                          {"fonts/ASC08S.M08.png", formats::encode_png_indexed(glyphs, pal)},
                          {"sounds/BEEP.VOC.wav", formats::encode_wav(sound)},
                          {"sounds/FAST.VOC.wav", formats::encode_wav(fast)}}));
    content::Replacements r(vfs);

    const formats::Sprite sprite{.image = image(32, 2, 4), .y_offset = 0};
    CHECK(content::sprite_replacement_path(67) == "sprites/T02.X32/3.png");
    REQUIRE(r.sprite(3, sprite, pal));
    CHECK_FALSE(r.sprite(64, sprite, pal));  // 32 x 3 for a 32 x 2 slot
    CHECK(r.rejections().back().reason.ends_with("size 32 x 3, expected 32 x 2"));

    const auto p = r.palette("plt1.col", 2);
    REQUIRE(p);
    CHECK(p->palette.colors[255].r == 255);
    CHECK(p->palette.colors[4].g == formats::expand_6bit(1));  // snapped to the DAC's 6 bits
    CHECK_FALSE(r.palette("NEWS01.PAL", std::nullopt));
    CHECK(r.rejections().back().reason.find("256 palette entries") != std::string::npos);

    const formats::BitmapFont font("ASC08L.M08", formats::FontVariant::large, 8, Bytes(3 * 8, 0));
    const auto f = r.font("ASC08L.M08", font);
    REQUIRE(f);
    CHECK(f->glyph(0)[0] == 0x40);
    CHECK(f->glyph_count() == 3);
    CHECK_FALSE(r.font("ASC08S.M08", font));
    CHECK(r.rejections().back().reason == "bit depth 8; a font sheet is a 1-bit PNG");

    const auto s = r.sound("beep.voc");
    REQUIRE(s);
    CHECK(s->sound.samples.size() == 800);
    CHECK_FALSE(r.sound("FAST.VOC"));
    CHECK(r.rejections().back().reason == "96000 Hz, allowed 4000..48000");
}
