#include "template.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "oa4/core/log.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::editor::detail {
namespace {

namespace tr = sim::transport;

constexpr std::uint8_t kSoil = 0x36;    // maps.md "Sprite selection": soil under normal ground
constexpr std::uint8_t kGround = 0x00;  // grass ground sprite (maps.md "Satellite map": grass ids 0..2)
constexpr int kGroundLevel = 3;

// AV offsets of saves.md 4.2 used by the template.
constexpr std::size_t kAvYear = 0x0006;
constexpr std::size_t kAvMonth = 0x0008;
constexpr std::size_t kAvDay = 0x000A;
constexpr std::size_t kAvWindows = 0x003E;  // x0, x1, y0, y1
constexpr std::size_t kAvDeepest = 0x005C;  // windows 0, 1
constexpr std::size_t kAvGeometry = 0x0064;
constexpr std::size_t kAvSubsBegin = 0x0194;  // counters, last year, cells (saves.md 4.2 "Subsidiaries")
constexpr std::size_t kAvSubsEnd = 0x0994 + 2 * 512;
constexpr std::size_t kAvCategoryCounts = 0x0E14;
constexpr std::size_t kCategories = 21;
constexpr std::size_t kAvRefIndex = 0x0EA6;
constexpr std::size_t kAvEconomyIndex = 0x12A6;

// (AV offset, value) as in all 12 CD maps, or in most of them where they differ (saves.md 4.2): economy phase, palette
// bank, zoom of both windows, the camera limits of map_camera_clamp, the scheduled date 1 April year 1, purchase dialog
// and other UI words, bank and stock-order words. Layout defaults, not map content.
struct AvDefault {
    std::size_t off;
    std::uint16_t value;
};
constexpr std::array<AvDefault, 27> kAvMapDefaults{{
    {0x0012, 1},     {0x003A, 3},     {0x0054, 1},  {0x0056, 1},   {0x00A0, 32},  {0x00A2, 32},
    {0x00A4, 480},   {0x00A6, 592},   {0x00A8, 16}, {0x00AA, 448}, {0x00AC, 18},  {0x00AE, 54},
    {0x00B8, 1},     {0x00BA, 4},     {0x00BC, 1},  {0x0134, 1},   {0x013C, 30},  {0x0140, 1},
    {0x014A, 30},    {0x015A, 30},    {0x016A, 1},  {0x0170, 6},   {0x0172, 1},   {0x129C, 10000},
    {0x12E4, 65535}, {0x1314, 1},     {0x1318, 1},
}};

void put16(std::vector<std::uint8_t>& av, std::size_t off, std::uint16_t v) {
    av[off] = static_cast<std::uint8_t>(v & 0xFFU);
    av[off + 1] = static_cast<std::uint8_t>(v >> 8U);
}

std::vector<std::uint8_t> u16_le(const std::vector<std::uint16_t>& words) {
    std::vector<std::uint8_t> out(words.size() * 2);
    for (std::size_t i = 0; i < words.size(); ++i) {
        out[2 * i] = static_cast<std::uint8_t>(words[i] & 0xFFU);
        out[2 * i + 1] = static_cast<std::uint8_t>(words[i] >> 8U);
    }
    return out;
}

}  // namespace

void blank_layers(tr::MapLayers& map) {
    map = tr::MapLayers{};  // MH 12 everywhere, DB/DR rows 0xFF, MR/MA 0
    for (int lv = 0; lv < kGroundLevel; ++lv) {
        map.db[tr::kDbLevels + static_cast<std::size_t>(lv)] = kSoil;
    }
    map.db[tr::kDbLevels + kGroundLevel] = kGround;
    std::ranges::fill(map.mb, std::uint8_t{1});
    map.recount();
}

void write_blank_map(save::SaveSet& set) {
    using save::SaveFile;
    tr::MapLayers map;
    blank_layers(map);
    set.file(SaveFile::mb) = map.mb;
    set.file(SaveFile::mr) = u16_le(map.mr);
    set.file(SaveFile::mh) = map.mh;
    set.file(SaveFile::ma) = map.ma;
    set.file(SaveFile::dc) = u16_le(map.dc);
    set.file(SaveFile::db) = map.db;
    set.file(SaveFile::dr) = map.dr;
    for (const SaveFile f : {SaveFile::ap, SaveFile::pb, SaveFile::as, SaveFile::sb, SaveFile::at}) {
        std::ranges::fill(set.file(f), std::uint8_t{0});
    }
}

std::vector<std::uint8_t> blank_av(unsigned profile, std::string_view name) {
    std::vector<std::uint8_t> av(save::kAvSize, 0);
    put16(av, save::av::scenario, static_cast<std::uint16_t>(profile));
    put16(av, kAvYear, 1);
    put16(av, kAvMonth, 4);
    put16(av, kAvDay, 1);
    // Top-left cells of the two map windows: the centre of the 128 x 128 map.
    for (std::size_t w = 0; w < 4; ++w) {
        put16(av, kAvWindows + 2 * w, 56);
    }
    put16(av, kAvDeepest, 15);
    put16(av, kAvDeepest + 2, 15);
    // The shipped maps' defaults (DOSBox acceptance M9.13): with 0 the original stops
    // with "R6003 integer divide by 0" (zoom, map_camera_clamp 1e19:0248), draws no top bar (camera limits) or starts
    // with the wrong palette bank and a crisis news (economy phase).
    for (const AvDefault& d : kAvMapDefaults) {
        put16(av, d.off, d.value);
    }
    // Window/view geometry as documented for Berlin (saves.md 4.2: 640, 352, 1, 0, 3, 1, 3, 1).
    constexpr std::array<std::uint16_t, 8> kGeometry{640, 352, 1, 0, 3, 1, 3, 1};
    for (std::size_t i = 0; i < kGeometry.size(); ++i) {
        put16(av, kAvGeometry + 2 * i, kGeometry[i]);
    }
    put16(av, kAvRefIndex, 100);
    put16(av, kAvEconomyIndex, 100);
    write_av_name(av, name);
    // The check value of saves.md 4.5, so the template passes F-AV-CHECK.
    const std::int16_t check = save::av_check_value(save::decode_av(av));
    put16(av, save::av::check_value, static_cast<std::uint16_t>(check));
    return av;
}

void clear_av_content(std::vector<std::uint8_t>& av) {
    std::fill(av.begin() + static_cast<std::ptrdiff_t>(kAvSubsBegin),
              av.begin() + static_cast<std::ptrdiff_t>(kAvSubsEnd), std::uint8_t{0});
    for (std::size_t c = 0; c < kCategories; ++c) {
        put16(av, kAvCategoryCounts + 2 * c, 0);
    }
}

void write_av_name(std::span<std::uint8_t> av, std::string_view name) {
    for (std::size_t i = 0; i < save::av::name_size; ++i) {
        av[save::av::name + i] = i < name.size() ? static_cast<std::uint8_t>(name[i]) : std::uint8_t{' '};
    }
}

}  // namespace oa4::editor::detail
