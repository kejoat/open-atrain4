// The overlay menu (#320, Modern only): a small window beside the right panel, in the look of the level menu, listing
// OFF and the five map overlays with their legend colours; the chosen one is green. Clicking a row closes the menu and
// switches the overlay. Built in memory (no A4.FMT window), like the question window.
#include <algorithm>
#include <array>
#include <utility>

#include "factories.hpp"
#include "oa4/app/map_overlay.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/windows/map_panel.hpp"
#include "oa4/core/log.hpp"
#include "system_widgets.hpp"

namespace oa4::app::factory {
namespace {

constexpr std::uint32_t kMenuWindowId = 2135;  // background id (the remake's windows use 2000..)
constexpr std::int32_t kMargin = 6;
constexpr std::int32_t kRowH = 18;
constexpr std::int32_t kSwatchW = 6;
constexpr std::int32_t kSwatchesW = kSwatchW * render::kOverlayBands;
constexpr std::int32_t kTextX = kMargin + kSwatchesW + 4;
constexpr std::int32_t kTextW = 152;  // the longest name (18 letters) in the 16-pixel font plus its padding
constexpr std::int32_t kWidth = kTextX + kTextW + kMargin;
constexpr std::int32_t kRows = static_cast<std::int32_t>(render::kOverlayKindCount);
constexpr std::int32_t kHeight = 2 * kMargin + kRows * kRowH;
constexpr std::int32_t kButtonBottom = 402;  // the square button's bottom edge: the menu ends there
constexpr std::uint16_t kFirstId = 1000;

formats::FmtRecord row(std::int32_t y, std::string text) {
    formats::FmtRecord r;
    r.type = 'c';
    r.kind = formats::fmt_kind_of('c');
    r.numbers = {kTextX, y, kTextW, kRowH - 1};
    r.text = std::move(text);
    return r;
}

class OverlayMenu final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        if (ctx.session() == nullptr) {
            return Step::close;
        }
        current_ = ctx.overlay_kind();
        formats::FmtWindow window{.id = kMenuWindowId,
                                  .width = static_cast<std::uint32_t>(kWidth),
                                  .height = static_cast<std::uint32_t>(kHeight),
                                  .offset = 0,
                                  .records = {}};
        for (std::int32_t i = 0; i < kRows; ++i) {
            const auto kind = static_cast<render::OverlayKind>(i);
            window.records.push_back(row(kMargin + i * kRowH, to_game_text(overlay_name(kind, ctx.language()))));
        }
        const std::int32_t x =
            std::max<std::int32_t>(0, ctx.panel_right_edge(ctx.panel_window()) - kPanelColumn - kWidth);
        at_ = {x, std::max<std::int32_t>(16, kButtonBottom - kHeight)};
        window_ = window;
        set_hit_offset(at_);
        draw_fmt(ctx, window_, at_);
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        sysui::paint_chosen(desk.canvas(), desk.resources().fonts, window_, at_, static_cast<std::size_t>(current_));
        draw_marks(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& /*ctx*/, std::uint16_t code) override {
        if (code < kFirstId || code >= kFirstId + kRows) {
            return Step::keep;
        }
        chosen_ = static_cast<render::OverlayKind>(code - kFirstId);
        return Step::close;
    }

    void close(WindowContext& ctx) override {
        close_fmt_windows(ctx);  // the background first: the button below is drawn afresh by the change
        if (chosen_ && *chosen_ != current_) {
            OA4_LOG_INFO("app", "overlay menu: {}", overlay_id(*chosen_));
            ctx.set_overlay_kind(*chosen_);
        }
    }

private:
    // The legend colours of each overlay (its five bands) left of the name; OFF has none.
    void draw_marks(WindowContext& ctx) const {
        const formats::Palette* palette = ctx.screen_palette();
        if (palette == nullptr) {
            return;
        }
        ui::Canvas& canvas = ctx.desktop().canvas();
        for (std::int32_t i = 1; i < kRows; ++i) {
            const auto kind = static_cast<render::OverlayKind>(i);
            const std::int32_t y = at_.y + kMargin + i * kRowH;
            for (std::int32_t band = 0; band < render::kOverlayBands; ++band) {
                const std::uint8_t c = nearest_palette_entry(*palette, render::overlay_colour(kind, band + 1));
                const std::int32_t x = at_.x + kMargin + band * kSwatchW;
                canvas.box(x, y + 2, x + kSwatchW - 1, y + kRowH - 4, c);
            }
        }
    }

    formats::FmtWindow window_{};
    render::Point at_{};
    render::OverlayKind current_ = render::OverlayKind::none;
    std::optional<render::OverlayKind> chosen_;
};

}  // namespace

std::unique_ptr<GameWindow> overlay_menu(const WindowEntry& /*entry*/) {
    return std::make_unique<OverlayMenu>();
}

}  // namespace oa4::app::factory
