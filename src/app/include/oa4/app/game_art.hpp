#pragma once
// The game's cosmetic art with the player's mods (design docs/design/mod-api.md section 7, owner decision D3 (c);
// player docs docs/modding/assets.md and hd-art.md): palettes, pictures and map sprites of the data folder, replaced by
// the enabled mods' files (load order: the last mod wins), plus their HD art (D6 (b)); and the other cosmetic content
// (issue #26): the four fonts, the texts (A4.FMT, DIALH.TXT, PNAME.TXT in the menu language and the remake's own
// texts through app::set_text_overrides) and the sounds and music (audio::ModSounds, read by the sound board).
//
// Cosmetic content follows the player's current selection, also in a running game; it is never recorded in saves
// (only game-affecting mods are, D3 (c)). apply_mods() replaces everything in place, so the pointers the UI and the
// renderer hold (pictures, palettes, the MapGraphics sprites) stay valid. Without mods every asset is the original and
// the game draws exactly as before.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "assets.hpp"
#include "data_set.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/app/hd_layers.hpp"
#include "oa4/content/replacements.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/formats/sprites.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/mods/mod_texts.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/ui/desktop.hpp"

namespace oa4::app {

class GameMods;

class GameArt final : public ui::PictureSource, public ArtSource, public audio::ModSounds {
public:
    // `data`: the data folder; `palettes`: its original palettes (the UI data's cache, copied here); `sprites`: the
    // map sprites (MapGraphics::sprites, empty in tests without a map), replaced in place, originals kept here. All
    // must outlive this object. Starts without mods (apply_mods).
    GameArt(const viewer::DataSet& data, const viewer::AssetCache& palettes, std::vector<formats::Sprite>& sprites);
    GameArt(const GameArt&) = delete;
    GameArt& operator=(const GameArt&) = delete;
    GameArt(GameArt&&) = delete;
    GameArt& operator=(GameArt&&) = delete;
    ~GameArt() override;

    // Called after apply_mods changed the sprites (the renderer's half-size copies, the tile picture cache).
    void on_sprites_changed(std::function<void()> callback) { sprites_changed_ = std::move(callback); }

    // The fonts and texts the UI draws with: copies of the originals are kept here; `fmt`, `dial` and `pname` (may be
    // null) are replaced in place by apply_mods and set_text_language. Call before apply_mods; the objects must
    // outlive this one.
    void attach_ui(const ui::FmtFonts& fonts, formats::A4Fmt* fmt, formats::MessageTable* dial,
                   formats::MessageTable* pname);
    // The fonts as the game draws them (a mod's or the original); the pointers stay valid across apply_mods.
    [[nodiscard]] ui::FmtFonts fonts() const;

    // ui::PictureSource: the picture as the game draws it (a mod's replacement or the original), loaded on first use.
    [[nodiscard]] const formats::IndexedImage* picture(std::string_view file_name) override;
    // The English floppy's composed newspaper page of a name from floppy_news_picture(); nullopt for other names or
    // without its JOURNAL page.
    [[nodiscard]] std::optional<formats::IndexedImage> floppy_news_page(std::string_view key);
    [[nodiscard]] std::vector<std::uint8_t> data_file(std::string_view file_name) override;
    // Palette `bank` of a .COL file, or a .PAL file with bank < 0; nullptr when the data folder has none.
    [[nodiscard]] const formats::Palette* palette(std::string_view file, int bank) const;

    // ArtSource.
    void apply_mods(const GameMods* mods) override;
    [[nodiscard]] std::uint64_t generation() const noexcept override { return generation_; }
    [[nodiscard]] std::vector<std::int32_t> sprite_scales() const override { return sprite_scales_; }
    [[nodiscard]] std::vector<std::int32_t> picture_scales() const override { return picture_scales_; }
    [[nodiscard]] const render::HdSpriteSet* hd_sprites(std::int32_t scale) override;
    [[nodiscard]] HdPicture hd_picture(const formats::IndexedImage& picture, std::int32_t scale) override;
    bool set_text_language(Language language) override;

