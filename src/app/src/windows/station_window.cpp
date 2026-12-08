// Station / bus-stop window 85 / 86 / 87 from a map click (map_click 1177:3902, station_window 3c1f:0f8a; ui.md 16.6,
// transport.md 3.8.4). Package G2b.
//
// The click picks the screen cell under the mouse, the top occupied level of that cell from min(view level, 11)
// down (1f6e:075a) whose occupancy is a station (0xF0) or bus-stop (0xF1) class (1f6e:08a2), then the station whose
// rows hold the map cell (platform lookup 1f6e:1a4e) or the bus stop with that x, y (a shaft sprite 0x1E / 0x1F looks
// for the stop sprite further down). The window stands at (128, 198) when the mouse is above y 198, else at
// (128, 16): window 85 for a station of type nibble < 4 (no buttons), 86 for the large kinds (VERKL 0x3E9, VERGR
// 0x3EA with their prices), 87 for a bus stop; with the rule switch tweak.larger_country_station (#220, transport.md
// 3.8.4e) a small station opens window 86 too, for its one expansion. Contents (hook 3c1f:0bf6): the name in a grey
// box, passengers per month (stat +6 x 10), freight (+0xA x 2, stations only) and the revenue rank, as counts in the
// grey number form. EXPAND / REDUCE issue station_stage; the original closes the window when the stage check passed and
// then applies it, so a successful command closes the window here too, a refused one keeps it open.
//
// Remake extra P2 (docs/design/ghost-preview.md): while the mouse rests on VERGR / VERKL the map shows the platforms
// the stage would add (semi-transparent, red with the reason when refused) or take away (highlighted), outside the
// window.
#include <algorithm>
#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../tools/ghost.hpp"
#include "factories.hpp"
#include "oa4/app/windows/text_input.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/hit.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::app::factory {
namespace {

namespace tr = sim::transport;

constexpr std::uint32_t kSmallStation = 85;
constexpr std::uint32_t kLargeStation = 86;
constexpr std::uint32_t kBusStop = 87;
constexpr std::int32_t kWindowX = 0x80;
constexpr std::int32_t kSplitY = 0xC6;  // mouse above: window at y 198, else at y 16
constexpr std::int32_t kTopY = 0x10;
constexpr std::uint16_t kNameButton = 0x3E8;
constexpr std::uint16_t kReduceButton = 0x3E9;
constexpr std::uint16_t kExpandButton = 0x3EA;
// The original's message for an unsuitable site (DIAL 0x39, speaker 0x14; the building tools' -4 / -6, 3.8.5d).
constexpr int kSiteSpeaker = 0x14;
constexpr int kSiteUnsuitable = 0x39;
constexpr std::size_t kNameOffset = 0x10;
constexpr std::size_t kNameMax = 17;  // text_input(..., 0x11)
constexpr std::uint8_t kNameBox = 0x0B;
constexpr std::uint8_t kNameInk = 0xBB;
constexpr std::int32_t kPlaneLevel = 3;  // picking plane of the tool session: map cell (x, ys + 6) at level 3
constexpr int kTopSearch = 11;
constexpr int kStationClass = 0xF0;
constexpr int kStopClass = 0xF1;

const std::vector<std::uint8_t>& flat_heights() {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    return mh;
}

// What a click on the map hit.
struct Target {
    bool bus = false;
    std::size_t index = 0;
};

// 1f6e:075a: the highest level l <= min(view, 11) at which map cell (x, ys + 2l) holds a track piece, a DB sprite or
// lies below its ground; -1 if none.
int top_level(const tr::Network& net, int x, int ys, int view_level) {
    for (int l = std::min(view_level, kTopSearch); l >= 0; --l) {
        const int y = ys + 2 * l;
        if (y >= 128) {
            continue;
        }
        if (net.map.track_sprite(x, y, l) != 0xFF || net.map.cell_sprite(x, y, l) != 0xFF ||
            (tr::MapLayers::inside(x, y) && net.map.ground_level(x, y) > l)) {
            return l;
        }
    }
    return -1;
}

// 1177:3902 after the cell pick.
std::optional<Target> find_target(const tr::Network& net, int x, int ys, int view_level) {
    int level = top_level(net, x, ys, view_level);
    if (level < 0) {
        return std::nullopt;
    }
    const int y = ys + 2 * level;
    const int occ = tr::occupancy(net, x, y, level);
    if (occ != kStationClass && occ != kStopClass) {  // 1f6e:08a2
        OA4_LOG_TRACE("app", "map click ({}, {}) L{}: occupancy {:#x}, no station", x, y, level, occ);
        return std::nullopt;
    }
    const tr::PlatformCell hit = tr::platform_lookup(net, x, y, level);
    if (hit.station >= 0) {
        return Target{.bus = false, .index = static_cast<std::size_t>(hit.station)};
    }
    int sprite = net.map.cell_sprite(x, y, level);
    if (sprite == 0x1E || sprite == 0x1F) {
        // A shaft: the stair or stop sprite further down. Quirk: the map row y stays the one of the clicked level.
        for (int l = level; l >= 0; --l) {
            const int s = net.map.cell_sprite(x, y, l);
            if ((s >= 0xC8 && s < 0xD0) || (s >= 0xD8 && s < 0xE0)) {
                sprite = s;
                break;
            }
        }
    }
    if (sprite < 0xD8 || sprite >= 0xE0) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < net.bus_stops.count() && net.bus_stops.active(i); ++i) {
        if (net.bus_stops.x(i) == (x & 0xFF) && net.bus_stops.y(i) == (y & 0xFF)) {
            return Target{.bus = true, .index = i};
        }
    }
    // Quirk of the original: without a match it still opens the window for record 40 when AS record 40 is in use;
    // the remake has no such record and opens nothing.
    OA4_LOG_DEBUG("app", "map click ({}, {}) L{}: stop sprite {:#x} without a bus-stop record", x, y, level, sprite);
    return std::nullopt;
}

