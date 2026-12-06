// Remake extra P2: ghost preview and removal highlight (ghost.hpp, docs/design/ghost-preview.md).
#include "ghost.hpp"

#include <algorithm>
#include <exception>
#include <limits>

#include "oa4/app/texts.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/message.hpp"

namespace oa4::app::tools {
namespace {

constexpr formats::Rgb kRed{0xF0, 0x20, 0x20};
constexpr formats::Rgb kAmber{0xFF, 0xC0, 0x30};
constexpr int kTintPercent = 45;
constexpr std::int32_t kBoxGap = 16;  // the reason box sits this far right of and below the mouse
constexpr std::int32_t kGlyphW = 8;
constexpr std::int32_t kLineH = 16;
constexpr std::uint8_t kBoxFill = 0xBF;  // ui::colour::white
constexpr std::uint8_t kBoxInk = 0xBB;   // ui::colour::black

bool odd_pixel(render::Point p) noexcept {
    return ((p.x + p.y) & 1) != 0;
}

bool inside(const render::Framebuffer8& fb, render::Point p) noexcept {
    return p.x >= 0 && p.y >= 0 && p.x < fb.width() && p.y < fb.height();
}

}  // namespace

std::vector<std::string> reason_lines(WindowContext& ctx, const sim::cmd::Result& r) {
    const ui::UiResources& res = ctx.desktop().resources();
    if ((r.message_a != 0 || r.message_b != 0) && res.dial != nullptr && res.pname != nullptr) {
        try {
            const auto m = ui::resolve_message({.speaker = r.message_a, .dialog = r.message_b, .own_text = {}},
                                               *res.dial, *res.pname, true, {});
            if (m && !m->lines.empty()) {
                return m->lines;
            }
        } catch (const std::exception& e) {
            OA4_LOG_WARN("app", "ghost preview: message ({:#x}, {:#x}) not readable ({}); own text shown", r.message_a,
                         r.message_b, e.what());
        }
    }
    return {text(Text::ghost_refused, ctx.language())};
}

// --- PaletteMixer ---------------------------------------------------------------------------------------------------

PaletteMixer::PaletteMixer(const formats::Palette& palette)
    : palette_(palette), half_(formats::Palette::kColors * formats::Palette::kColors, -1) {
    red_.fill(-1);
    amber_.fill(-1);
}

std::uint8_t PaletteMixer::nearest(int r, int g, int b) const noexcept {
    int best = 0;
    int best_d = std::numeric_limits<int>::max();
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const formats::Rgb c = palette_.colors[i];
        const int dr = c.r - r;
        const int dg = c.g - g;
        const int db = c.b - b;
        const int d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
            best_d = d;
            best = static_cast<int>(i);
        }
    }
    return static_cast<std::uint8_t>(best);
}

std::uint8_t PaletteMixer::half(std::uint8_t a, std::uint8_t b) {
    const auto lo = std::min(a, b);
    const auto hi = std::max(a, b);
    std::int16_t& slot = half_[static_cast<std::size_t>(lo) * formats::Palette::kColors + static_cast<std::size_t>(hi)];
    if (slot < 0) {
        const formats::Rgb x = palette_.colors[lo];
        const formats::Rgb y = palette_.colors[hi];
        slot = nearest((x.r + y.r + 1) / 2, (x.g + y.g + 1) / 2, (x.b + y.b + 1) / 2);
    }
    return static_cast<std::uint8_t>(slot);
}

std::uint8_t PaletteMixer::towards(std::array<std::int16_t, 256>& cache, std::uint8_t a, formats::Rgb to) {
    std::int16_t& slot = cache[a];
    if (slot < 0) {
        const formats::Rgb x = palette_.colors[a];
        const auto mix = [](int from, int target) {
            return (from * (100 - kTintPercent) + target * kTintPercent + 50) / 100;
        };
        slot = nearest(mix(x.r, to.r), mix(x.g, to.g), mix(x.b, to.b));
    }
    return static_cast<std::uint8_t>(slot);
}

std::uint8_t PaletteMixer::red(std::uint8_t a) {
    return towards(red_, a, kRed);
}

std::uint8_t PaletteMixer::amber(std::uint8_t a) {
    return towards(amber_, a, kAmber);
}

// --- drawing --------------------------------------------------------------------------------------------------------

void SavedPixels::put(render::Framebuffer8& fb, render::Point p, std::uint8_t value) {
    if (!inside(fb, p)) {
        return;
    }
    pixels_.emplace_back(p, fb.at(p));
    fb.put(p, value);
}

