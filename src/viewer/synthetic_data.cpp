#include "synthetic_data.hpp"

#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "oa4/core/log.hpp"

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

}  // namespace oa4::viewer
