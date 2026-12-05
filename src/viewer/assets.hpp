#pragma once
// Loading of single assets for the viewer and the load-all self test. Loaders throw formats::FormatError (or
// std::runtime_error for I/O); the callers log and show the message.
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "data_set.hpp"
#include "mod_assets.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/lbm.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/formats/sprites.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/formats/voc.hpp"

namespace oa4::viewer {

struct LoadedImage {
    formats::IndexedImage image;
    std::optional<formats::Palette> own_palette;  // LBM CMAP
    std::string info;                             // one line for the UI
};

[[nodiscard]] LoadedImage load_image(const AssetFile& file);
[[nodiscard]] formats::BitmapFont load_font(const AssetFile& file);
[[nodiscard]] formats::PcmSound load_sound(const AssetFile& file);  // .VOC/.CD and FLAC (decoded to 16-bit PCM)
[[nodiscard]] formats::A4Fmt load_fmt(const AssetFile& file);
[[nodiscard]] formats::MessageTable load_messages(const AssetFile& file);

struct PaletteChoice {
    std::string label;  // "PLT1.COL #3", "NEWS01.PAL", "greyscale"
    formats::Palette palette;
};

// Palettes and the shared sprite/font data, loaded on first use. A broken or missing file is logged once and
// reported through errors(); lookups then return nullptr. With `mods`, replacements from mods (M8.5) take the place
// of the originals: palettes and fonts here, pictures, sprites, sounds and texts through the replace_* calls.
class AssetCache {
public:
    explicit AssetCache(const DataSet& data, ModAssets* mods = nullptr);

    [[nodiscard]] const DataSet& data() const noexcept { return data_; }
    // Greyscale, then every .COL bank, then every .PAL.
    [[nodiscard]] const std::vector<PaletteChoice>& palettes() const noexcept { return palettes_; }
    [[nodiscard]] std::optional<std::size_t> find_palette(std::string_view label) const;
    // Default palette for an asset (palettes.md): OVER* -> PLTI #3, STOCK -> PLTJ #2, NEWS* -> same-name .PAL,
    // other pictures and everything drawn with the map palette -> PLT1 #3; greyscale when the file is missing.
    [[nodiscard]] std::size_t default_palette_for(const AssetFile& file) const;
    [[nodiscard]] std::size_t default_map_palette() const;

    [[nodiscard]] const formats::BitmapFont* font(std::string_view file_name);
    [[nodiscard]] const formats::TileDirectory* tile_directory();
    [[nodiscard]] const formats::SpriteSheet* sheet(std::size_t index);  // 0..7

    // Mod replacements (no-ops without mods). A picture is checked against its default palette.
    void replace_image(const AssetFile& file, LoadedImage& image);
    void replace_sprite(std::size_t sprite_id, formats::Sprite& sprite);
    void replace_sound(const AssetFile& file, formats::PcmSound& sound, std::string& info);
    // load_sound() and replace_sound() in one step.
    [[nodiscard]] formats::PcmSound sound(const AssetFile& file);
    // load_font() and the mod replacement (not cached: the browser shows the file it was asked for).
    [[nodiscard]] formats::BitmapFont font_file(const AssetFile& file);
    void replace_texts(const AssetFile& file, formats::A4Fmt& fmt);
    void replace_texts(const AssetFile& file, formats::MessageTable& table);
    [[nodiscard]] ModAssets* mods() const noexcept { return mods_; }

    [[nodiscard]] const std::vector<std::string>& errors() const noexcept { return errors_; }
    void add_error(std::string message);

private:
    const DataSet& data_;
    ModAssets* mods_ = nullptr;
    std::vector<PaletteChoice> palettes_;
    std::map<std::string, std::unique_ptr<formats::BitmapFont>> fonts_;
    std::optional<formats::TileDirectory> tiles_;
    std::map<std::size_t, std::unique_ptr<formats::SpriteSheet>> sheets_;
    std::vector<std::string> failed_;  // keys already reported
    std::vector<std::string> errors_;
};

struct SelfTestReport {
    struct Row {
        AssetKind kind = AssetKind::other;
        std::size_t ok = 0;
        std::size_t failed = 0;
    };
    std::vector<Row> rows;
    std::vector<std::string> failures;  // "file: message"
    std::size_t sprites_loaded = 0;     // of 512 directory entries (empty ones included)
    std::size_t sprites_non_empty = 0;
    std::size_t mod_replacements = 0;  // assets and texts taken from mods
    std::size_t mod_rejections = 0;
    [[nodiscard]] std::size_t failed_total() const noexcept;
};

// Loads every listed asset through the readers (and every sprite, shrunk and full; every glyph row of every font;
// every FMT window; every message record) and reports failures with file and message. Logs each failure.
// With `mods`, every asset also goes through the mod replacements.
[[nodiscard]] SelfTestReport run_selftest(const DataSet& data, ModAssets* mods = nullptr);

}  // namespace oa4::viewer