    // audio::ModSounds.
    [[nodiscard]] std::uint64_t sound_generation() const noexcept override { return generation_; }
    [[nodiscard]] std::optional<formats::PcmSound> mod_clip(std::string_view name) override;
    [[nodiscard]] std::optional<content::MusicFile> mod_music(int number) override;

    // Statistics of the last apply_mods (logs, tests).
    struct Stats {
        std::size_t layers = 0;  // cosmetic mod layers mounted
        std::size_t palettes = 0;
        std::size_t pictures = 0;  // of the pictures loaded so far
        std::size_t sprites = 0;
        std::size_t fonts = 0;
        std::size_t texts = 0;         // game texts (A4.FMT, messages) applied in the current language
        std::size_t remake_texts = 0;  // both languages
    };
    [[nodiscard]] const Stats& stats() const noexcept { return stats_; }
    // Every replacement rejected so far (also logged at WARN, D5).
    [[nodiscard]] std::size_t rejected() const noexcept;

private:
    struct PaletteEntry {
        std::string file;                 // "PLT1.COL"
        std::optional<std::size_t> bank;  // nullopt for a .PAL
        formats::Palette original{};
        formats::Palette shown{};
    };
    struct PictureEntry {
        std::string key;  // upper-case file name
        formats::IndexedImage original{};
        std::optional<formats::Palette> own_palette;  // LBM CMAP
        formats::IndexedImage shown{};
        std::size_t owner = 0;                        // VFS layer of the 1x replacement in use (0 = none)
        const formats::Palette* reference = nullptr;  // the palette it is checked against (stable address)
        std::map<std::int32_t, std::optional<formats::HdImage>> hd;  // by scale; nullopt = looked up, none
    };

    struct FontEntry {
        formats::BitmapFont original;
        formats::BitmapFont shown;
    };

    void replace_picture(PictureEntry& entry);
    void apply_game_texts();
    [[nodiscard]] const formats::Palette& reference_for(const PictureEntry& entry) const;
    [[nodiscard]] const formats::Palette* palette_by_label(const std::string& label) const;

    const viewer::DataSet& data_;
    const viewer::AssetCache& cache_;
    std::vector<formats::Sprite>& sprites_;
    std::vector<formats::Sprite> original_sprites_;
    std::vector<std::size_t> sprite_owner_;
    std::function<void()> sprites_changed_;

    std::unique_ptr<content::Vfs> vfs_;
    std::unique_ptr<content::Replacements> replacements_;
    std::size_t rejected_before_ = 0;                            // rejections of earlier VFS generations
    std::map<std::string, PaletteEntry, std::less<>> palettes_;  // by cache label ("PLT1.COL #3", "NEWS01.PAL")
    std::map<std::string, PictureEntry, std::less<>> pictures_;  // by upper-case name; nodes never move
    std::unordered_map<const formats::IndexedImage*, PictureEntry*> by_address_;
    std::map<std::int32_t, render::HdSpriteSet> hd_sprites_;  // by scale, made on first use
    std::vector<std::int32_t> sprite_scales_;
    std::vector<std::int32_t> picture_scales_;
    std::uint64_t generation_ = 0;
    Stats stats_{};

    std::map<std::string, FontEntry, std::less<>> fonts_;  // by file name; nodes never move
    formats::A4Fmt* fmt_ = nullptr;
    formats::MessageTable* dial_ = nullptr;
    formats::MessageTable* pname_ = nullptr;
    std::optional<formats::A4Fmt> fmt_original_;
    std::optional<formats::MessageTable> dial_original_;
    std::optional<formats::MessageTable> pname_original_;
    Language text_language_ = Language::de;
    mods::ModTexts texts_de_;
    mods::ModTexts texts_en_;
    std::size_t text_rejected_before_ = 0;
};

}  // namespace oa4::app
