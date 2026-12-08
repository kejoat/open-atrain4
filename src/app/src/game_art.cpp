#include "oa4/app/game_art.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <format>

#include "oa4/app/game_mods.hpp"
#include "oa4/app/news_notices.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/hd_image.hpp"
#include "oa4/mods/asset_check.hpp"

namespace oa4::app {
namespace {

std::string join_scales(const std::vector<std::int32_t>& scales) {
    std::string out;
    for (const std::int32_t k : scales) {
        out += std::format("{}{}x", out.empty() ? "" : " ", k);
    }
    return out.empty() ? std::string{"none"} : out;
}

// Scales k with at least one file below hd/<k>x/<kind>/.
std::vector<std::int32_t> hd_scales(const content::Vfs& vfs, std::string_view kind) {
    std::vector<std::int32_t> out;
    for (std::int32_t k = formats::kMinArtScale; k <= formats::kMaxArtScale; ++k) {
        if (!vfs.list(std::format("hd/{}x/{}/", k, kind)).empty()) {
            out.push_back(k);
        }
    }
    return out;
}

constexpr std::string_view kSpritePalette = "PLT1.COL #3";  // the palette sprites are drawn and checked with

}  // namespace

GameArt::GameArt(const viewer::DataSet& data, const viewer::AssetCache& palettes, std::vector<formats::Sprite>& sprites)
    : data_(data),
      cache_(palettes),
      sprites_(sprites),
      original_sprites_(sprites),
      sprite_owner_(sprites.size(), 0),
      vfs_(std::make_unique<content::Vfs>()),
      replacements_(std::make_unique<content::Replacements>(*vfs_)) {
    for (const viewer::PaletteChoice& p : palettes.palettes()) {
        if (p.label == "greyscale") {
            continue;
        }
        PaletteEntry e{.file = p.label, .bank = std::nullopt, .original = p.palette, .shown = p.palette};
        if (const auto hash = p.label.find(" #"); hash != std::string::npos) {
            e.file = p.label.substr(0, hash);
            try {
                e.bank = static_cast<std::size_t>(std::stoul(p.label.substr(hash + 2)));
            } catch (const std::exception&) {
                OA4_LOG_WARN("app", "palette label '{}' has no bank number; mods cannot replace it", p.label);
            }
        }
        palettes_.emplace(p.label, std::move(e));
    }
}

GameArt::~GameArt() {
    clear_text_overrides();  // the remake's texts are the built-in ones again
}

void GameArt::attach_ui(const ui::FmtFonts& fonts, formats::A4Fmt* fmt, formats::MessageTable* dial,
                        formats::MessageTable* pname) {
    fonts_.clear();
    const std::array<std::pair<std::string_view, const formats::BitmapFont*>, 4> given{{{"ASC16L.M16", fonts.asc16l},
                                                                                        {"ASC16S.M16", fonts.asc16s},
                                                                                        {"ASC08L.M08", fonts.asc08l},
                                                                                        {"ASC08S.M08", fonts.asc08s}}};
    for (const auto& [name, f] : given) {
        if (f != nullptr) {
            fonts_.emplace(std::string(name), FontEntry{.original = *f, .shown = *f});
        }
    }
    fmt_ = fmt;
    dial_ = dial;
    pname_ = pname;
    fmt_original_.reset();
    dial_original_.reset();
    pname_original_.reset();
    if (fmt != nullptr) {
        fmt_original_ = *fmt;
    }
    if (dial != nullptr) {
        dial_original_ = *dial;
    }
    if (pname != nullptr) {
        pname_original_ = *pname;
    }
}

ui::FmtFonts GameArt::fonts() const {
    const auto find = [this](std::string_view name) -> const formats::BitmapFont* {
        const auto it = fonts_.find(name);
        return it == fonts_.end() ? nullptr : &it->second.shown;
    };
    return {.asc16l = find("ASC16L.M16"),
            .asc16s = find("ASC16S.M16"),
            .asc08l = find("ASC08L.M08"),
            .asc08s = find("ASC08S.M08")};
}

void GameArt::apply_game_texts() {
    mods::ModTexts& texts = text_language_ == Language::de ? texts_de_ : texts_en_;
    stats_.texts = 0;
    if (fmt_ != nullptr && fmt_original_) {
        *fmt_ = *fmt_original_;
        stats_.texts += texts.apply(*fmt_);
    }
    if (dial_ != nullptr && dial_original_) {
        *dial_ = *dial_original_;
        stats_.texts += texts.apply("DIALH.TXT", *dial_);
    }
    if (pname_ != nullptr && pname_original_) {
        *pname_ = *pname_original_;
        stats_.texts += texts.apply("PNAME.TXT", *pname_);
    }
}

bool GameArt::set_text_language(Language language) {
    if (language == text_language_) {
        return false;
    }
    text_language_ = language;
    const std::size_t before = stats_.texts;
    apply_game_texts();
    OA4_LOG_INFO("mods", "game texts in '{}': {} from mods", language_code(language), stats_.texts);
    return before != 0 || stats_.texts != 0;
}

std::optional<formats::PcmSound> GameArt::mod_clip(std::string_view name) {
    if (vfs_->size() == 0) {
        return std::nullopt;
    }
    if (auto r = replacements_->sound(name)) {
        return std::move(r->sound);
    }
    return std::nullopt;
}

std::optional<content::MusicFile> GameArt::mod_music(int number) {
    if (vfs_->size() == 0) {
        return std::nullopt;
    }
    return replacements_->music(number);
}

const formats::Palette* GameArt::palette_by_label(const std::string& label) const {
    const auto it = palettes_.find(label);
    return it == palettes_.end() ? nullptr : &it->second.shown;
}

const formats::Palette* GameArt::palette(std::string_view file, int bank) const {
    const std::string name = viewer::to_upper(file);
    return palette_by_label(bank >= 0 ? std::format("{} #{}", name, bank) : name);
}

const formats::Palette& GameArt::reference_for(const PictureEntry& entry) const {
    if (entry.own_palette) {
        return *entry.own_palette;
    }
    if (const viewer::AssetFile* f = data_.find(entry.key)) {
        const std::size_t index = cache_.default_palette_for(*f);
        if (index < cache_.palettes().size()) {
            if (const formats::Palette* p = palette_by_label(cache_.palettes()[index].label)) {
                return *p;
            }
            return cache_.palettes()[index].palette;  // greyscale: the data folder lacks the palette
        }
    }
    return cache_.palettes().front().palette;
}

void GameArt::replace_picture(PictureEntry& entry) {
    entry.shown = entry.original;
    entry.owner = 0;
    entry.hd.clear();
    if (vfs_->size() == 0) {
        return;
    }
    if (auto r = replacements_->picture(entry.key, entry.original, *entry.reference)) {
        entry.shown = std::move(r->image);
        entry.owner = r->source.layer_index;
        ++stats_.pictures;
    }
}

std::optional<formats::IndexedImage> GameArt::floppy_news_page(std::string_view key) {
    const std::optional<FloppyNewsParts> parts = parse_floppy_news_picture(key);
    if (!parts) {
        return std::nullopt;
    }
    const auto load = [this, key](const std::string& name) -> std::optional<formats::IndexedImage> {
        const viewer::AssetFile* f = data_.find(name);
        if (f == nullptr) {
            OA4_LOG_ERROR("app", "news page {}: {} is not in the data folder", key, name);
            return std::nullopt;
        }
        try {
            return viewer::load_image(*f).image;
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "news page {}: {} failed to load: {}", key, name, e.what());
            return std::nullopt;
        }
    };
    std::optional<formats::IndexedImage> page = load(std::format("JOURNAL{}.256", parts->journal));
    if (!page) {
        return std::nullopt;
    }
    // The floppy's picture_show blits the headline and the photo opaquely over the page (clipped to it).
    const auto blit = [&page](const formats::IndexedImage& img, std::int32_t x, std::int32_t y) {
        for (std::uint32_t r = 0; r < img.height; ++r) {
            const std::int64_t py = y + static_cast<std::int64_t>(r);
            if (py < 0 || py >= page->height) {
                continue;
            }
            for (std::uint32_t c = 0; c < img.width; ++c) {
                const std::int64_t px = x + static_cast<std::int64_t>(c);
                if (px >= 0 && px < page->width) {
                    page->pixels[static_cast<std::size_t>(py) * page->width + static_cast<std::size_t>(px)] =
                        img.pixels[static_cast<std::size_t>(r) * img.width + c];
                }
            }
        }
    };
    if (const auto titre = load(std::format("TITRE{}.256", parts->titre))) {
        blit(*titre, kFloppyTitreX, kFloppyTitreY);
    }
    if (const auto photo = load(std::format("PHOTO{}.256", parts->photo))) {
        blit(*photo, kFloppyPhotoX, kFloppyPhotoY);
    }
    OA4_LOG_DEBUG("app", "news page {} composed ({} x {})", key, page->width, page->height);
    return page;
}

