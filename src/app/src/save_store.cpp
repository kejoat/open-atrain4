#include "oa4/app/save_store.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <ctime>
#include <format>
#include <fstream>
#include <iterator>

#include "oa4/content/png_decode.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/save/json.hpp"

namespace oa4::app {
namespace fs = std::filesystem;

namespace {

constexpr int kThumbFirstRow = 6;  // the satellite map's first row (render::kSatelliteFirstRow)

fs::path sibling(const fs::path& folder, std::string_view suffix) {
    fs::path p = folder;
    if (p.has_filename()) {
        p.replace_filename(p.filename().string() + std::string(suffix));
    } else {
        p = p.parent_path();  // "SAV01/" has an empty filename
        p.replace_filename(p.filename().string() + std::string(suffix));
    }
    return p;
}

bool write_text_file(const fs::path& file, std::string_view text) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

}  // namespace

fs::path slot_path(const UserDirs& dirs, SlotId id) {
    switch (id.kind) {
        case SlotKind::autosave:
            return dirs.autosave_folder(id.index);
        case SlotKind::quick:
            return dirs.quick_folder();
        case SlotKind::player:
            break;
    }
    return dirs.slot_folder(id.index);
}

std::string slot_meta_to_json(const SlotMeta& meta) {
    save::Json j = save::Json::object();
    j.set("version", save::Json::number(1));
    j.set("label", save::Json::string(meta.label));
    j.set("map_name", save::Json::string(meta.map_name));
    j.set("company_value", save::Json::number(meta.company_value));
    j.set("saved_at", save::Json::string(meta.saved_at));
    j.set("sequence", save::Json::number(static_cast<std::int64_t>(meta.sequence)));
    return j.dump();
}

std::optional<SlotMeta> slot_meta_from_json(std::string_view text) {
    try {
        const save::Json j = save::Json::parse(text);
        if (!j.is_object()) {
            return std::nullopt;
        }
        SlotMeta m;
        const auto str = [&j](std::string_view key) {
            const save::Json* v = j.find(key);
            return v != nullptr && v->kind() == save::Json::Kind::string ? v->as_string() : std::string{};
        };
        m.label = str("label").substr(0, 20);
        m.map_name = str("map_name").substr(0, 20);
        m.saved_at = str("saved_at");
        if (const save::Json* v = j.find("company_value")) {
            m.company_value = v->as_int(0);
        }
        if (const save::Json* v = j.find("sequence")) {
            m.sequence = static_cast<std::uint64_t>(std::max<std::int64_t>(0, v->as_int(0)));
        }
        return m;
    } catch (const std::exception& e) {
        OA4_LOG_DEBUG("app", "SLOT.JSON not readable: {}", e.what());
        return std::nullopt;
    }
}

std::optional<SlotMeta> read_slot_meta(const fs::path& folder) {
    std::ifstream in(folder / std::string(kSlotMetaFile), std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (text.size() > 64 * 1024) {
        OA4_LOG_WARN("app", "{}: SLOT.JSON has {} bytes; ignored", log::path_str(folder), text.size());
        return std::nullopt;
    }
    return slot_meta_from_json(text);
}

std::string utc_timestamp() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
                       tm.tm_min, tm.tm_sec);
}

bool recover_slot(const fs::path& folder) {
    std::error_code ec;
    bool repaired = false;
    const fs::path old = sibling(folder, ".old");
    const fs::path fresh = sibling(folder, ".new");
    if (!fs::exists(folder, ec) && fs::exists(old, ec)) {
        fs::rename(old, folder, ec);
        if (ec) {
            OA4_LOG_ERROR("app", "save slot {}: cannot restore {}: {}", log::path_str(folder), log::path_str(old),
                          ec.message());
        } else {
            OA4_LOG_WARN("app", "save slot {}: an interrupted write was undone (the previous save is back)",
                         log::path_str(folder));
            repaired = true;
        }
    }
    if (fs::exists(fresh, ec)) {
        fs::remove_all(fresh, ec);
        OA4_LOG_INFO("app", "save slot {}: a leftover half-written folder was removed", log::path_str(folder));
        repaired = true;
    }
    return repaired;
}

