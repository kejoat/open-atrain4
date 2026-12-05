#include "oa4/app/hd_layers.hpp"

#include <algorithm>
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
    const bool palette_changed =
        !have_last_ || last_base_ != *palettes.base || last_window_on_ != window_on ||
        (window_on && (last_window_ != *palettes.window || last_areas_ != palettes.window_areas));
    if (palette_changed) {
        have_last_ = true;
        last_base_ = *palettes.base;
        last_window_on_ = window_on;
        last_window_ = window_on ? *palettes.window : formats::Palette{};
        last_areas_ = window_on ? palettes.window_areas : std::vector<render::Rect>{};
    }

    ui::LayerPlane* plane = frame.plane;
    if (plane == nullptr || art_ == nullptr || plane->size() != canvas.size()) {
        map_on_ = false;
        pictures_on_ = false;
        return;
    }

    // Map layer: converted again when the map picture or the palettes changed.
    const HdMapLayer& m = frame.map;
    map_on_ = m.canvas != nullptr && m.snapshot != nullptr && m.reference != nullptr && m.canvas->scale() > 1;
    if (map_on_ && (m.version != map_version_ || palette_changed || map_rgba_.size != m.canvas->size())) {
        render::to_rgba32(*m.canvas, *palettes.base, *m.reference, {}, map_rgba_);
        map_version_ = m.version;
        ++map_out_;
    }
    map_magnifier_ = m.magnifier;
    map_scale_ = map_on_ ? m.canvas->scale() : 1;

    // Picture layer: the HD art per tag for this frame.
    const std::int32_t k = frame.picture_scale;
    by_tag_.assign(plane->placement_count() + 2, {});
    bool any_picture = false;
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
    if (any_picture) {
        const bool full = !pictures_on_ || ui_scale_ != k || ui_rgba_.size != ui_size || palette_changed ||
                          art_generation_ != art_->generation();
        const render::Rect dirty =
            full ? render::Rect{0, 0, canvas.width(), canvas.height()} : clip_to(plane->take_dirty(), canvas.size());
        if (full) {
            ui_rgba_.size = ui_size;
            ui_rgba_.bytes.assign(static_cast<std::size_t>(ui_size.w) * static_cast<std::size_t>(ui_size.h) * 4, 0);
            static_cast<void>(plane->take_dirty());
        }
        ui_scale_ = k;
        art_generation_ = art_->generation();
        if (!dirty.empty()) {
            build_pictures(canvas, *plane, palettes, dirty);
            ++ui_out_;
        }
    } else {
        static_cast<void>(plane->take_dirty());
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
        for (std::int32_t x = 0; x < canvas.width(); ++x) {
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

void HdComposer::build_pictures(const render::Framebuffer8& canvas, ui::LayerPlane& plane,
                                const FramePalettes& palettes, render::Rect rect) {
    const std::int32_t k = ui_scale_;
    const auto tags = plane.tags();
    const auto w = static_cast<std::size_t>(canvas.width());
    const auto out_w = static_cast<std::size_t>(ui_rgba_.size.w);
    const std::span<const render::Rect> areas = palettes.window != nullptr
                                                    ? std::span<const render::Rect>(palettes.window_areas)
                                                    : std::span<const render::Rect>{};
    for (std::int32_t y = rect.y; y < rect.y + rect.h; ++y) {
        for (std::int32_t x = rect.x; x < rect.x + rect.w; ++x) {
            const std::uint16_t tag = tags[static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)];
            const ArtSource::HdPicture* art =
                tag >= 2 && tag < by_tag_.size() && by_tag_[tag].image != nullptr ? &by_tag_[tag] : nullptr;
            std::optional<render::Point> s;
            if (art != nullptr) {
                s = plane.source_pixel(tag, {x, y});
            }
            const formats::Palette& pal = !areas.empty() && in_any(areas, {x, y}) ? *palettes.window : *palettes.base;
            for (std::int32_t v = 0; v < k; ++v) {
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
                    if (hd.true_colour() && hd.colours[hi] != 0 && art->reference != nullptr) {
                        c = render::hd_pixel_colour(formats::unpack_true_colour(hd.colours[hi]),
                                                    art->reference->colors[index], c);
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