const formats::IndexedImage* GameArt::picture(std::string_view file_name) {
    const std::string key = viewer::to_upper(file_name);
    if (const auto it = pictures_.find(key); it != pictures_.end()) {
        return &it->second.shown;
    }
    const viewer::AssetFile* file = data_.find(key);
    viewer::LoadedImage loaded;
    if (file == nullptr) {
        // The English floppy's newspaper page is composed from three files (news_notices.hpp, #274).
        std::optional<formats::IndexedImage> page = floppy_news_page(key);
        if (!page) {
            return nullptr;
        }
        loaded.image = std::move(*page);
    } else {
        try {
            loaded = viewer::load_image(*file);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "picture {} failed to load: {}", key, e.what());
            return nullptr;
        }
    }
    PictureEntry& entry = pictures_[key];
    entry.key = key;
    entry.original = std::move(loaded.image);
    entry.own_palette = std::move(loaded.own_palette);
    entry.reference = &reference_for(entry);  // a palette entry or the own palette: both stay where they are
    replace_picture(entry);
    by_address_[&entry.shown] = &entry;
    return &entry.shown;
}

std::vector<std::uint8_t> GameArt::data_file(std::string_view file_name) {
    const viewer::AssetFile* file = data_.find(viewer::to_upper(file_name));
    if (file == nullptr) {
        OA4_LOG_WARN("app", "data file {} is not in the data folder", file_name);
        return {};
    }
    try {
        const formats::FileSource src(file->path);
        return src.read_vector(0, static_cast<std::size_t>(src.size()));
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("app", "data file {} failed to load: {}", file->path.string(), e.what());
        return {};
    }
}

