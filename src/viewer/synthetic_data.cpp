#include "synthetic_data.hpp"

#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/formats/wav.hpp"

namespace oa4::viewer {

namespace {

using Bytes = std::vector<std::uint8_t>;

void write(const std::filesystem::path& path, const Bytes& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!out) {
        throw std::runtime_error("cannot write " + path.string());
    }
}

void put16(Bytes& b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8U);
}

Bytes picture_256() {
    constexpr std::uint16_t kW = 64;
    constexpr std::uint16_t kH = 32;
    Bytes b(32 + static_cast<std::size_t>(kW) * kH);
    const std::string name = "TEST    .256";
    std::copy(name.begin(), name.end(), b.begin());
    put16(b, 0x18, 1);
    put16(b, 0x1A, kH);
    put16(b, 0x1C, kW);
    for (std::size_t y = 0; y < kH; ++y) {
        for (std::size_t x = 0; x < kW; ++x) {
            b[32 + y * kW + x] = static_cast<std::uint8_t>(x * 4 + y);
        }
    }
    return b;
}

Bytes palette_col() {
    Bytes b(6144);
    for (std::size_t i = 0; i < b.size(); ++i) {
        b[i] = static_cast<std::uint8_t>((i / 3 + (i % 3) * 20) % 64);
    }
    return b;
}

Bytes tile_dat() {
    Bytes b(4096);
    for (std::size_t id = 0; id < 4; ++id) {
        put16(b, id * 4, static_cast<std::uint16_t>(id * 32 * 8));  // offset low word; sprites are 8 rows apart
        put16(b, 0x800 + id * 2, static_cast<std::uint16_t>(id));
        put16(b, 0xC00 + id * 2, 8);
    }
    return b;
}

Bytes sheet() {
    Bytes b(4 * 32 * 8);
    for (std::size_t i = 0; i < b.size(); ++i) {
        b[i] = static_cast<std::uint8_t>((i / 256) * 40 + (i % 32 < 16 ? 0 : 9) + 1);
    }
    return b;
}

Bytes font(std::size_t bytes, bool pairs) {
    Bytes b(bytes);
    for (std::size_t i = 0; i < b.size(); ++i) {
        b[i] = pairs ? static_cast<std::uint8_t>(0x18 + (i & 0x7E)) : static_cast<std::uint8_t>(0x3C ^ (i * 5));
    }
    return b;
}

Bytes text(const std::string& s) {
    return Bytes(s.begin(), s.end());
}

Bytes messages(std::size_t record_size, const std::vector<std::string>& records) {
    Bytes b;
    for (const std::string& r : records) {
        Bytes rec(record_size, ' ');
        std::copy(r.begin(), r.end(), rec.begin());
        rec[r.size()] = 0;
        rec[record_size - 2] = '\r';
        rec[record_size - 1] = '\n';
        b.insert(b.end(), rec.begin(), rec.end());
    }
    b.push_back(0x1A);
    return b;
}

Bytes voc() {
    Bytes b = text("Creative Voice File");
    b.insert(b.end(), {0x1A, 0x1A, 0x00, 0x0A, 0x01, 0x29, 0x11});
    constexpr std::size_t kSamples = 2000;
    const std::size_t payload = 2 + kSamples;
    b.insert(b.end(), {1, static_cast<std::uint8_t>(payload), static_cast<std::uint8_t>(payload >> 8U), 0, 156, 0});
    for (std::size_t i = 0; i < kSamples; ++i) {
        b.push_back(static_cast<std::uint8_t>(128 + ((i / 12) % 2 == 0 ? 60 : -60)));
    }
    b.push_back(0);
    return b;
}

}  // namespace

void write_synthetic_data(const std::filesystem::path& folder) {
    OA4_LOG_SCOPE("write_synthetic_data", "folder={}", folder.string());
    std::filesystem::create_directories(folder);
    write(folder / "TEST.256", picture_256());
    write(folder / "PLT1.COL", palette_col());
    write(folder / "TILE.DAT", tile_dat());
    write(folder / "T01.X32", sheet());
    write(folder / "ASC16L.M16", font(2048, true));
    write(folder / "ASC16S.M16", font(2048, true));
    write(folder / "ASC08L.M08", font(544, false));
    write(folder / "ASC08S.M08", font(544, false));
    write(folder / "A4.FMT", text("@000,200,100,\r\nD,008,009,184,013, TITLE,\r\nB,008,026,048,041, OK,\r\n"
                                  "6,024,060, HELLO,\r\nL,001,001,198,098,015,000,\r\nP,010,020,005,\r\n\r\n"
                                  "@001,000,000,\r\n\r\n"));
    write(folder / "DIALH.TXT", messages(82, {"11FIRST MESSAGE", "00SECOND MESSAGE"}));
    write(folder / "PNAME.TXT", messages(36, {"00SPEAKER:", "01ANOTHER:"}));
    write(folder / "BEEP.VOC", voc());
    OA4_LOG_INFO("viewer", "synthetic data written to {}", folder.string());
}

