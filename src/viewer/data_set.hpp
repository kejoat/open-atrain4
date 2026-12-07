#pragma once
// The files of a data folder, classified by type. Two layouts are understood:
//  - an imported folder (docs/installer.md): <root>/editions/<id>/files/** (game files) and
//    <root>/editions/<id>/audio/*.flac (CD tracks); import.json marks it but is not needed to find the files; the
//    editions are ordered like the importer orders them (manifest `priority`), so the preferred edition comes first;
//  - a plain game folder (e.g. a DOSBox install): every file below <root>.
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::viewer {

enum class AssetKind : std::uint8_t {
    image_256,
    image_lbm,
    palette_col,
    palette_pal,
    sprite_sheet,    // T01.X32 .. T08.X32
    tile_directory,  // TILE.DAT
    font_m16,
    font_m08,
    layout_fmt,      // A4.FMT
    messages_dial,   // DIAL*.TXT
    messages_pname,  // PNAME.TXT
    sound_voc,       // .VOC and .CD that carry the Creative Voice signature
    sound_flac,      // CD track of an import
    other,           // everything else (not listed in the browser)
};

[[nodiscard]] std::string_view to_string(AssetKind kind) noexcept;
// Browser group title ("Images", "Sprites", ...).
[[nodiscard]] std::string_view group_title(AssetKind kind) noexcept;

struct AssetFile {
    std::filesystem::path path;
    std::string name;     // file name as stored
    std::string key;      // upper-case file name (lookups ignore case, the original ran on DOS)
    std::string edition;  // edition id of an import, empty for a plain folder
    AssetKind kind = AssetKind::other;
    std::uint64_t size = 0;

    // "NAME.EXT" or "NAME.EXT [edition]".
    [[nodiscard]] std::string label() const;
    // Upper-case name without extension.
    [[nodiscard]] std::string stem() const;
};

// Kind from the file name alone (voc/cd files are `sound_voc` here; scan() checks the signature).
[[nodiscard]] AssetKind classify_name(std::string_view upper_case_name) noexcept;

class DataSet {
public:
    // Throws std::runtime_error when `root` is not a readable folder.
    [[nodiscard]] static DataSet scan(const std::filesystem::path& root);

    [[nodiscard]] const std::filesystem::path& root() const noexcept { return root_; }
    [[nodiscard]] bool imported() const noexcept { return imported_; }
    [[nodiscard]] const std::vector<AssetFile>& files() const noexcept { return files_; }
    // Edition ids of an import, preferred first (manifest `priority`, then id); empty for a plain folder.
    [[nodiscard]] const std::vector<std::string>& editions() const noexcept { return editions_; }
    // Position of `edition` in editions() (editions().size() for an unknown id or a plain folder's empty id).
    [[nodiscard]] std::size_t edition_rank(std::string_view edition) const noexcept;
    // The `language` line of an imported edition's manifest (ISO 639-1, e.g. "de", "en"); empty when unknown.
    [[nodiscard]] std::string_view edition_language(std::string_view edition) const noexcept;
    // First file with this name (any case) in the preferred edition, nullptr if absent.
    [[nodiscard]] const AssetFile* find(std::string_view name) const;
    // The file with this name (any case) of one edition, nullptr if that edition has none.
    [[nodiscard]] const AssetFile* find(std::string_view name, std::string_view edition) const;
    [[nodiscard]] std::size_t count(AssetKind kind) const noexcept;

private:
    std::filesystem::path root_;
    bool imported_ = false;
    std::vector<std::string> editions_;
    std::vector<std::string> languages_;  // per entry of editions_
    std::vector<AssetFile> files_;
};

[[nodiscard]] std::string to_upper(std::string_view text);

}  // namespace oa4::viewer