void SavedPixels::restore(render::Framebuffer8& fb) {
    for (auto it = pixels_.rbegin(); it != pixels_.rend(); ++it) {
        fb.put(it->first, it->second);
    }
    pixels_.clear();
}

void draw_ghost(render::Framebuffer8& fb, const MapPreview& p, GhostStyle style, PaletteMixer* mixer, render::Rect clip,
                render::Rect exclude, SavedPixels& saved) {
    if (!p.has_picture()) {
        return;
    }
    for (std::int32_t y = 0; y < p.area.h; ++y) {
        for (std::int32_t x = 0; x < p.area.w; ++x) {
            const render::Point c{p.area.x + x, p.area.y + y};
            if (!clip.contains(c) || exclude.contains(c) || !inside(fb, c)) {
                continue;
            }
            const std::uint8_t b = p.before.at({x, y});
            const std::uint8_t a = p.after.at({x, y});
            if (a == b) {
                continue;
            }
            const std::uint8_t now = fb.at(c);
            const bool odd = odd_pixel(c);
            std::uint8_t v = now;
            switch (style) {
                case GhostStyle::place:
                    v = mixer != nullptr ? mixer->half(a, now) : (odd ? now : a);
                    break;
                case GhostStyle::place_refused:
                    v = mixer != nullptr ? mixer->half(mixer->red(a), now) : (odd ? kGhostRefusedInk : a);
                    break;
                case GhostStyle::remove:
                    v = mixer != nullptr ? mixer->half(mixer->amber(now), a) : (odd ? kGhostHighlightInk : now);
                    break;
                case GhostStyle::remove_refused:
                    v = mixer != nullptr ? mixer->red(now) : (odd ? kGhostRefusedInk : now);
                    break;
            }
            if (v != now) {
                saved.put(fb, c, v);
            }
        }
    }
}

void tint_points(render::Framebuffer8& fb, std::span<const render::Point> points, PaletteMixer* mixer,
                 render::Rect exclude, SavedPixels& saved, bool amber) {
    for (const render::Point p : points) {
        if (!inside(fb, p) || exclude.contains(p)) {
            continue;
        }
        const std::uint8_t now = fb.at(p);
        std::uint8_t v = now;
        if (mixer != nullptr) {
            v = amber ? mixer->amber(now) : mixer->red(now);
        } else if (odd_pixel(p)) {
            v = amber ? kGhostHighlightInk : kGhostRefusedInk;
        }
        if (v != now) {
            saved.put(fb, p, v);
        }
    }
}

std::optional<render::Rect> place_box_beside(render::Point anchor, std::int32_t w, std::int32_t h, render::Rect clip,
                                             render::Rect exclude) {
    if (w > clip.w || h > clip.h) {
        return std::nullopt;
    }
    // Right of and below the anchor; near an edge or over `exclude` the other sides.
    const std::array<render::Point, 4> tries{{{anchor.x + kBoxGap, anchor.y + kBoxGap},
                                              {anchor.x - kBoxGap / 2 - w, anchor.y + kBoxGap},
                                              {anchor.x + kBoxGap, anchor.y - kBoxGap / 2 - h},
                                              {anchor.x - kBoxGap / 2 - w, anchor.y - kBoxGap / 2 - h}}};
    for (const render::Point t : tries) {
        const render::Rect r{std::clamp(t.x, clip.x, clip.x + clip.w - w), std::clamp(t.y, clip.y, clip.y + clip.h - h),
                             w, h};
        const bool overlaps = !exclude.empty() && r.x < exclude.x + exclude.w && exclude.x < r.x + r.w &&
                              r.y < exclude.y + exclude.h && exclude.y < r.y + r.h;
        if (!overlaps) {
            return r;
        }
    }
    return std::nullopt;
}

