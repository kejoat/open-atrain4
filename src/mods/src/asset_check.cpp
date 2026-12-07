#include "oa4/mods/asset_check.hpp"

#include <exception>
#include <format>
#include <optional>
#include <string_view>

#include "oa4/content/edition.hpp"
#include "oa4/content/sound_file.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/mods/json_value.hpp"

namespace oa4::mods {

namespace {

constexpr std::size_t kMaxMetricsBytes = 64 * 1024;
constexpr int kFirstTrack = 2;  // music number 1
constexpr int kLastTrack = 13;  // music number 12 (app::audio::music::max_number)

// "Ä Ö Ü ß"; the space as "(space)".
std::string join(const std::vector<std::string>& chars) {
    std::string out;
    for (const std::string& c : chars) {
        out += (out.empty() ? "" : " ") + (c == " " ? std::string{"(space)"} : c);
    }
    return out;
}

// The package path of `wanted` (any case), empty when the package has none.
std::string package_path(const Package& package, std::string_view wanted) {
    const std::string key = content::vfs_key(wanted);
    for (const PackageFile& f : package.files) {
        if (content::vfs_key(f.path) == key) {
            return f.path;
        }
    }
    return {};
}

bool is_track_name(std::string_view stem) {
    if (stem.size() != 7 || !stem.starts_with("TRACK") || stem[5] < '0' || stem[5] > '9' || stem[6] < '0' ||
        stem[6] > '9') {
        return false;
    }
    const int track = (stem[5] - '0') * 10 + (stem[6] - '0');
    return track >= kFirstTrack && track <= kLastTrack;
}

class Checker {
public:
    Checker(const Package& package, const PackageLimits& limits) : package_(package), limits_(limits) {}

    std::vector<AssetFinding> run() {
        for (const PackageFile& f : package_.files) {
            const std::string key = content::vfs_key(f.path);
            if (key.starts_with("FONTS/")) {
                font(f.path, std::string_view(key).substr(6));
            } else if (key.starts_with("SOUNDS/")) {
                sound(f.path, std::string_view(key).substr(7), false);
            } else if (key.starts_with("MUSIC/")) {
                sound(f.path, std::string_view(key).substr(6), true);
            }
        }
        return std::move(out_);
    }

private:
    void error(const std::string& file, std::string message) {
        out_.push_back({.warning = false, .file = file, .message = std::move(message)});
    }
    void warn(const std::string& file, std::string message) {
        out_.push_back({.warning = true, .file = file, .message = std::move(message)});
    }

    bool read(const std::string& path, std::vector<std::uint8_t>& bytes) {
        if (const auto e = read_package_file(package_, path, bytes, limits_)) {
            error(path, *e);
            return false;
        }
        return true;
    }

    void font(const std::string& path, std::string_view name) {
        const bool png = name.ends_with(".PNG");
        const bool json = name.ends_with(".JSON");
        const std::string_view file = name.substr(0, name.size() - (png ? 4 : json ? 5 : 0));
        const content::GameFont* game = (png || json) ? content::find_game_font(file) : nullptr;
        if (game == nullptr) {
            error(path,
                  "not a font file of the game (expected fonts/<FONT>.png and optionally fonts/<FONT>.json, "
                  "FONT = ASC16L.M16, ASC16S.M16, ASC08L.M08 or ASC08S.M08)");
            return;
        }
        if (json) {
            if (package_path(package_, content::font_replacement_path(file)).empty()) {
                warn(path,
                     std::format("metrics without a sheet: fonts/{}.png is missing, so the file is not used", file));
                std::vector<std::uint8_t> bytes;
                if (read(path, bytes)) {
                    try {
                        static_cast<void>(parse_font_metrics(bytes, path));
                    } catch (const std::exception& e) {
                        error(path, e.what());
                    }
                }
            }
            return;  // checked with its sheet
        }
        std::vector<std::uint8_t> bytes;
        if (!read(path, bytes)) {
            return;
        }
        std::optional<content::FontMetrics> metrics;
        if (const std::string m = package_path(package_, content::font_metrics_path(file)); !m.empty()) {
            std::vector<std::uint8_t> json_bytes;
            if (!read(m, json_bytes)) {
                return;
            }
            try {
                metrics = parse_font_metrics(json_bytes, m);
            } catch (const std::exception& e) {
                error(m, e.what());
                return;
            }
        }
        content::FontSheet sheet;
        try {
            sheet = content::read_font_sheet(bytes, metrics ? &*metrics : nullptr, *game, path);
        } catch (const std::exception& e) {
            error(path, e.what());
            return;
        }
        const std::vector<std::string> umlauts = content::missing_umlauts(sheet, *game);
        const std::vector<std::string> missing = content::missing_characters(sheet, *game);
        if (!umlauts.empty()) {
            warn(path, std::format("no glyphs for the umlauts {}: German texts show the game font's", join(umlauts)));
        }
        if (missing.size() > umlauts.size()) {
            warn(path, std::format("{} of the game's characters have no glyph and keep the game font's: {}",
                                   missing.size(), join(missing)));
        }
    }

