// The `I` map pictures of the tool windows against captures of the original (local only, never committed):
// A4_TEST_GAME_DIR = the game folder (A4.FMT, TILE.DAT, T01..T08.X32, MT.X32, TV.DAT and the unpatched _.EXE or the
// a4patch backup _.EXE.orig), A4_TEST_UI_CAPTURES = the folder of the tool window captures (640 x 480 PNG,
// NN_name.png). The palettes of the captures are not needed: inside every picture box each palette index of the
// remake's picture must always meet the same capture colour (pixel for pixel; a shifted or wrong sprite breaks it).
#include <zlib.h>

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/ui/fmt_window.hpp"
#include "oa4/ui/tile_picture.hpp"
#include "oa4/world/exe_tables.hpp"

namespace fs = std::filesystem;
using oa4::render::Framebuffer8;
using oa4::render::Rect;

namespace {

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

std::uint32_t be32(std::span<const std::uint8_t> b, std::size_t at) {
    return (std::uint32_t{b[at]} << 24U) | (std::uint32_t{b[at + 1]} << 16U) | (std::uint32_t{b[at + 2]} << 8U) |
           std::uint32_t{b[at + 3]};
}

// 8-bit RGB / RGBA PNG (the DOSBox captures), not interlaced; pixels as 0xRRGGBB.
struct Capture {
    int w = 0;
    int h = 0;
    std::vector<std::uint32_t> rgb;
    [[nodiscard]] std::uint32_t at(int x, int y) const {
        return rgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)];
    }
};

std::optional<Capture> read_capture(const fs::path& path) {
    const oa4::formats::FileSource src(path);
    const std::vector<std::uint8_t> bytes = src.read_vector(0, static_cast<std::size_t>(src.size()));
    std::vector<std::uint8_t> idat;
    Capture c;
    int channels = 0;
    for (std::size_t at = 8; at + 12 <= bytes.size();) {
        const std::uint32_t len = be32(bytes, at);
        const std::string type(bytes.begin() + static_cast<std::ptrdiff_t>(at + 4),
                               bytes.begin() + static_cast<std::ptrdiff_t>(at + 8));
        const std::span<const std::uint8_t> data(bytes.data() + at + 8, len);
        if (type == "IHDR") {
            c.w = static_cast<int>(be32(data, 0));
            c.h = static_cast<int>(be32(data, 4));
            if (data[8] != 8 || data[12] != 0 || (data[9] != 2 && data[9] != 6)) {
                return std::nullopt;
            }
            channels = data[9] == 6 ? 4 : 3;
        } else if (type == "IDAT") {
            idat.insert(idat.end(), data.begin(), data.end());
        }
        at += 12 + len;
    }
    const std::size_t stride = static_cast<std::size_t>(c.w) * static_cast<std::size_t>(channels);
    std::vector<std::uint8_t> raw((stride + 1) * static_cast<std::size_t>(c.h));
    auto out_len = static_cast<uLongf>(raw.size());
    if (channels == 0 || uncompress(raw.data(), &out_len, idat.data(), static_cast<uLong>(idat.size())) != Z_OK) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> prev(stride, 0);
    std::vector<std::uint8_t> line(stride);
    const auto bpp = static_cast<std::size_t>(channels);
    c.rgb.resize(static_cast<std::size_t>(c.w) * static_cast<std::size_t>(c.h));
    for (int y = 0; y < c.h; ++y) {
        const std::uint8_t* row = raw.data() + static_cast<std::size_t>(y) * (stride + 1);
        const std::uint8_t filter = row[0];
        for (std::size_t i = 0; i < stride; ++i) {
            const int a = i >= bpp ? line[i - bpp] : 0;
            const int b = prev[i];
            const int cc = i >= bpp ? prev[i - bpp] : 0;
            int pred = 0;
            switch (filter) {
                case 1:
                    pred = a;
                    break;
                case 2:
                    pred = b;
                    break;
                case 3:
                    pred = (a + b) / 2;
                    break;
                case 4: {
                    const int p = a + b - cc;
                    const int pa = std::abs(p - a);
                    const int pb = std::abs(p - b);
                    const int pc = std::abs(p - cc);
                    pred = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : cc);
                    break;
                }
                default:
                    break;
            }
            line[i] = static_cast<std::uint8_t>(row[1 + i] + pred);
        }
        for (int x = 0; x < c.w; ++x) {
            const std::size_t p = static_cast<std::size_t>(x) * bpp;
            c.rgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(c.w) + static_cast<std::size_t>(x)] =
                (std::uint32_t{line[p]} << 16U) | (std::uint32_t{line[p + 1]} << 8U) | line[p + 2];
        }
        prev = line;
    }
    return c;
}

