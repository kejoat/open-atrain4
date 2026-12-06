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

constexpr std::int32_t kBoxGap = 16;  // the reason box sits this far right of and below the mouse
constexpr std::int32_t kGlyphW = 8;
constexpr std::int32_t kLineH = 16;
constexpr std::uint8_t kBoxFill = 0xBF;  // ui::colour::white
constexpr std::uint8_t kBoxInk = 0xBB;   // ui::colour::black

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
    // No reason box on hover: the original shows its refusal message only after the click, as a message box.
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