render::Rect draw_reason_box(ui::Canvas& canvas, const formats::BitmapFont& font, std::span<const std::string> lines,
                             render::Point anchor, render::Rect clip, render::Rect exclude, SavedPixels& saved) {
    if (lines.empty()) {
        return {};
    }
    std::size_t longest = 0;
    for (const std::string& l : lines) {
        longest = std::max(longest, l.size());
    }
    const std::int32_t w = static_cast<std::int32_t>(longest) * kGlyphW + 8;
    const std::int32_t h = static_cast<std::int32_t>(lines.size()) * kLineH + 6;
    const std::optional<render::Rect> found = place_box_beside(anchor, w, h, clip, exclude);
    if (!found) {
        OA4_LOG_DEBUG("app", "ghost preview: no place for the {}x{} reason box beside ({}, {})", w, h, anchor.x,
                      anchor.y);
        return {};
    }
    const render::Rect box = *found;
    const std::int32_t x = box.x;
    const std::int32_t y = box.y;
    render::Framebuffer8& fb = canvas.framebuffer();
    for (std::int32_t py = y; py < y + h; ++py) {
        for (std::int32_t px = x; px < x + w; ++px) {
            saved.put(fb, {px, py}, kBoxFill);
        }
    }
    canvas.outline(x, y, x + w - 1, y + h - 1, kBoxInk);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        ui::draw_text16(canvas, font, lines[i], x + 4, y + 3 + kLineH * static_cast<std::int32_t>(i), kBoxInk);
    }
    return box;
}

std::optional<GhostPlan> plan_ghost(WindowContext& ctx, const sim::cmd::Command& command, bool remove,
                                    std::vector<render::Point> footprint, render::Point anchor, render::Rect clip) {
    if (!ctx.ghost_preview()) {
        return std::nullopt;
    }
    std::optional<MapPreview> p = ctx.preview_map(command, false, clip);
    if (!p) {
        return std::nullopt;
    }
    GhostPlan plan;
    plan.anchor = anchor;
    plan.clip = clip;
    if (p->result.ok()) {
        plan.style = remove ? GhostStyle::remove : GhostStyle::place;
        plan.preview = std::move(*p);
        return plan;
    }
    plan.style = remove ? GhostStyle::remove_refused : GhostStyle::place_refused;
    plan.reason = reason_lines(ctx, p->result);
    // The object itself, in red: the same command without the cash and material tests (the map editor's path).
    std::optional<MapPreview> q = ctx.preview_map(command, true, clip);
    if (q && q->result.ok() && q->has_picture()) {
        plan.preview = std::move(*q);
    } else {
        std::erase_if(footprint, [&clip](render::Point pt) { return !clip.contains(pt); });
        plan.tint = std::move(footprint);
    }
    OA4_LOG_TRACE("app", "ghost preview: {} refused ({}), {} reason lines, picture {}", sim::cmd::name(command),
                  sim::cmd::reason_name(p->result.reason), plan.reason.size(), plan.preview.has_picture());
    return plan;
}

// --- GhostOverlay ---------------------------------------------------------------------------------------------------

PaletteMixer* GhostOverlay::mixer(WindowContext& ctx) {
    const formats::Palette* pal = ctx.screen_palette();
    if (pal == nullptr) {
        return nullptr;
    }
    if (!mixer_ || mixer_->palette() != *pal) {
        mixer_.emplace(*pal);
    }
    return &*mixer_;
}

void GhostOverlay::paint_picture(WindowContext& ctx) {
    if (!plan_ || !picture_.empty()) {
        return;
    }
    const ui::CursorPause pause(ctx.desktop());
    render::Framebuffer8& fb = ctx.desktop().canvas().framebuffer();
    PaletteMixer* mix = mixer(ctx);
    draw_ghost(fb, plan_->preview, plan_->style, mix, plan_->clip, plan_->exclude, picture_);
    tint_points(fb, plan_->tint, mix, plan_->exclude, picture_);
    tint_points(fb, plan_->warn, mix, plan_->exclude, picture_, true);
}

void GhostOverlay::paint_box(WindowContext& ctx) {
    const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
    if (!plan_ || plan_->reason.empty() || font == nullptr || !box_.empty()) {
        return;
    }
    const ui::CursorPause pause(ctx.desktop());
    box_rect_ =
        draw_reason_box(ctx.desktop().canvas(), *font, plan_->reason, plan_->anchor, plan_->clip, plan_->exclude, box_);
}

void GhostOverlay::lift_box(WindowContext& ctx) {
    if (box_.empty()) {
        return;
    }
    const ui::CursorPause pause(ctx.desktop());
    box_.restore(ctx.desktop().canvas().framebuffer());
    box_rect_ = {};
}

void GhostOverlay::lift_picture(WindowContext& ctx) {
    if (picture_.empty()) {
        return;
    }
    const ui::CursorPause pause(ctx.desktop());
    picture_.restore(ctx.desktop().canvas().framebuffer());
}

void GhostOverlay::forget() noexcept {
    plan_.reset();
    picture_.clear();
    box_.clear();
    box_rect_ = {};
}

}  // namespace oa4::app::tools
