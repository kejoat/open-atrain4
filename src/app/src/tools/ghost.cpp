// Remake extra P2: ghost preview and removal highlight (ghost.hpp, docs/design/ghost-preview.md).
#include "ghost.hpp"

#include <algorithm>
#include <variant>

#include "oa4/core/log.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/ui/desktop.hpp"

namespace oa4::app::tools {

std::optional<MapPreview> building_sketch_preview(WindowContext& ctx, const sim::cmd::Command& command,
                                                  render::Rect clip) {
    std::optional<sim::city::BuildingRequest> req;
    const auto request = [](const auto& c) {
        return sim::city::BuildingRequest{.tool = c.tool,
                                          .variant = c.variant,
                                          .group = c.group,
                                          .storeys = c.storeys,
                                          .remove = false,
                                          .x = c.x,
                                          .ys = c.ys,
                                          .view_level = c.view_level};
    };
    if (const auto* place = std::get_if<sim::cmd::BuildingPlace>(&command)) {
        req = request(*place);
    } else if (const auto* over = std::get_if<sim::cmd::BuildingReplace>(&command)) {
        req = request(*over);
    } else if (const auto* reserve = std::get_if<sim::cmd::BuildingReserve>(&command)) {
        req = request(*reserve);
    }
    const sim::city::City* model = ctx.city_model();
    const sim::GameState* state = ctx.game_state();
    if (!req || model == nullptr || state == nullptr) {
        return std::nullopt;
    }
    bool built = false;
    std::optional<MapPreview> p = ctx.preview_network(
        [&](sim::transport::Network& net) {
            // Copies: the sketch clears cells and books a subsidiary (no rng, no news: the free click draws none).
            sim::city::City city = *model;
            city.net = &net;
            city.rng = nullptr;
            sim::GameState copy = *state;
            built = sim::city::building_sketch(city, copy, *req).ok();
        },
        clip);
    if (!built || !p || !p->has_picture()) {
        OA4_LOG_TRACE("app", "ghost preview: no sketch of {} ({})", sim::cmd::to_string(command),
                      built ? "no picture" : "refused");
        return std::nullopt;
    }
    return p;
}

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
    if (std::holds_alternative<sim::cmd::BuildingReserve>(command)) {
        // A reservation changes no map cell: the building as the free click would draw it, faint (red when refused).
        std::optional<MapPreview> s = building_sketch_preview(ctx, command, clip);
        plan.style = p->result.ok() ? GhostStyle::place_faint : GhostStyle::place_refused;
        if (s) {
            plan.preview = std::move(*s);
        } else {
            std::erase_if(footprint, [&clip](render::Point pt) { return !clip.contains(pt); });
            plan.tint = std::move(footprint);
        }
        return plan;
    }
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
    } else if (std::optional<MapPreview> s = building_sketch_preview(ctx, command, clip)) {
        plan.preview = std::move(*s);  // a building tool on an occupied site: the building as if the site were clear
    } else {
        std::erase_if(footprint, [&clip](render::Point pt) { return !clip.contains(pt); });
        plan.tint = std::move(footprint);
    }
    OA4_LOG_TRACE("app", "ghost preview: {} refused ({}), picture {}", sim::cmd::name(command),
                  sim::cmd::reason_name(p->result.reason), plan.preview.has_picture());
    return plan;
}

render::PaintRegion map_paint_region(WindowContext& ctx, render::Rect clip, render::Rect own_window) {
    render::PaintRegion region(clip);
    region.cut(own_window);
    region.cut(ctx.ui_overlay_rects());
    return region;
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
    // One region for every part of the preview: the clip minus the own window and the exact rectangles of the
    // menus, bars, panels and windows over the map (#375, #396), so nothing is painted on UI pixels at all.
    const render::PaintRegion region = map_paint_region(ctx, plan_->clip, plan_->exclude);
    draw_ghost(fb, plan_->preview, plan_->style, mix, region, picture_);
    tint_points(fb, plan_->tint, mix, region, picture_);
    tint_points(fb, plan_->warn, mix, region, picture_, true);
}

void GhostOverlay::lift_picture(WindowContext& ctx) {
    if (picture_.empty()) {
        return;
    }
    const ui::CursorPause pause(ctx.desktop());
    // A menu opened or repainted over saved pixels since: those pixels are the menu's now.
    picture_.restore_outside(ctx.desktop().canvas().framebuffer(), ctx.ui_overlay_rects());
}

void GhostOverlay::forget() noexcept {
    plan_.reset();
    picture_.clear();
}

}  // namespace oa4::app::tools
