#include "assets.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "oa4/content/flac.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/hd_image.hpp"
#include "oa4/mods/asset_check.hpp"

namespace oa4::viewer {

using namespace oa4::formats;

LoadedImage load_image(const AssetFile& file) {
    OA4_LOG_SCOPE("load_image", "file={}", file.path.string());
    const FileSource source(file.path);
    LoadedImage out;
    if (file.kind == AssetKind::image_lbm) {
        Lbm lbm = read_lbm(source);
        out.info = std::format("{} {}x{}, {} planes, compression {}, {} CMAP entries", lbm.form_type, lbm.image.width,
                               lbm.image.height, static_cast<int>(lbm.planes), static_cast<int>(lbm.compression),
                               lbm.palette_entries);
        if (lbm.has_palette) {
            out.own_palette = lbm.palette;
        }
        out.image = std::move(lbm.image);
    } else {
        Image256 img = read_256(source);
        out.info = std::format("{}x{}, header name '{}', flags {:#06x}", img.image.width, img.image.height, img.name,
                               img.flags);
        out.image = std::move(img.image);
    }
    return out;
}

BitmapFont load_font(const AssetFile& file) {
    OA4_LOG_SCOPE("load_font", "file={}", file.path.string());
    const FileSource source(file.path);
    const FontVariant variant = font_variant_from_name(file.key);
    return file.kind == AssetKind::font_m08 ? read_m08(source, variant) : read_m16(source, variant);
}

PcmSound load_sound(const AssetFile& file) {
    OA4_LOG_SCOPE("load_sound", "file={}", file.path.string());
    const FileSource source(file.path);
    if (file.kind == AssetKind::sound_flac) {
        const auto flac = source.read_vector(0, static_cast<std::size_t>(source.size()));
        const auto pcm = content::decode_flac(flac);  // 16-bit little-endian stereo
        PcmSound sound;
        sound.sample_rate = content::kCdSampleRate;
        sound.channels = 2;
        sound.samples.resize(pcm.size() / 2);
        for (std::size_t i = 0; i < sound.samples.size(); ++i) {
            sound.samples[i] =
                static_cast<std::int16_t>(static_cast<std::uint16_t>(pcm[i * 2] | (pcm[i * 2 + 1] << 8U)));
        }
        return sound;
    }
    return read_voc(source).sound;
}

A4Fmt load_fmt(const AssetFile& file) {
    OA4_LOG_SCOPE("load_fmt", "file={}", file.path.string());
    return read_a4fmt(FileSource(file.path));
}

MessageTable load_messages(const AssetFile& file) {
    OA4_LOG_SCOPE("load_messages", "file={}", file.path.string());
    const std::size_t size = file.kind == AssetKind::messages_pname ? kPnameRecordSize : kDialRecordSize;
    return read_message_table(FileSource(file.path), size);
}

AssetCache::AssetCache(const DataSet& data, ModAssets* mods) : data_(data), mods_(mods) {
    palettes_.push_back({"greyscale", greyscale_palette()});
    const auto with_mod = [this](const std::string& file, std::optional<std::size_t> bank, const Palette& original) {
        if (mods_ != nullptr) {
            if (auto r = mods_->replacements().palette(file, bank)) {
                return r->palette;
            }
        }
        return original;
    };
    for (const AssetFile& f : data.files()) {
        try {
            if (f.kind == AssetKind::palette_col) {
                const ColBanks banks = read_col(FileSource(f.path));
                for (std::size_t b = 0; b < banks.bank_count(); ++b) {
                    palettes_.push_back({std::format("{} #{}", f.key, b), with_mod(f.key, b, banks.bank(b))});
                }
            } else if (f.kind == AssetKind::palette_pal) {
                // The game writes a .PAL to the DAC as v >> 2 (news pictures): keep what the screen shows.
                palettes_.push_back({f.key, dac_view(with_mod(f.key, std::nullopt, read_pal(FileSource(f.path))))});
            }
        } catch (const std::exception& e) {
            add_error(f.label() + ": " + e.what());
        }
    }
}

void AssetCache::add_error(std::string message) {
    OA4_LOG_ERROR("viewer", "{}", message);
    errors_.push_back(std::move(message));
}

std::optional<std::size_t> AssetCache::find_palette(std::string_view label) const {
    const auto it = std::ranges::find(palettes_, label, &PaletteChoice::label);
    if (it == palettes_.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(it - palettes_.begin());
}

std::size_t AssetCache::default_map_palette() const {
    return find_palette("PLT1.COL #3").value_or(0);
}

std::size_t AssetCache::default_palette_for(const AssetFile& file) const {
    const std::string stem = file.stem();
    if (file.kind == AssetKind::image_256) {
        if (stem.starts_with("OVER")) {
            return find_palette("PLTI.COL #3").value_or(0);
        }
        if (stem == "STOCK") {
            return find_palette("PLTJ.COL #2").value_or(0);
        }
        if (stem.starts_with("NEWS")) {
            if (const auto pal = find_palette(stem + ".PAL")) {
                return *pal;
            }
        }
    }
    return default_map_palette();
}

const BitmapFont* AssetCache::font(std::string_view file_name) {
    const std::string key = to_upper(file_name);
    if (const auto it = fonts_.find(key); it != fonts_.end()) {
        return it->second.get();
    }
    if (std::ranges::find(failed_, key) != failed_.end()) {
        return nullptr;
    }
    const AssetFile* file = data_.find(key);
    if (file == nullptr) {
        failed_.push_back(key);
        OA4_LOG_WARN("viewer", "font {} is not in the data folder", key);
        return nullptr;
    }
    try {
        BitmapFont loaded = load_font(*file);
        if (mods_ != nullptr) {
            if (auto r = mods_->replacements().font(key, loaded, mods::parse_font_metrics)) {
                loaded = std::move(*r);
            }
        }
        return (fonts_[key] = std::make_unique<BitmapFont>(std::move(loaded))).get();
    } catch (const std::exception& e) {
        failed_.push_back(key);
        add_error(file->label() + ": " + e.what());
        return nullptr;
    }
}

const TileDirectory* AssetCache::tile_directory() {
    if (tiles_) {
        return &*tiles_;
    }
    if (std::ranges::find(failed_, "TILE.DAT") != failed_.end()) {
        return nullptr;
    }
    const AssetFile* file = data_.find("TILE.DAT");
    if (file == nullptr) {
        failed_.emplace_back("TILE.DAT");
        OA4_LOG_WARN("viewer", "TILE.DAT is not in the data folder");
        return nullptr;
    }
    try {
        tiles_.emplace(read_tile_dat(FileSource(file->path)));
        return &*tiles_;
    } catch (const std::exception& e) {
        failed_.emplace_back("TILE.DAT");
        add_error(file->label() + ": " + e.what());
        return nullptr;
    }
}

const SpriteSheet* AssetCache::sheet(std::size_t index) {
    if (const auto it = sheets_.find(index); it != sheets_.end()) {
        return it->second.get();
    }
    const std::string key = std::format("T{:02}.X32", index + 1);
    if (std::ranges::find(failed_, key) != failed_.end()) {
        return nullptr;
    }
    const AssetFile* file = data_.find(key);
    if (file == nullptr) {
        failed_.push_back(key);
        OA4_LOG_WARN("viewer", "{} is not in the data folder", key);
        return nullptr;
    }
    try {
        return (sheets_[index] = std::make_unique<SpriteSheet>(index, FileSource(file->path))).get();
    } catch (const std::exception& e) {
        failed_.push_back(key);
        add_error(file->label() + ": " + e.what());
        return nullptr;
    }
}

void AssetCache::replace_image(const AssetFile& file, LoadedImage& image) {
    if (mods_ == nullptr) {
        return;
    }
    const Palette& palette = image.own_palette ? *image.own_palette : palettes_[default_palette_for(file)].palette;
    std::size_t owner = 0;
    if (auto r = mods_->replacements().picture(file.key, image.image, palette)) {
        owner = r->source.layer_index;
        image.image = std::move(r->image);
        image.info += " [replaced by " + r->source.to_string() + "]";
    }
    // HD art (D6 (b)) is checked against the original here (logged, counted in the self test); the viewer shows 1x.
    for (std::int32_t k = formats::kMinArtScale; k <= formats::kMaxArtScale; ++k) {
        if (auto r = mods_->replacements().hd_picture(file.key, image.image, palette, k, owner)) {
            image.info += std::format(" [{}x art by {}]", k, r->source.to_string());
        }
    }
}

void AssetCache::replace_sprite(std::size_t sprite_id, Sprite& sprite) {
    if (mods_ == nullptr || sprite.image.pixels.empty()) {
        return;
    }
    const Palette& palette = palettes_[default_map_palette()].palette;
    std::size_t owner = 0;
    if (auto r = mods_->replacements().sprite(sprite_id, sprite, palette)) {
        owner = r->source.layer_index;
        sprite.image = std::move(r->image);
    }
    for (std::int32_t k = formats::kMinArtScale; k <= formats::kMaxArtScale; ++k) {
        static_cast<void>(mods_->replacements().hd_sprite(sprite_id, sprite, palette, k, owner));  // checked, logged
    }
}

void AssetCache::replace_sound(const AssetFile& file, PcmSound& sound, std::string& info) {
    if (mods_ == nullptr) {
        return;
    }
    if (auto r = mods_->replacements().sound(file.key)) {
        sound = std::move(r->sound);
        info = "replaced by " + r->source.to_string();
    }
}

PcmSound AssetCache::sound(const AssetFile& file) {
    PcmSound s = load_sound(file);
    std::string info;
    replace_sound(file, s, info);
    return s;
}

BitmapFont AssetCache::font_file(const AssetFile& file) {
    BitmapFont f = load_font(file);
    if (mods_ != nullptr) {
        if (auto r = mods_->replacements().font(file.key, f, mods::parse_font_metrics)) {
            return std::move(*r);
        }
    }
    return f;
}

void AssetCache::replace_texts(const AssetFile& file, A4Fmt& fmt) {
    static_cast<void>(file);
    if (mods_ != nullptr) {
        static_cast<void>(mods_->texts().apply(fmt));
    }
}

void AssetCache::replace_texts(const AssetFile& file, MessageTable& table) {
    if (mods_ != nullptr) {
        static_cast<void>(mods_->texts().apply(file.key, table));
    }
}

std::size_t SelfTestReport::failed_total() const noexcept {
    std::size_t n = 0;
    for (const Row& r : rows) {
        n += r.failed;
    }
    return n;
}

namespace {

// Every sprite of every sheet through the directory, full and half size; failures go to the report.
void check_sprites(AssetCache& cache, SelfTestReport& report) {
    const TileDirectory* dir = cache.tile_directory();
    if (dir == nullptr) {
        return;
    }
    report.sprites_non_empty = dir->non_empty_count();
    for (std::size_t sheet = 0; sheet < kSpriteCount / kSpritesPerSheet; ++sheet) {
        const SpriteSheet* s = cache.sheet(sheet);
        if (s == nullptr) {
            continue;
        }
        for (std::size_t id = sheet * kSpritesPerSheet; id < (sheet + 1) * kSpritesPerSheet; ++id) {
            try {
                Sprite sprite = s->sprite(*dir, id);
                cache.replace_sprite(id, sprite);
                static_cast<void>(shrink_half(sprite, 0));
                static_cast<void>(shrink_half(sprite, 1));
                ++report.sprites_loaded;
            } catch (const std::exception& e) {
                OA4_LOG_ERROR("viewer", "{}", e.what());
                report.failures.emplace_back(e.what());
            }
        }
    }
    for (const std::string& e : cache.errors()) {
        report.failures.push_back(e);
    }
}

}  // namespace

SelfTestReport run_selftest(const DataSet& data, ModAssets* mods) {
    OA4_LOG_SCOPE("run_selftest", "root={} mods={}", data.root().string(), mods != nullptr);
    SelfTestReport report;
    AssetCache cache(data, mods);  // palettes and fonts (with their replacements)
    std::size_t text_replacements = 0;
    const auto row_for = [&](AssetKind kind) -> SelfTestReport::Row& {
        auto it = std::ranges::find(report.rows, kind, &SelfTestReport::Row::kind);
        if (it == report.rows.end()) {
            report.rows.push_back({kind, 0, 0});
            it = report.rows.end() - 1;
        }
        return *it;
    };
    for (const AssetFile& f : data.files()) {
        if (f.kind == AssetKind::other) {
            continue;
        }
        SelfTestReport::Row& row = row_for(f.kind);
        OA4_LOG_DEBUG("viewer", "self test: {}", f.path.string());
        try {
            switch (f.kind) {
                case AssetKind::image_256:
                case AssetKind::image_lbm: {
                    LoadedImage image = load_image(f);
                    cache.replace_image(f, image);
                    break;
                }
                case AssetKind::palette_col:
                    static_cast<void>(read_col(FileSource(f.path)));
                    break;
                case AssetKind::palette_pal:
                    static_cast<void>(read_pal(FileSource(f.path)));
                    break;
                case AssetKind::sprite_sheet: {
                    const auto index = static_cast<std::size_t>(f.key[2] - '1');
                    static_cast<void>(SpriteSheet(index, FileSource(f.path)));
                    break;
                }
                case AssetKind::tile_directory:
                    static_cast<void>(read_tile_dat(FileSource(f.path)));
                    break;
                case AssetKind::font_m16:
                case AssetKind::font_m08: {
                    const BitmapFont font = load_font(f);
                    static_cast<void>(render_text(font, " !0AZ[]^_", {}));
                    if (const BitmapFont* used = cache.font(f.key)) {
                        static_cast<void>(render_text(*used, " !0AZ[]^_", {}));
                    }
                    break;
                }
                case AssetKind::layout_fmt: {
                    A4Fmt fmt = load_fmt(f);
                    text_replacements += mods != nullptr ? mods->texts().apply(fmt) : 0;
                    break;
                }
                case AssetKind::messages_dial:
                case AssetKind::messages_pname: {
                    MessageTable table = load_messages(f);
                    text_replacements += mods != nullptr ? mods->texts().apply(f.key, table) : 0;
                    break;
                }
                case AssetKind::sound_voc:
                case AssetKind::sound_flac: {
                    PcmSound sound = load_sound(f);
                    std::string info;
                    cache.replace_sound(f, sound, info);
                    break;
                }
                case AssetKind::other:
                    break;
            }
            ++row.ok;
        } catch (const std::exception& e) {
            ++row.failed;
            OA4_LOG_ERROR("viewer", "{}: {}", f.label(), e.what());
            report.failures.push_back(f.label() + ": " + e.what());
        }
    }
    const std::size_t before = report.failures.size();
    check_sprites(cache, report);
    // Sprite failures are counted in the sprite row so failed_total() stays the sum of the rows.
    if (report.failures.size() > before) {
        row_for(AssetKind::sprite_sheet).failed += report.failures.size() - before;
    }
    std::ranges::sort(report.rows, {}, &SelfTestReport::Row::kind);
    if (mods != nullptr) {
        report.mod_replacements = mods->replacements().used() + text_replacements;
        report.mod_rejections = mods->rejected();
    }
    return report;
}

}  // namespace oa4::viewer