void GameArt::apply_mods(const GameMods* mods) {
    const mods::LoadedMods* loaded = mods != nullptr ? mods->loaded() : nullptr;
    OA4_LOG_SCOPE("GameArt::apply_mods", "mods={}",
                  loaded != nullptr ? loaded->resolution().load_order.size() : std::size_t{0});
    rejected_before_ += replacements_->rejections().size();
    auto vfs = std::make_unique<content::Vfs>();
    if (loaded != nullptr) {
        try {
            loaded->mount(*vfs, content::kCosmeticContent);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("mods", "the cosmetic content of the mods cannot be mounted: {}; the original art is used",
                          e.what());
            vfs = std::make_unique<content::Vfs>();
        }
    }
    hd_sprites_.clear();
    replacements_ = std::make_unique<content::Replacements>(*vfs);  // before the old VFS goes away
    vfs_ = std::move(vfs);
    stats_ = {.layers = vfs_->size()};
    const bool any = vfs_->size() != 0;

    for (auto& [label, e] : palettes_) {
        e.shown = e.original;
        if (any) {
            if (auto r = replacements_->palette(e.file, e.bank)) {
                e.shown = r->palette;
                ++stats_.palettes;
            }
        }
    }

    const formats::Palette* sprite_palette = palette_by_label(std::string{kSpritePalette});
    std::ranges::fill(sprite_owner_, std::size_t{0});
    for (std::size_t id = 0; id < sprites_.size() && id < original_sprites_.size(); ++id) {
        sprites_[id] = original_sprites_[id];
        if (!any || sprite_palette == nullptr || original_sprites_[id].image.pixels.empty()) {
            continue;
        }
        if (auto r = replacements_->sprite(id, original_sprites_[id], *sprite_palette)) {
            sprites_[id].image = std::move(r->image);
            sprite_owner_[id] = r->source.layer_index;
            ++stats_.sprites;
        }
    }
    if (any && sprite_palette == nullptr && !sprites_.empty()) {
        OA4_LOG_WARN("mods", "{} is missing in the data folder: sprite replacements are not checked or used",
                     kSpritePalette);
    }

    for (auto& [key, entry] : pictures_) {
        replace_picture(entry);
    }

    for (auto& [name, f] : fonts_) {
        f.shown = f.original;
        if (any) {
            if (auto r = replacements_->font(name, f.original, mods::parse_font_metrics)) {
                f.shown = std::move(*r);
                ++stats_.fonts;
            }
        }
    }

    // Texts: both languages (the remake's own texts switch with the menu language at once), checked like mod check.
    text_rejected_before_ += texts_de_.rejections().size() + texts_en_.rejections().size();
    texts_de_ = any ? mods::ModTexts::load(*vfs_, "de") : mods::ModTexts{};
    texts_en_ = any ? mods::ModTexts::load(*vfs_, "en") : mods::ModTexts{};
    static_cast<void>(check_mod_texts(texts_de_));
    static_cast<void>(check_mod_texts(texts_en_));
    std::map<Text, std::string> remake_de = remake_overrides(texts_de_);
    std::map<Text, std::string> remake_en = remake_overrides(texts_en_);
    stats_.remake_texts = remake_de.size() + remake_en.size();
    set_text_overrides(Language::de, std::move(remake_de));
    set_text_overrides(Language::en, std::move(remake_en));
    apply_game_texts();
    sprite_scales_ = any ? hd_scales(*vfs_, "sprites") : std::vector<std::int32_t>{};
    picture_scales_ = any ? hd_scales(*vfs_, "pictures") : std::vector<std::int32_t>{};
    ++generation_;
    if (sprites_changed_) {
        sprites_changed_();
    }
    OA4_LOG_INFO("mods",
                 "cosmetic art: {} mod layer(s); replaced {} palette(s), {} sprite(s), {} of {} loaded picture(s), {} "
                 "font(s), {} game text(s) ('{}'), {} remake text(s); HD art: sprites {}, pictures {}",
                 stats_.layers, stats_.palettes, stats_.sprites, stats_.pictures, pictures_.size(), stats_.fonts,
                 stats_.texts, language_code(text_language_), stats_.remake_texts, join_scales(sprite_scales_),
                 join_scales(picture_scales_));
}