// 2142:1136 for bus stops: 1 + number of stops with a larger revenue (signed 16-bit compare).
int bus_rank(const tr::Network& net, std::size_t stop) {
    int rank = 1;
    const auto own = static_cast<std::int16_t>(net.bus_stops.stat(stop, tr::kStatRevenue));
    for (std::size_t i = 0; i < net.bus_stops.count() && net.bus_stops.active(i); ++i) {
        if (static_cast<std::int16_t>(net.bus_stops.stat(i, tr::kStatRevenue)) > own) {
            ++rank;
        }
    }
    return rank;
}

std::string record_name(const tr::StopTable& table, std::size_t i) {
    std::string name;
    for (std::size_t k = 0; k < kNameMax && kNameOffset + k < table.stride(); ++k) {
        const std::uint8_t c = table.byte(i, kNameOffset + k);
        if (c < 0x20) {
            break;
        }
        name.push_back(static_cast<char>(c));
    }
    return name;
}

class StationWindow final : public GameWindow {
public:
    explicit StationWindow(const WindowEntry& entry) : entry_(&entry) {}

    Step open(WindowContext& ctx) override {
        const tr::Network* net = ctx.network();
        const std::optional<render::MapViewport> view = ctx.map_viewport();
        if (net == nullptr || !view) {
            OA4_LOG_DEBUG("app", "window '{}': no transport model or map view; nothing to open", entry_->name);
            return Step::close;
        }
        const render::Point mouse = ctx.desktop().input().position();
        const std::optional<render::Pick> pick =
            render::pick_cell(*view, flat_heights(), ctx.map_point(mouse), kPlaneLevel);
        if (!pick) {
            return Step::close;
        }
        const int x = pick->cell.x;
        const int ys = pick->cell.y - 2 * kPlaneLevel;
        const std::optional<Target> target = find_target(*net, x, ys, view->deepest_level);
        if (!target) {
            OA4_LOG_TRACE("app", "map click at screen cell ({}, {}): no station or bus stop", x, ys);
            return Step::close;
        }
        target_ = *target;
        if (target_.bus) {
            window_ = kBusStop;
        } else {
            const bool small = net->stations.size_class(target_.index) < 4;
            window_ = small && !tr::country_station_rule(*net, target_.index) ? kSmallStation : kLargeStation;
        }
        origin_ = {kWindowX, mouse.y < kSplitY ? kSplitY : kTopY};
        OA4_LOG_SCOPE("StationWindow::open", "bus={} record={} window={} at=({}, {})", target_.bus, target_.index,
                      window_, origin_.x, origin_.y);
        set_hit_offset(origin_);
        try {
            rect_ = draw_fmt(ctx, window_, origin_).rect;
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "station window: A4.FMT window {} not drawn ({})", window_, e.what());
            return Step::close;
        }
        draw_content(ctx, *net);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (code == kNameButton && window_ != kSmallStation) {
            // 3c1f:1100: text_input at (x + 16, y + 31), 17 characters into the record's name field; the station_rename
            // command is issued when the input window has closed (on_resume).
            const tr::Network* net = ctx.network();
            if (net != nullptr) {
                const tr::StopTable& table = target_.bus ? net->bus_stops : net->stations;
                request_text_input({.at = {origin_.x + 16, origin_.y + 31},
                                    .text = record_name(table, target_.index),
                                    .max_length = static_cast<std::size_t>(sim::cmd::NameText::kMaxLength),
                                    .on_accept = [this](const std::string& s) { pending_name_ = s; }});
                ctx.open_window("text_input");
            }
            return Step::keep;
        }
        if (window_ != kLargeStation || (code != kReduceButton && code != kExpandButton)) {
            return Step::keep;
        }
        const tr::Network* net = ctx.network();
        const sim::cmd::StationStage command{.station = static_cast<std::int32_t>(target_.index),
                                             .expand = code == kExpandButton ? 1 : 0,
                                             .view_level = view_level(ctx)};
        lift_ghost(ctx);
        const sim::cmd::Result r = ctx.issue(command);
        OA4_LOG_INFO("app", "station window: {} -> {} (amount {})", sim::cmd::to_string(command),
                     sim::cmd::reason_name(r.reason), r.amount);
        if (r.ok()) {
            return Step::close;  // the map is redrawn when the window has closed
        }
        if (r.message_a != 0 || r.message_b != 0) {
            ctx.message(r.message_a, r.message_b);
        } else if (r.reason == sim::cmd::Reason::rebuild_failed && ctx.modern_rules()) {
            // The original refuses a stage whose rows are not free without a word (the window stays open); Modern
            // says why with the original's text for an unsuitable site (#141).
            ctx.message(kSiteSpeaker, kSiteUnsuitable);
        }
        if (net != nullptr) {
            draw_content(ctx, *net);
        }
        return Step::keep;
    }

    Step on_resume(WindowContext& ctx) override {
        if (!pending_name_) {
            return Step::keep;
        }
        const sim::cmd::StationRename command{.bus = target_.bus ? 1 : 0,
                                              .station = static_cast<std::int32_t>(target_.index),
                                              .name = sim::cmd::make_name_text(*pending_name_)};
        pending_name_.reset();
        const sim::cmd::Result r = ctx.issue(command);
        OA4_LOG_INFO("app", "station window: {} -> {}", sim::cmd::to_string(command), sim::cmd::reason_name(r.reason));
        if (const tr::Network* net = ctx.network(); net != nullptr) {
            draw_content(ctx, *net);
        }
        return Step::keep;
    }

    void on_poll(WindowContext& ctx) override {
        if (window_ != kLargeStation || !ctx.ghost_preview()) {
            return;
        }
        const std::uint16_t button = stage_button_under_mouse(ctx);
        if (button == ghost_button_) {
            return;
        }
        lift_ghost(ctx);
        ghost_button_ = button;
        if (button == 0) {
            return;
        }
        const sim::cmd::StationStage command{.station = static_cast<std::int32_t>(target_.index),
                                             .expand = button == kExpandButton ? 1 : 0,
                                             .view_level = view_level(ctx)};
        const render::Rect clip = map_view_rect(ctx);
        std::optional<tools::GhostPlan> plan = tools::plan_ghost(ctx, command, button == kReduceButton, {}, clip);
        if (plan) {
            plan->exclude = rect_;
        }
        ghost_.set(std::move(plan));
        ghost_.paint_picture(ctx);
    }

    void close(WindowContext& ctx) override {
        lift_ghost(ctx);
        GameWindow::close(ctx);
    }

