#include "oa4/app/hd_layers.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <optional>

#include "oa4/core/log.hpp"
#include "oa4/ui/map_layout.hpp"

namespace oa4::app {
namespace {

render::Rect clip_to(render::Rect r, render::Size size) noexcept {
    const std::int32_t x0 = std::max(r.x, 0);
    const std::int32_t y0 = std::max(r.y, 0);
    const std::int32_t x1 = std::min(r.x + r.w, size.w);
    const std::int32_t y1 = std::min(r.y + r.h, size.h);
    return x0 < x1 && y0 < y1 ? render::Rect{x0, y0, x1 - x0, y1 - y0} : render::Rect{};
}

bool in_any(std::span<const render::Rect> areas, render::Point p) noexcept {
    return std::ranges::any_of(areas, [p](const render::Rect& r) { return r.contains(p); });
}

}  // namespace

void HdComposer::compose(const render::Framebuffer8& canvas, const HdFrame& frame, const FramePalettes& palettes,
                         render::Rgba32Image& out) {
    hd_pixels_ = 0;
    gpu_ = {};
    ui_change_ = {.base_version = ui_out_, .full = false, .rect = {}};
    // flatten() knows what changed only from one compose() to the next.
    if (!flattened_) {
        flat_all_ = true;
    }
    flattened_ = false;
    std::vector<render::PaletteRegion> regions;
    if (palettes.window != nullptr) {
        for (const render::Rect& r : palettes.window_areas) {
            regions.push_back({.rect = r, .palette = palettes.window});
        }
    }
    if (palettes.base == nullptr) {
        return;
    }
    // The vanilla conversion first: without layers this is the whole result.
    render::to_rgba32(canvas, *palettes.base, regions, out);

    const bool window_on = palettes.window != nullptr;
    // The window palette areas decide which pixels the window palette applies to (the GPU planes' selector byte).
    const bool areas_changed =
        !have_last_ || last_window_on_ != window_on || (window_on && last_areas_ != palettes.window_areas);
    const bool palette_changed =
        !have_last_ || last_base_ != *palettes.base || last_window_on_ != window_on ||
        (window_on && (last_window_ != *palettes.window || last_areas_ != palettes.window_areas));
    if (palette_changed) {
        flat_all_ = true;
        have_last_ = true;
        last_base_ = *palettes.base;
        last_window_on_ = window_on;
        last_window_ = window_on ? *palettes.window : formats::Palette{};
        last_areas_ = window_on ? palettes.window_areas : std::vector<render::Rect>{};
    }

    ui::LayerPlane* plane = frame.plane;
    frame_plane_ = plane;
    if (plane == nullptr || art_ == nullptr || plane->size() != canvas.size()) {
        flat_all_ = flat_all_ || map_on_ || pictures_on_;
        map_on_ = false;
        pictures_on_ = false;
        return;
    }

    // Map layer: converted again when the map picture or the palettes changed.
    const HdMapLayer& m = frame.map;
    const bool map_was_on = map_on_;
    map_on_ = m.canvas != nullptr && m.snapshot != nullptr && m.reference != nullptr && m.canvas->scale() > 1;
    if (gpu_map_ && map_on_) {
        // The GPU takes the map layer: it needs the planes (what changed since the last version it was given) and
        // follows palette changes by itself. map_rgba_ is not kept up to date.
        gpu_.canvas = m.canvas;
        gpu_.reference = m.reference;
        gpu_.view = m.magnifier.view;
        gpu_.version = m.version;
        gpu_.base_version = map_version_;
        if (m.version != map_version_ || !gpu_have_ || gpu_size_ != m.canvas->size()) {
            render::HdMapChanges changes{.all = true};
            if (gpu_have_ && gpu_size_ == m.canvas->size() && m.history != nullptr) {
                changes = m.history->changes_since(map_version_);
            }
            gpu_.full = changes.all || changes.shift != render::Point{};
            if (!gpu_.full) {
                gpu_.rects = std::move(changes.rects);
            }
            map_version_ = m.version;
            gpu_have_ = true;
            gpu_size_ = m.canvas->size();
            map_cpu_stale_ = true;
        } else {
            gpu_.full = false;
        }
        flat_all_ = true;  // flatten() (the CPU path) draws everything again when it is used next
    } else if (map_on_) {
        gpu_have_ = false;
    }
    const bool map_palette_changed =
        map_palette_ != *palettes.base || map_reference_ != m.reference || (map_on_ && map_cpu_stale_);
    if (map_on_ && !gpu_.canvas &&
        (m.version != map_version_ || map_palette_changed || map_rgba_.size != m.canvas->size())) {
        // Only what changed since the converted version (moved along when the view scrolled), when that is known.
        render::HdMapChanges changes{.all = true};
        if (!map_palette_changed && map_rgba_.size == m.canvas->size() && m.history != nullptr) {
            changes = m.history->changes_since(map_version_);
        }
        if (changes.all) {
            render::to_rgba32(*m.canvas, *palettes.base, *m.reference, {}, map_rgba_);
            map_palette_ = *palettes.base;
            map_reference_ = m.reference;
            map_cpu_stale_ = false;
        } else {
            render::shift(map_rgba_, changes.shift);
            render::to_rgba32_part(*m.canvas, *palettes.base, *m.reference, changes.rects, map_rgba_);
        }
        // The window picture: the whole view when it moved, else the canvas pixels of the changed HD pixels.
        if (changes.all || changes.shift != render::Point{}) {
            flat_dirty_.push_back(m.magnifier.view);
        } else {
            const std::int32_t f = m.magnifier.scale();
            const std::int32_t k = m.canvas->scale();
            const render::Rect v = m.magnifier.view;
            for (const render::Rect& r : changes.rects) {
                const std::int32_t x0 = v.x + r.x * f / k;
                const std::int32_t y0 = v.y + r.y * f / k;
                const std::int32_t x1 = v.x + ((r.x + r.w) * f + k - 1) / k;
                const std::int32_t y1 = v.y + ((r.y + r.h) * f + k - 1) / k;
                flat_dirty_.push_back(render::intersect({x0, y0, x1 - x0, y1 - y0}, v));
            }
        }
        map_version_ = m.version;
        ++map_out_;
    }
    if (map_on_ != map_was_on || (map_on_ && (map_magnifier_ != m.magnifier || map_scale_ != m.canvas->scale()))) {
        flat_all_ = true;
    }
    map_magnifier_ = m.magnifier;
    map_scale_ = map_on_ ? m.canvas->scale() : 1;

    // Picture layer: the HD art per tag for this frame.
    const std::int32_t k = frame.picture_scale;
    by_tag_.assign(plane->placement_count() + 2, {});
    bool any_picture = false;
    frame_canvas_ = &canvas;
    if (k > 1) {
        for (std::size_t tag = 2; tag < by_tag_.size(); ++tag) {
            const ui::PicturePlacement* pl = plane->placement(static_cast<std::uint16_t>(tag));
            if (pl != nullptr && pl->image != nullptr) {
                by_tag_[tag] = art_->hd_picture(*pl->image, k);
                any_picture = any_picture || by_tag_[tag].image != nullptr;
            }
        }
    }
    const render::Size ui_size{canvas.width() * k, canvas.height() * k};
    // The planes depend on the pictures and on where the window palette applies, not on the palettes themselves.
    bool as_planes = gpu_pictures_on_ && any_picture && gpu_.canvas != nullptr;  // the GPU path needs the GPU map
    if (as_planes && art_generation_ != art_->generation()) {
        pic_refs_.clear();  // ids of the references are valid within one art generation
    }
    if (as_planes) {
        for (const ArtSource::HdPicture& hp : by_tag_) {
            if (hp.image != nullptr && hp.image->true_colour() && hp.reference != nullptr &&
                reference_id(hp.reference) < 0) {
                as_planes = false;  // more references than the GPU table has rows
                break;
            }
        }
    }
    if (as_planes) {
        pic_cpu_stale_ = true;  // ui_rgba_ is not kept up to date while the GPU has the layer
    }
    if (any_picture) {
        const bool plane_size_changed =
            as_planes ? pic_idx_.size() != static_cast<std::size_t>(ui_size.w) * static_cast<std::size_t>(ui_size.h)
                      : ui_rgba_.size != ui_size;
        const bool full = !pictures_on_ || ui_scale_ != k || plane_size_changed ||
                          (as_planes ? areas_changed : palette_changed) || as_planes != gpu_pictures_ ||
                          (!as_planes && pic_cpu_stale_) || art_generation_ != art_->generation() ||
                          plane != last_plane_ || plane->generation() != plane_generation_;
        const render::Rect dirty =
            full ? render::Rect{0, 0, canvas.width(), canvas.height()} : clip_to(plane->take_dirty(), canvas.size());
        if (full) {
            if (as_planes) {
                pic_idx_.assign(static_cast<std::size_t>(ui_size.w) * static_cast<std::size_t>(ui_size.h), 0);
                pic_col_.assign(pic_idx_.size(), 0);
            } else {
                ui_rgba_.size = ui_size;
                ui_rgba_.bytes.assign(static_cast<std::size_t>(ui_size.w) * static_cast<std::size_t>(ui_size.h) * 4, 0);
                pic_cpu_stale_ = false;
            }
            static_cast<void>(plane->take_dirty());
            flat_all_ = true;
        }
        ui_scale_ = k;
        art_generation_ = art_->generation();
        last_plane_ = plane;
        plane_generation_ = plane->generation();
        gpu_pictures_ = as_planes;
        if (as_planes) {
            flat_all_ = true;  // flatten() (the CPU path) draws everything again when it is used next
        }
        if (!dirty.empty()) {
            build_pictures(canvas, *plane, palettes, dirty, full, as_planes);
            ++ui_out_;
            ui_change_.full = full;
            ui_change_.rect = {dirty.x * k, dirty.y * k, dirty.w * k, dirty.h * k};
        }
    } else {
        gpu_pictures_ = false;
        static_cast<void>(plane->take_dirty());
    }
    if (pictures_on_ != any_picture) {
        flat_all_ = true;
    }
    pictures_on_ = any_picture;
    if (!map_on_ && !pictures_on_) {
        return;
    }

    // Alpha 0 where a layer shows: the tag's layer drew the pixel and the canvas still shows what it drew.
    const auto tags = plane->tags();
    const auto px = canvas.pixels();
    const auto w = static_cast<std::size_t>(canvas.width());
    const render::Rect view = m.magnifier.view;
    const std::int32_t factor = m.magnifier.scale();
    for (std::int32_t y = 0; y < canvas.height(); ++y) {
        const std::size_t row = static_cast<std::size_t>(y) * w;
        const std::uint16_t* trow = tags.data() + row;
        const std::uint8_t* prow = px.data() + row;
        std::uint8_t* orow = out.bytes.data() + row * 4;
        const bool map_row = map_on_ && y >= view.y && y < view.y + view.h;
        // The snapshot row of this canvas row (the magnified view repeats each source row `factor` times).
        const std::int32_t snap_y = factor > 1 ? m.magnifier.to_source({view.x, y}).y : y - view.y;
        const std::uint8_t* srow = map_row && snap_y >= 0 && snap_y < m.snapshot->height()
                                       ? m.snapshot->pixels().data() + static_cast<std::size_t>(snap_y) *
                                                                           static_cast<std::size_t>(m.snapshot->width())
                                       : nullptr;
        std::uint16_t last_tag = ui::kNoTag;
        const ui::PicturePlacement* pl = nullptr;
        std::int32_t pic_y = -1;  // picture row of this canvas row for `pl`; -1 = none
        // The unmagnified map part of the row (most of the screen) in a tight loop; the rest pixel by pixel.
        std::int32_t fast0 = 0;
        std::int32_t fast1 = 0;
        if (srow != nullptr && factor == 1) {
            fast0 = std::max(view.x, 0);
            fast1 = std::min({view.x + view.w, canvas.width(), view.x + m.snapshot->width()});
        }
        for (std::int32_t x = 0; x < canvas.width(); ++x) {
            if (x == fast0 && fast0 < fast1) {
                const std::uint8_t* s = srow - view.x;
                // Eight pixels at a time while all eight are map pixels: a byte of (snapshot ^ canvas) is zero
                // where the canvas still shows the map (exact zero-byte test, no carries between bytes).
                constexpr std::uint64_t kMapTags = 0x0001000100010001ULL * ui::kMapTag;
                constexpr std::uint64_t kLow7 = 0x7F7F7F7F7F7F7F7FULL;
                for (; x + 8 <= fast1; x += 8) {
                    std::array<std::uint64_t, 2> t{};
                    std::memcpy(t.data(), trow + x, 16);
                    if (t[0] != kMapTags || t[1] != kMapTags) {
                        break;
                    }
                    std::uint64_t a = 0;
                    std::uint64_t b = 0;
                    std::memcpy(&a, s + x, 8);
                    std::memcpy(&b, prow + x, 8);
                    const std::uint64_t d = a ^ b;
                    const std::uint64_t zero = ~(((d & kLow7) + kLow7) | d | kLow7);  // 0x80 in each equal byte
                    hd_pixels_ += static_cast<std::size_t>(std::popcount(zero));
                    std::uint8_t* o = orow + static_cast<std::size_t>(x) * 4 + 3;
                    for (int i = 0; i < 8; ++i, o += 4) {
                        *o = ((zero >> (8 * i + 7)) & 1U) != 0 ? 0 : 0xFF;
                    }
                }
                for (; x < fast1 && trow[x] == ui::kMapTag; ++x) {
                    const bool same = s[x] == prow[x];
                    orow[static_cast<std::size_t>(x) * 4 + 3] = same ? 0 : 0xFF;
                    hd_pixels_ += same ? 1U : 0U;
                }
                if (x >= canvas.width()) {
                    break;
                }
                if (x < fast1) {
                    fast0 = x + 1;  // a pixel with another tag: handled below, the tight loop goes on after it
                }
            }
            const std::uint16_t tag = trow[x];
            if (tag == ui::kNoTag) {
                continue;
            }
            bool shown = false;
            if (tag == ui::kMapTag) {
                if (srow != nullptr && x >= view.x && x < view.x + view.w) {
                    const std::int32_t sx = factor > 1 ? m.magnifier.to_source({x, y}).x : x - view.x;
                    shown = sx >= 0 && sx < m.snapshot->width() && srow[sx] == prow[x];
                }
            } else {
                if (tag != last_tag) {
                    last_tag = tag;
                    pl = tag < by_tag_.size() && by_tag_[tag].image != nullptr ? plane->placement(tag) : nullptr;
                    pic_y = pl != nullptr
                                ? ui::extension_source(y - pl->at.y, static_cast<std::int32_t>(pl->image->height),
                                                       pl->extra.h, pl->split.y, pl->source.y)
                                : -1;
                }
                if (pic_y >= 0) {
                    const std::int32_t sx =
                        ui::extension_source(x - pl->at.x, static_cast<std::int32_t>(pl->image->width), pl->extra.w,
                                             pl->split.x, pl->source.x);
                    shown = sx >= 0 && pl->image->pixels[static_cast<std::size_t>(pic_y) * pl->image->width +
                                                         static_cast<std::size_t>(sx)] == prow[x];
                }
            }
            if (shown) {
                orow[static_cast<std::size_t>(x) * 4 + 3] = 0;
                ++hd_pixels_;
            }
        }
    }
}

void HdComposer::ensure_map_cpu() {
    if (!map_cpu_stale_ || !map_on_ || gpu_.canvas == nullptr || gpu_.reference == nullptr) {
        return;
    }
    render::to_rgba32(*gpu_.canvas, last_base_, *gpu_.reference, {}, map_rgba_);
    map_palette_ = last_base_;
    map_reference_ = gpu_.reference;
    map_cpu_stale_ = false;
    flat_all_ = true;
    ++map_out_;
}

int HdComposer::reference_id(const formats::Palette* reference) {
    for (std::size_t i = 0; i < pic_refs_.size(); ++i) {
        if (pic_refs_[i] == reference) {
            return static_cast<int>(i);
        }
    }
    if (pic_refs_.size() >= 32) {
        return -1;
    }
    pic_refs_.push_back(reference);
    return static_cast<int>(pic_refs_.size() - 1);
}

HdComposer::GpuPictures HdComposer::gpu_pictures() const noexcept {
    if (!gpu_pictures_) {
        return {};
    }
    return {.on = true,
            .size = {frame_canvas_ != nullptr ? frame_canvas_->width() * ui_scale_ : 0,
                     frame_canvas_ != nullptr ? frame_canvas_->height() * ui_scale_ : 0},
            .indices = pic_idx_,
            .colours = pic_col_,
            .version = ui_out_,
            .change = ui_change_,
            .base = &last_base_,
            .window = last_window_on_ ? &last_window_ : nullptr,
            .references = pic_refs_};
}

void HdComposer::ensure_pictures_cpu() {
    if (!pic_cpu_stale_ || !pictures_on_ || frame_canvas_ == nullptr || frame_plane_ == nullptr) {
        return;
    }
    const std::int32_t k = ui_scale_;
    const render::Size ui_size{frame_canvas_->width() * k, frame_canvas_->height() * k};
    ui_rgba_.size = ui_size;
    ui_rgba_.bytes.assign(static_cast<std::size_t>(ui_size.w) * static_cast<std::size_t>(ui_size.h) * 4, 0);
    const FramePalettes palettes{
        .base = &last_base_, .window = last_window_on_ ? &last_window_ : nullptr, .window_areas = last_areas_};
    // The plane is the one of the last compose(); the tags it holds are what the planes were built from.
    build_pictures(*frame_canvas_, *frame_plane_, palettes, {0, 0, frame_canvas_->width(), frame_canvas_->height()},
                   true, false);
    pic_cpu_stale_ = false;
    flat_all_ = true;
    ++ui_out_;
}

void HdComposer::build_pictures(const render::Framebuffer8& canvas, const ui::LayerPlane& plane,
                                const FramePalettes& palettes, render::Rect rect, bool full, bool planes) {
    const std::int32_t k = ui_scale_;
    const auto tags = plane.tags();
    const auto w = static_cast<std::size_t>(canvas.width());
    const auto out_w = static_cast<std::size_t>(planes ? canvas.width() * k : ui_rgba_.size.w);
    const std::span<const render::Rect> areas = palettes.window != nullptr
                                                    ? std::span<const render::Rect>(palettes.window_areas)
                                                    : std::span<const render::Rect>{};
    // A pixel whose tag is the one it had at the last build shows the same: with the same palettes, art and plane
    // generation (all of which make `full`) the tag decides the picture pixel.
    if (full || last_tags_.size() != tags.size()) {
        last_tags_.assign(tags.begin(), tags.end());
        full = true;
    }
    std::vector<render::TrueColourLookup> lookups;  // per (palette, reference) pair met in this build
    const auto lookup = [&lookups](const formats::Palette& now, const formats::Palette& ref) {
        for (render::TrueColourLookup& l : lookups) {
            if (&l.now() == &now && &l.reference() == &ref) {
                return &l;
            }
        }
        return &lookups.emplace_back(now, ref);
    };
    for (std::int32_t y = rect.y; y < rect.y + rect.h; ++y) {
        std::int32_t run = -1;  // first changed pixel of the current run in this row
        for (std::int32_t x = rect.x; x <= rect.x + rect.w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x);
            const bool redo = x < rect.x + rect.w && (full || tags[i] != last_tags_[i]);
            if (!redo) {
                if (run >= 0) {
                    flat_dirty_.push_back({run, y, x - run, 1});
                    run = -1;
                }
                continue;
            }
            run = run < 0 ? x : run;
            const std::uint16_t tag = tags[i];
            last_tags_[i] = tag;
            const ArtSource::HdPicture* art =
                tag >= 2 && tag < by_tag_.size() && by_tag_[tag].image != nullptr ? &by_tag_[tag] : nullptr;
            std::optional<render::Point> s;
            if (art != nullptr) {
                s = plane.source_pixel(tag, {x, y});
            }
            const bool window_px = !areas.empty() && in_any(areas, {x, y});
            const formats::Palette& pal = window_px ? *palettes.window : *palettes.base;
            render::TrueColourLookup* tc = !planes && s && art->image->true_colour() && art->reference != nullptr
                                               ? lookup(pal, *art->reference)
                                               : nullptr;
            const int ref_id = s && art->image->true_colour() && art->reference != nullptr && planes
                                   ? reference_id(art->reference)
                                   : -1;
            for (std::int32_t v = 0; v < k; ++v) {
                if (planes) {
                    const std::size_t at =
                        static_cast<std::size_t>(y * k + v) * out_w + static_cast<std::size_t>(x * k);
                    for (std::int32_t u = 0; u < k; ++u) {
                        if (!s) {
                            pic_idx_[at + static_cast<std::size_t>(u)] = 0;
                            pic_col_[at + static_cast<std::size_t>(u)] = 0;
                            continue;
                        }
                        const formats::HdImage& hd = *art->image;
                        const std::size_t hi =
                            static_cast<std::size_t>(s->y * k + v) * hd.width + static_cast<std::size_t>(s->x * k + u);
                        std::uint32_t sel = 0x80U | (window_px ? 0x40U : 0U);
                        std::uint32_t rgb = 0;
                        if (ref_id >= 0 && hd.colours[hi] != 0) {
                            sel |= 0x20U | static_cast<std::uint32_t>(ref_id);
                            rgb = hd.colours[hi] & 0xFFFFFFU;
                        }
                        pic_idx_[at + static_cast<std::size_t>(u)] = hd.indices[hi];
                        pic_col_[at + static_cast<std::size_t>(u)] = (sel << 24U) | rgb;
                    }
                    continue;
                }
                std::uint8_t* o = ui_rgba_.bytes.data() +
                                  ((static_cast<std::size_t>(y * k + v)) * out_w + static_cast<std::size_t>(x * k)) * 4;
                for (std::int32_t u = 0; u < k; ++u, o += 4) {
                    if (!s) {
                        o[3] = 0;
                        continue;
                    }
                    const formats::HdImage& hd = *art->image;
                    const std::size_t hi =
                        static_cast<std::size_t>(s->y * k + v) * hd.width + static_cast<std::size_t>(s->x * k + u);
                    const std::uint8_t index = hd.indices[hi];
                    formats::Rgb c = pal.colors[index];
                    if (tc != nullptr && hd.colours[hi] != 0) {
                        c = tc->colour(index, formats::unpack_true_colour(hd.colours[hi]));
                    }
                    o[0] = c.r;
                    o[1] = c.g;
                    o[2] = c.b;
                    o[3] = 0xFF;
                }
            }
        }
    }
}