const render::HdSpriteSet* GameArt::hd_sprites(std::int32_t scale) {
    if (std::ranges::find(sprite_scales_, scale) == sprite_scales_.end()) {
        return nullptr;
    }
    if (const auto it = hd_sprites_.find(scale); it != hd_sprites_.end()) {
        return &it->second;
    }
    const formats::Palette* reference = palette_by_label(std::string{kSpritePalette});
    render::HdSpriteSet& set = hd_sprites_[scale];
    set.scale = scale;
    set.reference = reference;
    set.sprites.resize(sprites_.size());
    std::size_t found = 0;
    if (reference != nullptr) {
        for (std::size_t id = 0; id < sprites_.size(); ++id) {
            if (sprites_[id].image.pixels.empty()) {
                continue;
            }
            if (auto r = replacements_->hd_sprite(id, sprites_[id], *reference, scale, sprite_owner_[id])) {
                set.sprites[id] = std::move(r->image);
                ++found;
            }
        }
    }
    OA4_LOG_INFO("mods", "HD sprites at {}x: {} of {} sprites", scale, found, sprites_.size());
    return &set;
}

ArtSource::HdPicture GameArt::hd_picture(const formats::IndexedImage& picture, std::int32_t scale) {
    if (std::ranges::find(picture_scales_, scale) == picture_scales_.end()) {
        return {};
    }
    const auto it = by_address_.find(&picture);
    if (it == by_address_.end()) {
        return {};  // not one of ours (e.g. the composed System menu)
    }
    PictureEntry& entry = *it->second;
    auto [slot, fresh] = entry.hd.try_emplace(scale);
    if (fresh) {
        if (auto r = replacements_->hd_picture(entry.key, entry.shown, *entry.reference, scale, entry.owner)) {
            slot->second = std::move(r->image);
        }
    }
    if (!slot->second) {
        return {};
    }
    return {.image = &*slot->second, .reference = entry.reference};
}

std::size_t GameArt::rejected() const noexcept {
    return rejected_before_ + replacements_->rejections().size() + text_rejected_before_ +
           texts_de_.rejections().size() + texts_en_.rejections().size();
}

}  // namespace oa4::app
