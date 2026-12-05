#include "oa4/app/game_art.hpp"

#include <algorithm>
#include <exception>
#include <format>

#include "oa4/app/game_mods.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/hd_image.hpp"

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

GameArt::~GameArt() = default;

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

const formats::IndexedImage* GameArt::picture(std::string_view file_name) {
    const std::string key = viewer::to_upper(file_name);
    if (const auto it = pictures_.find(key); it != pictures_.end()) {
        return &it->second.shown;
    }
    const viewer::AssetFile* file = data_.find(key);
    if (file == nullptr) {
        return nullptr;
    }
    viewer::LoadedImage loaded;
    try {
        loaded = viewer::load_image(*file);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("app", "picture {} failed to load: {}", key, e.what());
        return nullptr;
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
    sprite_scales_ = any ? hd_scales(*vfs_, "sprites") : std::vector<std::int32_t>{};
    picture_scales_ = any ? hd_scales(*vfs_, "pictures") : std::vector<std::int32_t>{};
    ++generation_;
    if (sprites_changed_) {
        sprites_changed_();
    }
    OA4_LOG_INFO("mods",
                 "cosmetic art: {} mod layer(s); replaced {} palette(s), {} sprite(s), {} of {} loaded picture(s); HD "
                 "art: sprites {}, pictures {}",
                 stats_.layers, stats_.palettes, stats_.sprites, stats_.pictures, pictures_.size(),
                 join_scales(sprite_scales_), join_scales(picture_scales_));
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
    return rejected_before_ + replacements_->rejections().size();
}

}  // namespace oa4::app