const render::Rgba32Image& HdComposer::flatten(const render::Rgba32Image& canvas, std::int32_t scale,
                                               std::vector<render::Rect>& changed) {
    changed.clear();
    const render::Size cs = canvas.size;
    const std::int32_t s = std::max(scale, 1);
    const render::Size size{cs.w * s, cs.h * s};
    const std::size_t canvas_bytes = static_cast<std::size_t>(cs.w) * static_cast<std::size_t>(cs.h) * 4;
    bool all = flat_all_ || flat_scale_ != s || flat_.size != size || last_canvas_.size() != canvas_bytes ||
               canvas.bytes.size() != canvas_bytes;
    if (canvas.bytes.size() != canvas_bytes) {
        OA4_LOG_ERROR("app", "HD flatten: canvas {}x{} has {} bytes", cs.w, cs.h, canvas.bytes.size());
        return flat_;
    }
    if (flat_.size != size) {
        flat_.size = size;
        flat_.bytes.assign(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 4, 0);
    }
    flat_scale_ = s;
    flat_all_ = false;
    flattened_ = true;

    // Dirty tiles of the canvas: every pixel whose RGBA (colour or alpha) changed, and what the layers redrew.
    const std::int32_t cols = (cs.w + kFlatTile - 1) / kFlatTile;
    const std::int32_t rows = (cs.h + kFlatTile - 1) / kFlatTile;
    flat_tiles_.assign(static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows), all ? 1 : 0);
    const auto mark = [&](render::Rect r) {
        r = render::intersect(r, {0, 0, cs.w, cs.h});
        if (r.empty()) {
            return;
        }
        for (std::int32_t ty = r.y / kFlatTile; ty <= (r.y + r.h - 1) / kFlatTile; ++ty) {
            for (std::int32_t tx = r.x / kFlatTile; tx <= (r.x + r.w - 1) / kFlatTile; ++tx) {
                flat_tiles_[static_cast<std::size_t>(ty) * static_cast<std::size_t>(cols) +
                            static_cast<std::size_t>(tx)] = 1;
            }
        }
    };
    if (all) {
        last_canvas_ = canvas.bytes;
    } else {
        for (const render::Rect& r : flat_dirty_) {
            mark(r);
        }
        const std::size_t pitch = canvas.pitch();
        for (std::int32_t y = 0; y < cs.h; ++y) {
            const std::uint8_t* now = canvas.bytes.data() + static_cast<std::size_t>(y) * pitch;
            std::uint8_t* before = last_canvas_.data() + static_cast<std::size_t>(y) * pitch;
            if (std::memcmp(now, before, pitch) == 0) {
                continue;
            }
            for (std::int32_t tx = 0; tx < cols; ++tx) {
                const std::size_t at = static_cast<std::size_t>(tx) * kFlatTile * 4;
                const std::size_t n = static_cast<std::size_t>(std::min(kFlatTile, cs.w - tx * kFlatTile)) * 4;
                if (std::memcmp(now + at, before + at, n) != 0) {
                    std::memcpy(before + at, now + at, n);
                    flat_tiles_[static_cast<std::size_t>(y / kFlatTile) * static_cast<std::size_t>(cols) +
                                static_cast<std::size_t>(tx)] = 1;
                }
            }
        }
    }
    flat_dirty_.clear();

    // Draw the dirty tiles, in runs per tile row.
    for (std::int32_t ty = 0; ty < rows; ++ty) {
        std::int32_t run = -1;
        for (std::int32_t tx = 0; tx <= cols; ++tx) {
            const bool dirty = tx < cols && flat_tiles_[static_cast<std::size_t>(ty) * static_cast<std::size_t>(cols) +
                                                        static_cast<std::size_t>(tx)] != 0;
            if (dirty && run < 0) {
                run = tx;
            } else if (!dirty && run >= 0) {
                const render::Rect r = render::intersect(
                    {run * kFlatTile, ty * kFlatTile, (tx - run) * kFlatTile, kFlatTile}, {0, 0, cs.w, cs.h});
                flatten_rect(canvas, r);
                changed.push_back({r.x * s, r.y * s, r.w * s, r.h * s});
                run = -1;
            }
        }
    }
    return flat_;
}

