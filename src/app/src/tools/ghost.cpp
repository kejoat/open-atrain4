// Remake extra P2: ghost preview and removal highlight (ghost.hpp, docs/design/ghost-preview.md).
#include "ghost.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"
#include "oa4/ui/desktop.hpp"

namespace oa4::app::tools {

std::optional<GhostPlan> plan_ghost(WindowContext& ctx, const sim::cmd::Command& command, bool remove,
                                    std::vector<render::Point> footprint, render::Rect clip) {
    if (!ctx.ghost_preview()) {
        return std::nullopt;
    }
    std::optional<MapPreview> p = ctx.preview_map(command, false, clip);
    if (!p) {
        return std::nullopt;
    }
    GhostPlan plan;
    plan.clip = clip;
    if (p->result.ok()) {
        plan.style = remove ? GhostStyle::remove : GhostStyle::place;
        plan.preview = std::move(*p);
        return plan;
    }
    plan.style = remove ? GhostStyle::remove_refused : GhostStyle::place_refused;
    // No reason text on hover: the original shows its refusal message only after the click, as a message box.
    // The object itself, in red: the same command without the cash and material tests (the map editor's path).
    std::optional<MapPreview> q = ctx.preview_map(command, true, clip);
    if (q && q->result.ok() && q->has_picture()) {
        plan.preview = std::move(*q);
    } else {
        std::erase_if(footprint, [&clip](render::Point pt) { return !clip.contains(pt); });
        plan.tint = std::move(footprint);
    }
    OA4_LOG_TRACE("app", "ghost preview: {} refused ({}), picture {}", sim::cmd::name(command),
                  sim::cmd::reason_name(p->result.reason), plan.preview.has_picture());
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
}

}  // namespace oa4::app::tools
