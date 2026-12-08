#include "data_set.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <fstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

#include "oa4/core/log.hpp"

namespace oa4::viewer {

namespace fs = std::filesystem;

std::string to_upper(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

std::string_view to_string(AssetKind kind) noexcept {
    switch (kind) {
        case AssetKind::image_256:
            return ".256 picture";
        case AssetKind::image_lbm:
            return "IFF picture";
        case AssetKind::palette_col:
            return ".COL palette banks";
        case AssetKind::palette_pal:
            return ".PAL palette";
        case AssetKind::sprite_sheet:
            return "sprite sheet";
        case AssetKind::tile_directory:
            return "sprite directory";
        case AssetKind::font_m16:
            return "16-pixel font";
        case AssetKind::font_m08:
            return "8-pixel font";
        case AssetKind::layout_fmt:
            return "window layout";
        case AssetKind::messages_dial:
            return "dialogue texts";
        case AssetKind::messages_pname:
            return "speaker titles";
        case AssetKind::sound_voc:
            return "Creative Voice sound";
        case AssetKind::sound_flac:
            return "FLAC track";
        case AssetKind::other:
            break;
    }
    return "other";
}

std::string_view group_title(AssetKind kind) noexcept {
    switch (kind) {
        case AssetKind::image_256:
        case AssetKind::image_lbm:
            return "Images";
        case AssetKind::palette_col:
        case AssetKind::palette_pal:
            return "Palettes";
        case AssetKind::sprite_sheet:
        case AssetKind::tile_directory:
            return "Sprites";
        case AssetKind::font_m16:
        case AssetKind::font_m08:
            return "Fonts";
        case AssetKind::layout_fmt:
        case AssetKind::messages_dial:
        case AssetKind::messages_pname:
            return "Texts";
        case AssetKind::sound_voc:
        case AssetKind::sound_flac:
            return "Sounds";
        case AssetKind::other:
            break;
    }
    return "Other";
}

std::string AssetFile::label() const {
    return edition.empty() ? name : name + " [" + edition + "]";
}

std::string AssetFile::stem() const {
    const auto dot = key.rfind('.');
    return dot == std::string::npos ? key : key.substr(0, dot);
}

AssetKind classify_name(std::string_view n) noexcept {
    const auto dot = n.rfind('.');
    if (dot == std::string_view::npos) {
        return AssetKind::other;
    }
    const std::string_view stem = n.substr(0, dot);
    const std::string_view ext = n.substr(dot);
    if (ext == ".256") {
        return AssetKind::image_256;
    }
    if (ext == ".LBM") {
        return AssetKind::image_lbm;
    }
    if (ext == ".COL") {
        return AssetKind::palette_col;
    }
    if (ext == ".PAL") {
        return AssetKind::palette_pal;
    }
    if (ext == ".X32" && stem.size() == 3 && stem[0] == 'T' && stem[1] == '0' && stem[2] >= '1' && stem[2] <= '8') {
        return AssetKind::sprite_sheet;
    }
    if (n == "TILE.DAT") {
        return AssetKind::tile_directory;
    }
    if (ext == ".M16") {
        return AssetKind::font_m16;
    }
    if (ext == ".M08") {
        return AssetKind::font_m08;
    }
    if (n == "A4.FMT") {
        return AssetKind::layout_fmt;
    }
    if (ext == ".TXT" && stem.starts_with("DIAL")) {
        return AssetKind::messages_dial;
    }
    if (n == "PNAME.TXT") {
        return AssetKind::messages_pname;
    }
    if (ext == ".VOC" || ext == ".CD") {
        return AssetKind::sound_voc;
    }
    if (ext == ".FLAC") {
        return AssetKind::sound_flac;
    }
    return AssetKind::other;
}

namespace {

bool has_voice_signature(const fs::path& path) {
    constexpr std::string_view kMagic = "Creative Voice File";
    std::array<char, 19> head{};
    std::ifstream in(path, std::ios::binary);
    in.read(head.data(), static_cast<std::streamsize>(head.size()));
    return in.gcount() == static_cast<std::streamsize>(head.size()) &&
           std::string_view(head.data(), head.size()) == kMagic;
}

void scan_folder(const fs::path& folder, const std::string& edition, std::vector<AssetFile>& out) {
    std::error_code ec;
    // A listed edition may not be imported, and the floppy has no audio folder by design: not a problem.
    if (!fs::is_directory(folder, ec)) {
        OA4_LOG_DEBUG("viewer", "scan_folder: {} is not a folder, skipped", folder.string());
        return;
    }
    fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        OA4_LOG_WARN("viewer", "cannot list {}: {}", folder.string(), ec.message());
        return;
    }
    for (const fs::recursive_directory_iterator end; it != end; it.increment(ec)) {
        if (ec) {
            OA4_LOG_WARN("viewer", "listing {} stopped: {}", folder.string(), ec.message());
            break;
        }
        std::error_code type_ec;
        if (!it->is_regular_file(type_ec)) {
            continue;
        }
        AssetFile f;
        f.path = it->path();
        f.name = f.path.filename().string();
        f.key = to_upper(f.name);
        f.edition = edition;
        f.kind = classify_name(f.key);
        f.size = it->file_size(type_ec);
        // .CD files are speech, except TIME.CD (a table, not a Voice file): check the signature.
        if (f.kind == AssetKind::sound_voc && !has_voice_signature(f.path)) {
            OA4_LOG_DEBUG("viewer", "{} is not a Creative Voice file; not listed", f.path.string());
            f.kind = AssetKind::other;
        }
        out.push_back(std::move(f));
    }
}

// The header lines of an imported edition's manifest that the data set uses (docs/installer.md): `priority` (lower =
// preferred; German CD 10, other CDs 20..30, floppies 40..; an edition without a readable one goes last) and
// `language` (empty when the manifest has none).
struct ManifestHeader {
    int priority = 1'000'000;
    std::string language;
};

ManifestHeader read_manifest_header(const fs::path& manifest) {
    ManifestHeader h;
    std::ifstream in(manifest);
    std::string line;
    for (int n = 0; n < 64 && std::getline(in, line); ++n) {  // the header comes before the file lines
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.starts_with("priority\t")) {
            try {
                h.priority = std::stoi(line.substr(9));
            } catch (const std::exception&) {
                OA4_LOG_WARN("viewer", "{}: priority '{}' is not a number", manifest.string(), line.substr(9));
            }
        } else if (line.starts_with("language\t")) {
            h.language = line.substr(9);
        }
    }
    return h;
}

}  // namespace