void HdComposer::flatten_rect(const render::Rgba32Image& canvas, render::Rect r) {
    static_assert(std::endian::native == std::endian::little, "RGBA32 pixels are read as little-endian words");
    constexpr std::uint32_t kOpaque = 0xFF000000U;  // the alpha byte of an RGBA32 pixel read as a uint32
    const std::int32_t s = flat_scale_;
    const auto out_w = static_cast<std::size_t>(flat_.size.w);
    // Map layer: window pixels per HD pixel, and the view in window pixels; picture layer: window pixels per HD pixel.
    const render::Rect v = map_magnifier_.view;
    const std::int32_t map_px = map_on_ ? std::max(s * map_magnifier_.scale() / map_scale_, 1) : 1;
    const render::Rect map_clip{v.x * s, v.y * s, v.w * s, v.h * s};
    const std::int32_t pic_px = pictures_on_ ? std::max(s / ui_scale_, 1) : 1;
    // Per window column of `r`: the picture layer's column, and the map layer's (-1: outside the view or the image).
    const std::int32_t wx0 = r.x * s;
    const auto n = static_cast<std::size_t>(r.w) * static_cast<std::size_t>(s);
    flat_pic_cols_.resize(n);
    flat_map_cols_.resize(n);
    for (std::size_t j = 0; j < n; ++j) {
        const std::int32_t x = wx0 + static_cast<std::int32_t>(j);
        flat_pic_cols_[j] = x / pic_px;
        const std::int32_t hx = x >= map_clip.x && x < map_clip.x + map_clip.w ? (x - map_clip.x) / map_px : -1;
        flat_map_cols_[j] = map_on_ && hx < map_rgba_.size.w ? hx : -1;
    }
    const auto word = [](const std::uint8_t* row, std::int32_t x) {
        std::uint32_t c = 0;
        std::memcpy(&c, row + static_cast<std::size_t>(x) * 4, 4);
        return c;
    };
    const bool have_tags = frame_plane_ != nullptr && frame_plane_->size() == canvas.size;
    for (std::int32_t cy = r.y; cy < r.y + r.h; ++cy) {
        const std::uint8_t* in = canvas.bytes.data() + static_cast<std::size_t>(cy) * canvas.pitch();
        const std::uint16_t* tags =
            have_tags
                ? frame_plane_->tags().data() + static_cast<std::size_t>(cy) * static_cast<std::size_t>(canvas.size.w)
                : nullptr;
        for (std::int32_t v_row = 0; v_row < s; ++v_row) {
            const std::int32_t y = cy * s + v_row;
            // What shows under a transparent canvas pixel: the picture layer where it has a picture, else the map
            // layer inside the view, else the black background.
            const std::uint8_t* pic_row =
                pictures_on_ ? ui_rgba_.bytes.data() + static_cast<std::size_t>(y / pic_px) * ui_rgba_.pitch()
                             : nullptr;
            const std::int32_t hy = y >= map_clip.y && y < map_clip.y + map_clip.h ? (y - map_clip.y) / map_px : -1;
            const std::uint8_t* map_row =
                map_on_ && hy >= 0 && hy < map_rgba_.size.h
                    ? map_rgba_.bytes.data() + static_cast<std::size_t>(hy) * map_rgba_.pitch()
                    : nullptr;
            std::uint8_t* o =
                flat_.bytes.data() + (static_cast<std::size_t>(y) * out_w + static_cast<std::size_t>(wx0)) * 4;
            std::size_t j = 0;
            for (std::int32_t cx = r.x; cx < r.x + r.w; ++cx) {
                const std::uint32_t c = word(in, cx);
                if ((c & kOpaque) != 0) {
                    for (std::int32_t u = 0; u < s; ++u, ++j, o += 4) {
                        std::memcpy(o, &c, 4);
                    }
                    continue;
                }
                // Transparent map pixels show the map layer (the picture layer is transparent there): with one
                // window pixel per HD pixel a run of them is a plain copy of the map row.
                if (map_row != nullptr && map_px == 1 && tags != nullptr && tags[cx] == ui::kMapTag &&
                    flat_map_cols_[j] >= 0) {
                    std::int32_t end = cx + 1;
                    while (end < r.x + r.w && (word(in, end) & kOpaque) == 0 && tags[end] == ui::kMapTag) {
                        ++end;
                    }
                    const auto run = static_cast<std::size_t>(end - cx) * static_cast<std::size_t>(s);
                    const std::int32_t first = flat_map_cols_[j];
                    if (flat_map_cols_[j + run - 1] == first + static_cast<std::int32_t>(run) - 1) {
                        std::memcpy(o, map_row + static_cast<std::size_t>(first) * 4, run * 4);
                        j += run;
                        o += run * 4;
                        cx = end - 1;
                        continue;
                    }
                }
                for (std::int32_t u = 0; u < s; ++u, ++j, o += 4) {
                    std::uint32_t p = pic_row != nullptr ? word(pic_row, flat_pic_cols_[j]) : 0U;
                    if ((p & kOpaque) == 0) {
                        p = map_row != nullptr && flat_map_cols_[j] >= 0 ? word(map_row, flat_map_cols_[j]) | kOpaque
                                                                         : kOpaque;
                    }
                    std::memcpy(o, &p, 4);
                }
            }
        }
    }
}

std::vector<PresentedLayer> HdComposer::layers(const render::Presentation& where) const {
    std::vector<PresentedLayer> out;
    const std::int32_t s = where.scale;
    if (s < 1 || where.smooth) {
        return out;
    }
    if (map_on_) {
        const render::Rect& v = map_magnifier_.view;
        const std::int32_t m = map_magnifier_.scale();
        const std::int32_t px = s * m / map_scale_;  // window pixels per HD pixel (map_scale_ divides s * m)
        out.push_back(
            {.image = &map_rgba_,
             .version = map_out_,
             .dest = {where.dest.x + v.x * s, where.dest.y + v.y * s, map_rgba_.size.w * px, map_rgba_.size.h * px},
             .clip = {where.dest.x + v.x * s, where.dest.y + v.y * s, v.w * s, v.h * s},
             .blend = false});
    }
    if (pictures_on_) {
        out.push_back({.image = &ui_rgba_, .version = ui_out_, .dest = where.dest, .clip = where.dest, .blend = true});
    }
    return out;
}

}  // namespace oa4::app