// Pixels of `box` where the index -> colour relation breaks (0 = consistent). `swap`: the selected picture, whose
// grey 0x0B the window hook turned green 0xCB (ui.md 16.3).
int conflicts(const Framebuffer8& fb, const Capture& cap, Rect box, bool swap, std::string& first) {
    std::map<std::uint8_t, std::uint32_t> seen;
    int bad = 0;
    for (int y = box.y; y < box.y + box.h; ++y) {
        for (int x = box.x; x < box.x + box.w; ++x) {
            std::uint8_t i = fb.at({x, y});
            if (swap && i == 0x0B) {
                i = 0xCB;
            }
            const auto [it, added] = seen.emplace(i, cap.at(x, y));
            if (!added && it->second != cap.at(x, y)) {
                if (bad++ == 0) {
                    first = "pixel (" + std::to_string(x) + ", " + std::to_string(y) + ") index " + std::to_string(i);
                }
            }
        }
    }
    return bad;
}

struct Case {
    const char* file;
    std::uint32_t window;
};

}  // namespace

TEST_CASE("real tool window pictures against captures (A4_TEST_GAME_DIR, A4_TEST_UI_CAPTURES)", "[ui][picture][real]") {
    const std::string game = env("A4_TEST_GAME_DIR");
    const std::string captures = env("A4_TEST_UI_CAPTURES");
    if (game.empty() || captures.empty()) {
        SKIP("A4_TEST_GAME_DIR or A4_TEST_UI_CAPTURES not set");
    }
    const fs::path dir(game);
    const fs::path exe = fs::exists(dir / "_.EXE.orig") ? dir / "_.EXE.orig" : dir / "_.EXE";
    const oa4::world::GameTables tables = oa4::world::read_exe_tables(oa4::formats::FileSource(exe));
    const oa4::render::MapGraphics graphics = oa4::render::MapGraphics::load(dir);
    oa4::render::MapRenderer renderer(graphics, tables);
    oa4::ui::TilePictures pictures([&](Framebuffer8& fb, std::uint16_t id, oa4::render::Point at, int frame,
                                       Rect clip) { renderer.draw_sprite(fb, id, at, frame, clip); });
    const oa4::formats::A4Fmt fmt = oa4::formats::read_a4fmt(oa4::formats::FileSource(dir / "A4.FMT"));
    const oa4::ui::FmtRenderer windows(fmt, {}, &pictures);

    static constexpr std::array<Case, 19> kCases{{
        {"01_schienenbau_hover.png", 30},   {"04_bahnhof.png", 33},
        {"06_strassenbau.png", 35},         {"09_haltestelle.png", 38},
        {"10_projekt_tunnel.png", 50},      {"11_projekt_bruecke.png", 51},
        {"12_projekt_flughafen.png", 52},   {"13_projekt_hafen.png", 53},
        {"14_projekt_s_bahn.png", 54},      {"17_bauen_fabrik.png", 40},
        {"18_bauen_vergnuegungen.png", 41}, {"19_bauen_gaststaetten.png", 42},
        {"20_bauen_geschaefte.png", 43},    {"21_bauen_freizeit.png", 44},
        {"22_bauen_diverses.png", 45},      {"23_bauen_kultur.png", 46},
        {"24_bauen_wohnbau.png", 47},       {"25_bauen_buerohaeuser.png", 48},
        {"26_bauen_grundstueck.png", 49},
    }};
    int boxes = 0;
    for (const Case& c : kCases) {
        const fs::path file = fs::path(captures) / c.file;
        if (!fs::exists(file)) {
            WARN("capture missing: " << file.string());
            continue;
        }
        const std::optional<Capture> cap = read_capture(file);
        REQUIRE(cap);
        REQUIRE(cap->w == 640);
        Framebuffer8 fb({640, 480}, 0);
        oa4::ui::Canvas canvas(fb);
        (void)windows.draw(canvas, c.window, 16, 16);
        std::vector<Rect> drawn;
        for (const oa4::formats::FmtRecord& r : fmt.window(c.window).records) {
            if (r.type == 'I' && r.numbers.size() >= 7) {
                drawn.push_back({16 + r.numbers[0], 16 + r.numbers[1], r.numbers[2], r.numbers[3]});
            }
        }
        if (c.window == 48) {  // the office rows of group MITTEL (2282:361e)
            const auto& win = tables.picture_windows;
            const auto word = [&](std::uint32_t ds) { return oa4::world::dgroup_i16(win, ds).value_or(0); };
            for (int row = 0; row < 5; ++row) {
                const auto b = static_cast<std::uint32_t>(0x3E78 + 8 * row);
                const auto s = static_cast<std::uint32_t>(0x3EA0 + 4 * row);
                const auto cells = oa4::ui::builtin_picture_cells(60 + row, [&](std::size_t i) {
                    return oa4::world::dgroup_u8(win, 0x0215 + static_cast<std::uint32_t>(i)).value_or(0);
                });
                const Rect box{16 + word(b), 16 + word(b + 2), word(b + 4), word(b + 6)};
                pictures.draw(canvas, &drawn, oa4::ui::kGridPictureBase + 60 + row, word(s), word(s + 2), cells, box);
                pictures.clear();  // the key is reused per row
                drawn.push_back(box);
            }
        }
        for (const Rect& box : drawn) {
            std::string first;
            const int plain = conflicts(fb, *cap, box, false, first);
            std::string first_swapped;
            const int swapped = plain == 0 ? 0 : conflicts(fb, *cap, box, true, first_swapped);
            INFO(c.file << " window " << c.window << " box " << box.x << "," << box.y << " " << box.w << "x" << box.h
                        << ": " << plain << " conflicts (" << first << "), selected: " << swapped << " ("
                        << first_swapped << ")");
            CHECK((plain == 0 || swapped == 0));
            ++boxes;
            if (const std::string dump = env("A4_TEST_PICTURE_DUMP"); !dump.empty() && plain != 0 && swapped != 0) {
                // Side by side: the capture, the remake through the capture's most frequent colour per index.
                std::map<std::uint8_t, std::map<std::uint32_t, int>> votes;
                for (int y = box.y; y < box.y + box.h; ++y) {
                    for (int x = box.x; x < box.x + box.w; ++x) {
                        ++votes[fb.at({x, y})][cap->at(x, y)];
                    }
                }
                std::vector<std::uint8_t> rgba(static_cast<std::size_t>(box.w * 2 * box.h * 4));
                for (int y = 0; y < box.h; ++y) {
                    for (int x = 0; x < box.w; ++x) {
                        const std::uint32_t a = cap->at(box.x + x, box.y + y);
                        const auto& v = votes[fb.at({box.x + x, box.y + y})];
                        std::uint32_t b = 0;
                        int best = -1;
                        for (const auto& [col, n] : v) {
                            if (n > best) {
                                best = n;
                                b = col;
                            }
                        }
                        for (int side = 0; side < 2; ++side) {
                            const std::uint32_t col = side == 0 ? a : b;
                            const auto o = static_cast<std::size_t>(((y * box.w * 2) + side * box.w + x) * 4);
                            rgba[o] = static_cast<std::uint8_t>(col >> 16U);
                            rgba[o + 1] = static_cast<std::uint8_t>(col >> 8U);
                            rgba[o + 2] = static_cast<std::uint8_t>(col);
                            rgba[o + 3] = 255;
                        }
                    }
                }
                oa4::formats::write_png_rgba(
                    fs::path(dump) / (std::to_string(c.window) + "_" + std::to_string(box.y) + ".png"),
                    static_cast<std::uint32_t>(box.w * 2), static_cast<std::uint32_t>(box.h), rgba);
            }
        }
    }
    CHECK(boxes > 0);
}