void write_synthetic_mod(const std::filesystem::path& folder) {
    OA4_LOG_SCOPE("write_synthetic_mod", "folder={}", folder.string());
    namespace fs = std::filesystem;
    using formats::IndexedImage;
    const formats::ColBanks banks = formats::read_col(formats::MemorySource("PLT1.COL", palette_col()));
    const formats::Palette& map_palette = banks.bank(3);  // the viewer's default for TEST.256 and the sprites
    for (const char* sub : {"pictures", "palettes/PLT1.COL", "sprites/T01.X32", "fonts", "sounds", "texts"}) {
        fs::create_directories(folder / sub);
    }
    write(folder / "mod.json", text(R"({"manifest":1,"id":"synthetic_art","name":"Synthetic art","version":"1.0.0",)"
                                    R"("authors":["OpenA4 tests"],"license":"CC0-1.0","game":"*"})"));

    IndexedImage picture{.width = 64, .height = 32, .pixels = Bytes(64 * 32)};
    for (std::size_t i = 0; i < picture.pixels.size(); ++i) {
        picture.pixels[i] = ((i % 64) / 8 + (i / 64) / 8) % 2 == 0 ? 10 : 200;  // checkerboard
    }
    write(folder / "pictures/TEST.256.png", formats::encode_png_indexed(picture, map_palette));

    formats::Palette greys;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        greys.colors[i] = {.r = v, .g = v, .b = v};
    }
    IndexedImage swatch{.width = 16, .height = 16, .pixels = Bytes(256)};
    for (std::size_t i = 0; i < swatch.pixels.size(); ++i) {
        swatch.pixels[i] = static_cast<std::uint8_t>(i);
    }
    write(folder / "palettes/PLT1.COL/0.png", formats::encode_png_indexed(swatch, greys));

    IndexedImage sprite{.width = 32, .height = 8, .pixels = Bytes(32 * 8, 0)};
    for (std::size_t y = 2; y < 6; ++y) {
        for (std::size_t x = 8; x < 24; ++x) {
            sprite.pixels[y * 32 + x] = 5;
        }
    }
    write(folder / "sprites/T01.X32/0.png", formats::encode_png_indexed(sprite, map_palette));
    const IndexedImage wrong{.width = 32, .height = 6, .pixels = Bytes(32 * 6, 5)};
    write(folder / "sprites/T01.X32/1.png", formats::encode_png_indexed(wrong, map_palette));

    // HD art (D6 (b)): sprite 0 and TEST.256 at 2x in true colour (gradients), sprite 0 at 3x with a wrong height.
    const auto gradient = [](std::uint32_t w, std::uint32_t h, bool holes) {
        Bytes px;
        for (std::uint32_t y = 0; y < h; ++y) {
            for (std::uint32_t x = 0; x < w; ++x) {
                const bool clear = holes && (x < w / 4 || x >= w * 3 / 4 || y < h / 4 || y >= h * 3 / 4);
                px.insert(px.end(), {static_cast<std::uint8_t>(x * 255 / w), static_cast<std::uint8_t>(y * 255 / h),
                                     160, static_cast<std::uint8_t>(clear ? 0 : 255)});
            }
        }
        return formats::encode_png_rgba(w, h, px);
    };
    fs::create_directories(folder / "hd/2x/sprites/T01.X32");
    fs::create_directories(folder / "hd/3x/sprites/T01.X32");
    fs::create_directories(folder / "hd/2x/pictures");
    write(folder / "hd/2x/sprites/T01.X32/0.png", gradient(64, 16, true));
    write(folder / "hd/3x/sprites/T01.X32/0.png", gradient(96, 21, true));  // 3 x 8 = 24 rows expected
    write(folder / "hd/2x/pictures/TEST.256.png", gradient(128, 64, false));

    // ASC08L.M08: 544 bytes = 68 glyphs of 8 rows -> 5 rows of 16 glyphs.
    IndexedImage font{.width = 128, .height = 40, .pixels = Bytes(128 * 40, 0)};
    for (std::size_t y = 0; y < font.height; ++y) {
        for (std::size_t x = 0; x < font.width; ++x) {
            const std::size_t gx = x % 8;
            const std::size_t gy = y % 8;
            font.pixels[y * font.width + x] = (gx == 1 || gx == 6 || gy == 1 || gy == 6) ? 1 : 0;  // boxes
        }
    }
    write(folder / "fonts/ASC08L.M08.png", formats::encode_png_gray1(font));

    formats::PcmSound sound;
    sound.sample_rate = 8000;
    sound.channels = 1;
    for (std::size_t i = 0; i < 1600; ++i) {
        sound.samples.push_back(static_cast<std::int16_t>((i / 10) % 2 == 0 ? 8000 : -8000));
    }
    write(folder / "sounds/BEEP.VOC.wav", formats::encode_wav(sound));

    write(folder / "texts/en.json",
          text(R"({"fmt":{"0/0":" MOD TITLE"},"messages":{"DIALH.TXT/0":"MOD MESSAGE"},"mod":{"hello":"HELLO"}})"));
    OA4_LOG_INFO("viewer", "synthetic mod written to {}", folder.string());
}

}  // namespace oa4::viewer