private:
    void lift_ghost(WindowContext& ctx) {
        ghost_.lift_picture(ctx);
        ghost_.set(std::nullopt);
        ghost_button_ = 0;
    }

    // VERKL / VERGR when the mouse is on one of them, else 0.
    [[nodiscard]] std::uint16_t stage_button_under_mouse(WindowContext& ctx) const {
        std::vector<const ui::HitTable*> tables;
        for (const ui::HitTable& t : hit_tables()) {
            tables.push_back(&t);
        }
        const std::optional<ui::HitResult> hit = ui::hit_test(tables, ctx.desktop().input().position(), hit_offset());
        if (hit && (hit->id == kReduceButton || hit->id == kExpandButton)) {
            return static_cast<std::uint16_t>(hit->id);
        }
        return 0;
    }

    // The map view in canvas pixels (the whole view also when magnified).
    static render::Rect map_view_rect(WindowContext& ctx) {
        const render::Magnifier m = ctx.map_magnifier();
        if (m.scale() > 1) {
            return m.view;
        }
        const std::optional<render::MapViewport> view = ctx.map_viewport();
        return view ? view->redraw : render::Rect{};
    }

    static std::int32_t view_level(WindowContext& ctx) {
        const std::optional<render::MapViewport> view = ctx.map_viewport();
        return view ? view->deepest_level : 15;
    }

    // Hook 3c1f:0bf6 (all three windows) and, for window 86, the price hook 3c1f:0e26.
    void draw_content(WindowContext& ctx, const tr::Network& net) const {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        ui::Canvas& canvas = desk.canvas();
        const formats::BitmapFont* font = desk.resources().fonts.asc16l;
        const std::int32_t x = origin_.x;
        std::int32_t y = origin_.y;
        const tr::StopTable& table = target_.bus ? net.bus_stops : net.stations;
        const std::size_t i = target_.index;
        canvas.rect(x + 0x5A, y + 0x0C, x + 0xE5, y + 0x1D, kNameBox, ui::DrawMode::box);
        if (font != nullptr) {
            ui::draw_text16(canvas, *font, record_name(table, i), x + 0x60, y + 0x0D, kNameInk);
            const auto field = [&canvas, font, x](std::int32_t value, std::int32_t at_y, std::int32_t width) {
                ui::draw_number(canvas, *font, value, x + 0xE4, at_y, width, ui::number_format::count);
            };
            field(static_cast<std::int32_t>(table.stat(i, tr::kStatPassengers)) * 10, y + 0x26, 10);
            int rank = 0;
            if (target_.bus) {
                rank = bus_rank(net, i);
                y += 0x39;
            } else {
                field(static_cast<std::int32_t>(table.stat(i, tr::kStatFreight)) * 2, y + 0x39, 10);
                rank = tr::station_rank(net, i);
                y += 0x4C;
            }
            field(rank, y, 5);
            if (window_ == kLargeStation) {
                // VERKL / VERGR prices: a quarter of the stage price (a sixth / tenth in the US / floppy build,
                // #274), 0 when the button has nothing to do.
                const std::int32_t d = sim::money_divisor(net.rules.params);
                const std::int32_t expand = tr::station_expand_price(net, i, tr::station_land(net, i));
                const std::int32_t reduce = tr::station_reduce_price(net, i);
                ui::draw_number(canvas, *font, expand / d, x + 0xEC, origin_.y + 0x84, 10,
                                ui::number_format::box_signed);
                ui::draw_number(canvas, *font, reduce / d, x + 0x95, origin_.y + 0x84, 10,
                                ui::number_format::box_signed);
            }
        }
        desk.hover().resume(canvas, hovered);
    }

    const WindowEntry* entry_;
    Target target_{};
    std::uint32_t window_ = kSmallStation;
    render::Point origin_{};
    std::optional<std::string> pending_name_;
    render::Rect rect_{};  // the window on the canvas
    tools::GhostOverlay ghost_;
    std::uint16_t ghost_button_ = 0;  // the stage button whose ghost is shown (0 = none)
};

}  // namespace

std::unique_ptr<GameWindow> station_window(const WindowEntry& entry) {
    return std::make_unique<StationWindow>(entry);
}

}  // namespace oa4::app::factory