    void sound(const std::string& path, std::string_view name, bool music) {
        const auto kind = content::sound_file_kind(name);
        if (!kind) {
            error(path, music ? "not a music file (expected music/TRACK02..TRACK13 .wav, .ogg or .flac)"
                              : "not a sound file (expected sounds/<FILE>.wav, .ogg or .flac)");
            return;
        }
        const std::string_view stem = name.substr(0, name.rfind('.'));
        if (music && !is_track_name(stem)) {
            error(path, "music files are music/TRACK02 to music/TRACK13 (the CD tracks the game plays)");
            return;
        }
        if (!music && !stem.ends_with(".VOC") && !stem.ends_with(".CD")) {
            warn(path,
                 std::format("{} is not a .VOC clip or a .CD message voice of the game: it replaces nothing", stem));
        }
        std::vector<std::uint8_t> bytes;
        if (!read(path, bytes)) {
            return;
        }
        try {
            const formats::PcmSound s = content::decode_sound_file(bytes, *kind, path);
            if (const auto problem = content::check_sound(s)) {
                error(path, *problem);
            }
        } catch (const std::exception& e) {
            error(path, e.what());
        }
    }

    const Package& package_;
    const PackageLimits& limits_;
    std::vector<AssetFinding> out_;
};

}  // namespace

content::FontMetrics parse_font_metrics(std::span<const std::uint8_t> bytes, const std::string& label) {
    if (bytes.size() > kMaxMetricsBytes) {
        throw content::ContentError(std::format("{}: {} bytes, at most {}", label, bytes.size(), kMaxMetricsBytes));
    }
    const JsonParseResult parsed =
        parse_json(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    if (!parsed.value || !parsed.value->is_object()) {
        throw content::ContentError(std::format(
            "{}: {}", label, parsed.value ? std::string{"the file must hold a JSON object"} : parsed.error));
    }
    content::FontMetrics out;
    for (const JsonMember& m : parsed.value->members) {
        if (m.key == "cell_height") {
            if (!m.value.is_integer() || (m.value.as_integer() != 8 && m.value.as_integer() != 16)) {
                throw content::ContentError(
                    std::format("{}: \"cell_height\" is {}, allowed 8 or 16", label, json_excerpt(m.value)));
            }
            out.cell_height = static_cast<std::uint32_t>(m.value.as_integer());
        } else if (m.key == "glyphs") {
            if (!m.value.is_string() || m.value.string.empty()) {
                throw content::ContentError(
                    std::format("{}: \"glyphs\" is {}, expected a non-empty string", label, json_excerpt(m.value)));
            }
            std::string game = formats::utf8_to_game_text(m.value.string);
            if (formats::game_text_to_utf8(game) != m.value.string) {
                throw content::ContentError(
                    std::format("{}: \"glyphs\" has characters the game's fonts do not have", label));
            }
            out.glyphs = std::move(game);
        } else {
            throw content::ContentError(
                std::format("{}: unknown member \"{}\"; allowed are \"cell_height\" and \"glyphs\"", label, m.key));
        }
    }
    return out;
}

std::vector<AssetFinding> check_mod_assets(const Package& package, const PackageLimits& limits) {
    return Checker(package, limits).run();
}

}  // namespace oa4::mods