DataSet DataSet::scan(const fs::path& root) {
    OA4_LOG_SCOPE("DataSet::scan", "root={}", root.string());
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        throw std::runtime_error("data folder '" + root.string() + "' is not a folder" +
                                 (ec ? ": " + ec.message() : std::string{}));
    }
    DataSet set;
    set.root_ = root;
    const fs::path editions = root / "editions";
    if (fs::is_directory(editions, ec)) {
        set.imported_ = true;
        // Preferred edition first (the importer's order, import.json "primary"), so find() returns its files.
        std::vector<std::tuple<int, std::string, std::string>> ids;  // priority, id, language
        for (const auto& e : fs::directory_iterator(editions, ec)) {
            if (e.is_directory()) {
                ManifestHeader h = read_manifest_header(e.path() / "manifest.tsv");
                ids.emplace_back(h.priority, e.path().filename().string(), std::move(h.language));
            }
        }
        std::ranges::sort(ids);
        for (const auto& [priority, id, language] : ids) {
            OA4_LOG_DEBUG("viewer", "edition {} (priority {}, language '{}')", id, priority, language);
            set.editions_.push_back(id);
            set.languages_.push_back(language);
            scan_folder(editions / id / "files", id, set.files_);
            scan_folder(editions / id / "audio", id, set.files_);
        }
    } else {
        scan_folder(root, {}, set.files_);
    }
    // Stable, readable order: by group, then name, then edition preference.
    const auto rank = [&set](const std::string& edition) { return set.edition_rank(edition); };
    std::ranges::stable_sort(set.files_, [&rank](const AssetFile& a, const AssetFile& b) {
        return std::tuple(a.kind, a.key, rank(a.edition)) < std::tuple(b.kind, b.key, rank(b.edition));
    });
    OA4_LOG_INFO("viewer", "data folder {}: {} files, {} listed assets ({})", root.string(), set.files_.size(),
                 set.files_.size() - set.count(AssetKind::other), set.imported_ ? "imported layout" : "plain folder");
    return set;
}

std::size_t DataSet::edition_rank(std::string_view edition) const noexcept {
    const auto it = std::ranges::find(editions_, edition);
    return static_cast<std::size_t>(it - editions_.begin());
}

std::string_view DataSet::edition_language(std::string_view edition) const noexcept {
    const std::size_t i = edition_rank(edition);
    return i < languages_.size() ? std::string_view{languages_[i]} : std::string_view{};
}

const AssetFile* DataSet::find(std::string_view name) const {
    const std::string key = to_upper(name);
    const auto it = std::ranges::find(files_, key, &AssetFile::key);
    return it == files_.end() ? nullptr : &*it;
}

const AssetFile* DataSet::find(std::string_view name, std::string_view edition) const {
    const std::string key = to_upper(name);
    const auto it =
        std::ranges::find_if(files_, [&](const AssetFile& f) { return f.key == key && f.edition == edition; });
    return it == files_.end() ? nullptr : &*it;
}

std::size_t DataSet::count(AssetKind kind) const noexcept {
    return static_cast<std::size_t>(std::ranges::count(files_, kind, &AssetFile::kind));
}

}  // namespace oa4::viewer