bool write_slot_atomic(const fs::path& folder, const std::function<save::IoReport(const fs::path&)>& write,
                       const SlotMeta& meta, std::span<const std::uint8_t> thumbnail_png, std::string* error) {
    const auto fail = [&](const std::string& why) {
        OA4_LOG_ERROR("app", "save to {} failed: {}", log::path_str(folder), why);
        if (error != nullptr) {
            *error = why;
        }
        return false;
    };
    recover_slot(folder);
    const fs::path fresh = sibling(folder, ".new");
    const fs::path old = sibling(folder, ".old");
    std::error_code ec;
    fs::remove_all(fresh, ec);
    fs::remove_all(old, ec);
    fs::create_directories(fresh, ec);
    if (ec) {
        return fail(std::format("cannot create {}: {}", log::path_str(fresh), ec.message()));
    }
    const save::IoReport report = write(fresh);
    if (!report.ok()) {
        fs::remove_all(fresh, ec);
        return fail(report.summary());
    }
    if (!write_text_file(fresh / std::string(kSlotMetaFile), slot_meta_to_json(meta))) {
        fs::remove_all(fresh, ec);
        return fail("cannot write SLOT.JSON");
    }
    if (!thumbnail_png.empty()) {
        try {
            formats::write_file(fresh / std::string(kSlotThumbFile), thumbnail_png);
        } catch (const std::exception& e) {
            // A missing thumbnail is cosmetic: the save itself is complete.
            OA4_LOG_WARN("app", "save to {}: no thumbnail: {}", log::path_str(folder), e.what());
        }
    }
    const bool had_old = fs::exists(folder, ec);
    if (had_old) {
        fs::rename(folder, old, ec);
        if (ec) {
            fs::remove_all(fresh, ec);
            return fail(std::format("cannot move the old save aside: {}", ec.message()));
        }
    }
    fs::rename(fresh, folder, ec);
    if (ec) {
        const std::string why = std::format("cannot put the new save in place: {}", ec.message());
        std::error_code undo;
        if (had_old) {
            fs::rename(old, folder, undo);  // the previous save stays
        }
        fs::remove_all(fresh, undo);
        return fail(why);
    }
    fs::remove_all(old, ec);
    OA4_LOG_INFO("app", "save written atomically to {}", log::path_str(folder));
    return true;
}

AutosaveTarget next_autosave(const UserDirs& dirs) {
    AutosaveTarget target;
    std::uint64_t newest = 0;
    std::uint64_t oldest = UINT64_MAX;
    bool found_empty = false;
    for (unsigned n = 1; n <= kAutosaveSlots; ++n) {
        const fs::path folder = dirs.autosave_folder(n);
        recover_slot(folder);
        std::error_code ec;
        const bool used = fs::exists(folder / "AV.DAT", ec);
        const std::uint64_t seq = used ? read_slot_meta(folder).value_or(SlotMeta{}).sequence : 0;
        newest = std::max(newest, seq);
        if (!used && !found_empty) {
            target.index = n;
            found_empty = true;
        } else if (used && !found_empty && seq < oldest) {
            oldest = seq;
            target.index = n;
        }
    }
    target.sequence = newest + 1;
    return target;
}

bool autosave_due(AutosaveMode mode, unsigned month) noexcept {
    switch (mode) {
        case AutosaveMode::monthly:
            return true;
        case AutosaveMode::quarterly:
            return month == 1 || month == 4 || month == 7 || month == 10;
        case AutosaveMode::off:
            break;
    }
    return false;
}

std::vector<std::uint8_t> make_thumbnail_png(const std::function<std::uint8_t(int x, int y)>& colour_of,
                                             const formats::Palette& palette) {
    std::vector<std::uint8_t> rgba;
    rgba.reserve(std::size_t{kThumbWidth} * kThumbHeight * 4);
    for (std::uint32_t y = 0; y < kThumbHeight; ++y) {
        for (std::uint32_t x = 0; x < kThumbWidth; ++x) {
            const formats::Rgb c =
                palette.colors[colour_of(static_cast<int>(2 * x), kThumbFirstRow + static_cast<int>(2 * y))];
            rgba.insert(rgba.end(), {c.r, c.g, c.b, std::uint8_t{255}});
        }
    }
    return formats::encode_png_rgba(kThumbWidth, kThumbHeight, rgba);
}

ThumbRgb read_thumbnail(const fs::path& folder, std::uint32_t w, std::uint32_t h) {
    ThumbRgb out;
    std::ifstream in(folder / std::string(kSlotThumbFile), std::ios::binary);
    if (!in || w == 0 || h == 0) {
        return out;
    }
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    try {
        const content::DecodedPng png = content::decode_png(
            bytes, log::path_str(folder / std::string(kSlotThumbFile)),
            {.width = kThumbWidth, .height = kThumbHeight, .max_pixels = std::uint64_t{kThumbWidth} * kThumbHeight});
        if (!png.true_colour() || png.rgba.size() != std::size_t{kThumbWidth} * kThumbHeight * 4) {
            OA4_LOG_DEBUG("app", "{}: thumbnail is not a true-colour {}x{} picture; ignored", log::path_str(folder),
                          kThumbWidth, kThumbHeight);
            return out;
        }
        out.width = w;
        out.height = h;
        out.rgb.reserve(std::size_t{w} * h * 3);
        for (std::uint32_t y = 0; y < h; ++y) {
            for (std::uint32_t x = 0; x < w; ++x) {
                const std::size_t sx = std::size_t{x} * kThumbWidth / w;
                const std::size_t sy = std::size_t{y} * kThumbHeight / h;
                const std::size_t i = (sy * kThumbWidth + sx) * 4;
                out.rgb.insert(out.rgb.end(), {png.rgba[i], png.rgba[i + 1], png.rgba[i + 2]});
            }
        }
    } catch (const std::exception& e) {
        OA4_LOG_DEBUG("app", "{}: thumbnail not readable: {}", log::path_str(folder), e.what());
        out = {};
    }
    return out;
}

ThumbRgb read_map_thumbnail(const fs::path& folder, std::uint32_t w, std::uint32_t h) {
    constexpr std::uint32_t kSrc = 256;
    ThumbRgb out;
    const fs::path file = folder / std::string(kSlotThumbFile);
    std::ifstream in(file, std::ios::binary);
    if (!in || w == 0 || h == 0 || w > kSrc || h > kSrc) {
        return out;
    }
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    try {
        const content::DecodedPng png = content::decode_png(
            bytes, log::path_str(file), {.width = kSrc, .height = kSrc, .max_pixels = std::uint64_t{kSrc} * kSrc});
        if (!png.true_colour() || png.rgba.size() != std::size_t{kSrc} * kSrc * 4) {
            OA4_LOG_DEBUG("app", "{}: map thumbnail is not a true-colour {}x{} picture; ignored", log::path_str(folder),
                          kSrc, kSrc);
            return out;
        }
        out.width = w;
        out.height = h;
        out.rgb.reserve(std::size_t{w} * h * 3);
        for (std::uint32_t y = 0; y < h; ++y) {
            for (std::uint32_t x = 0; x < w; ++x) {
                const std::uint32_t x0 = x * kSrc / w, x1 = std::max(x0 + 1, (x + 1) * kSrc / w);
                const std::uint32_t y0 = y * kSrc / h, y1 = std::max(y0 + 1, (y + 1) * kSrc / h);
                std::array<std::uint64_t, 3> sum{};
                for (std::uint32_t sy = y0; sy < y1; ++sy) {
                    for (std::uint32_t sx = x0; sx < x1; ++sx) {
                        const std::size_t i = (std::size_t{sy} * kSrc + sx) * 4;
                        for (std::size_t c = 0; c < 3; ++c) {
                            sum[c] += png.rgba[i + c];
                        }
                    }
                }
                const std::uint64_t n = std::uint64_t{x1 - x0} * (y1 - y0);
                for (const std::uint64_t v : sum) {
                    out.rgb.push_back(static_cast<std::uint8_t>(v / n));
                }
            }
        }
    } catch (const std::exception& e) {
        OA4_LOG_DEBUG("app", "{}: map thumbnail not readable: {}", log::path_str(folder), e.what());
        out = {};
    }
    return out;
}

std::string local_timestamp(std::string_view utc) {
    // "YYYY-MM-DDThh:mm:ssZ": fixed columns.
    if (utc.size() != 20 || utc[4] != '-' || utc[7] != '-' || utc[10] != 'T' || utc[13] != ':' || utc[16] != ':' ||
        utc[19] != 'Z') {
        return {};
    }
    const auto num = [&](std::size_t at, std::size_t len) {
        int v = -1;
        const auto r = std::from_chars(utc.data() + at, utc.data() + at + len, v);
        return r.ec == std::errc{} && r.ptr == utc.data() + at + len ? v : -1;
    };
    const int y = num(0, 4), mo = num(5, 2), d = num(8, 2), h = num(11, 2), mi = num(14, 2), sec = num(17, 2);
    if (std::min({y, mo, d, h, mi, sec}) < 0 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || sec > 60) {
        return {};
    }
    const std::chrono::sys_days day = std::chrono::year{y} / mo / d;
    const auto t = static_cast<std::time_t>(
        std::chrono::duration_cast<std::chrono::seconds>(day.time_since_epoch()).count() + h * 3600 + mi * 60 + sec);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &t) != 0) {
        return {};
    }
#else
    if (localtime_r(&t, &local) == nullptr) {
        return {};
    }
#endif
    return std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                       local.tm_hour, local.tm_min, local.tm_sec);
}

std::string compact_money(std::int64_t units) {
    const double dm = static_cast<double>(units) * 10.0;
    const double a = dm < 0 ? -dm : dm;
    if (a < 10'000.0) {
        return std::format("{}", static_cast<std::int64_t>(dm));
    }
    if (a < 1'000'000.0) {
        return std::format("{}K", static_cast<std::int64_t>(dm / 1000.0));
    }
    if (a < 1'000'000'000.0) {
        return std::format("{:.1f}M", dm / 1e6);
    }
    return std::format("{:.1f}B", dm / 1e9);
}

}  // namespace oa4::app
