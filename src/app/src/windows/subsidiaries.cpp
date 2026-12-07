// Filialen: subsidiaries, A4.FMT windows 79 (categories, 560 x 168 at (32, 280)) and 78 (list and site, 560 x 200 at
// (32, 80)); docs/spec/ui.md 13, `subsidiary_window` 5388:0002. Package G6. The opening command
// subsidiary_market_open (the market list rebuild, ui.md 8.4) is issued by the window manager before open().
//
// VERK / KAUF switch between the owned subsidiaries and the market list; a category row chooses the category (in
// KAUF the rows 11 and 20 are refused with message (0x23, 0xCF)); the seven list rows show the figures of
// 5388:13d2; LAGE / PUNKT show the selected site as a map view or a satellite strip with a cross, ZU STANDORT closes
// the window and moves the map view to the site; the OK box buys or sells through the subsidiary_buy / _sell
// commands, whose refusals bring the original's messages. Positions are measured on oracle renders of the window
// (Unicorn, Berlin snapshot) and the captures in local/captures/ui/bottombar.
#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <string_view>

#include "factories.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/city/trading.hpp"
#include "oa4/ui/number_print.hpp"
#include "system_widgets.hpp"

namespace oa4::app::factory {
namespace {

namespace city = sim::city;

constexpr render::Point kAt78{32, 80};
constexpr render::Point kAt79{32, 280};
constexpr render::Point kHitOrigin{32, 80};
constexpr std::int32_t kHitBase78 = 27;  // window 79's boxes, its four `M` records included (ui.md 13)

// Hit ids (ui.md 13).
constexpr std::uint16_t kVerk = 1000;
constexpr std::uint16_t kKauf = 1001;
constexpr std::uint16_t kCategory0 = 1002;
constexpr std::uint16_t kUp = 1027;
constexpr std::uint16_t kDown = 1029;
constexpr std::uint16_t kLage = 1030;
constexpr std::uint16_t kStandort = 1032;
constexpr std::uint16_t kOk = 1033;
constexpr std::uint16_t kRow0 = 306;     // grid kind 60 (1822:19ec): 1 x 7 rows of 392 x 17 at (24, 69)
constexpr std::uint16_t kTrack = 0x7F0;  // remake id for a click on the scroll track (the original polls 337a:022a)

constexpr unsigned kRows = 7;
constexpr std::int32_t kRowPitch = 18;
constexpr std::int32_t kRowY = 151;  // first row's cells (screen)
constexpr std::int32_t kGlyphRows = 14;

// Palette indices (oracle renders).
constexpr std::uint8_t kCell = 0x0B;      // number cells and category rows
constexpr std::uint8_t kInk = 0x90;       // their digits and names
constexpr std::uint8_t kChosen = 0xCB;    // chosen row / category: kCell -> kChosen, kInk -> kWhite
constexpr std::uint8_t kWhite = 0xBF;     // boxes, thumb
constexpr std::uint8_t kInterior = 0x0F;  // window interior, track

// List columns: last cell x (screen) and width in cells (5388:06ca).
struct Column {
    std::int32_t x;
    std::int32_t width;
};
constexpr Column kTurnover{136, 11};
constexpr Column kProfit{216, 9};
constexpr Column kGrowth{243, 3};    // then the per-cent cell at 251
constexpr char kSmallPercent = 'e';  // ASC16L glyph of the small per-cent sign (glyph rows 6..12)
constexpr Column kValue{352, 12};
constexpr Column kCommission{438, 10};

// Scroll track `P` 78 (337a:000e(40, 166, max(count, 7), 7, 8, top)): 13 x 86 at (40, 167).
constexpr render::Rect kTrackRect{40, 167, 13, 86};
// Site preview (5388:1b0a): (456, 129)-(583, 254).
constexpr render::Rect kPreview{456, 129, 128, 126};

// Category names of the German EXE (DS:0x0C22, game encoding: f = Ä, h = Ü) and remake English ones; each list in the
// language of its window (WindowContext::window_language, #169).
constexpr std::array<std::string_view, city::kCategories> kNamesDe{
    "FABRIK",   "VERGNhGUNG", "STADION",  "AQUARIUM",   "HOTEL",      "PENSION",  "MOTEL",
    "KAUFHAUS", "RESTAURANT", "GOLFCLUB", "SKISTATION", "JACHTHAFEN", "TURM",     "WAHRZEICH.",
    "HANDEL",   "WOHNUNGEN",  "HfUSER",   "VILLEN",     "BhROHAUS",   "HOCHHAUS", "WOLKENKRAT"};
constexpr std::array<std::string_view, city::kCategories> kNamesEn{
    "FACTORY",  "AMUSEMENT",  "STADIUM",   "AQUARIUM",   "HOTEL",   "INN",       "MOTEL",
    "STORE",    "RESTAURANT", "GOLF CLUB", "SKI RESORT", "MARINA",  "TOWER",     "LANDMARK",
    "COMMERCE", "APARTMENTS", "HOUSES",    "VILLAS",     "OFFICES", "HIGH-RISE", "SKYSCRAPER"};
constexpr std::array<std::string_view, 4> kLandDe{"STRAS/SCHI", "FREILAND", "GEBIRGE", "AGRAR"};
constexpr std::array<std::string_view, 4> kLandEn{"ROAD/RAIL", "OPEN LAND", "MOUNTAIN", "FARMLAND"};

// The window's choices live in the GameState (DS:0x15F4..0x15FA, saved in AV.DAT like the original).
struct Choice {
    unsigned category = 0;
    unsigned row = 0;
    bool market = false;
    unsigned view = 0;  // 0 LAGE, 1 PUNKT, 2 ZU STANDORT
};

Choice choice_of(const sim::GameState& s) {
    return {.category = std::min<unsigned>(s.subsidiary_category, city::kCategories - 1),
            .row = std::min<unsigned>(s.subsidiary_row, kRows - 1),
            .market = s.subsidiary_list != 0,
            .view = std::min<unsigned>(s.subsidiary_view, 2)};
}

void store(sim::GameState& s, const Choice& c) {
    s.subsidiary_category = static_cast<std::uint16_t>(c.category);
    s.subsidiary_row = static_cast<std::uint16_t>(c.row);
    s.subsidiary_list = c.market ? 1 : 0;
    s.subsidiary_view = static_cast<std::uint16_t>(c.view);
}

class SubsidiariesWindow final : public GameWindow {
public:
    SubsidiariesWindow() { set_wheel_codes(kUp, kDown); }

    Step open(WindowContext& ctx) override {
        GameSession* session = ctx.session();
        if (session == nullptr || session->city() == nullptr) {
            OA4_LOG_WARN("app", "Filialen: no game with a city model, nothing to show");
            return Step::close;
        }
        r_ = choice_of(session->state());
        if (r_.view == 2) {
            r_.view = 0;
        }
        store(session->state(), r_);
        top_ = 0;
        OA4_LOG_SCOPE("SubsidiariesWindow::open", "market={} category={} row={} view={} offers={}", r_.market,
                      r_.category, r_.row, r_.view, session->city()->state.offers.count[r_.category]);
        // The windows sit above the bottom bar: in widescreen they move with the centred bar like Bericht, Wachstum
        // and Bank (WindowContext::bottom_bar_origin); every position below is the original's plus o_.
        o_ = ctx.bottom_bar_origin();
        set_hit_offset(at(kHitOrigin));
        try {
            draw(ctx);
        } catch (const std::exception& e) {  // A4.FMT without windows 78 / 79: close() restores what was drawn
            OA4_LOG_ERROR("app", "Filialen windows 78 / 79 cannot be drawn: {}", e.what());
            return Step::close;
        }
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        const Step step = handle(ctx, code);
        if (ctx.session() != nullptr) {
            store(ctx.session()->state(), r_);
        }
        return step;
    }

    [[nodiscard]] bool shrinks_map_view() const noexcept override { return true; }  // DS:0x15F2 = 1

    [[nodiscard]] bool wheel_can_scroll(WindowContext& ctx, int dir) override {
        return dir < 0 ? top_ > 0 : top_ < max_top(ctx);
    }
    // Issue 82: the same as a click on the neighbouring row (only rows with an entry).
    bool wheel_select(WindowContext& ctx, int dir) override {
        const auto row = static_cast<std::int64_t>(r_.row) + dir;
        if (row < 0 || row >= static_cast<std::int64_t>(kRows) || top_ + static_cast<unsigned>(row) >= count(ctx)) {
            return false;
        }
        on_event(ctx, static_cast<std::uint16_t>(kRow0 + row));
        return true;
    }

private:
    Step handle(WindowContext& ctx, std::uint16_t code) {
        Choice& r = r_;
        if (code == kVerk || code == kKauf) {
            const bool market = code == kKauf;
            if (market == r.market) {
                return Step::keep;
            }
            r.market = market;
            r.row = 0;
            top_ = 0;
        } else if (code >= kCategory0 && code < kCategory0 + city::kCategories) {
            const auto c = static_cast<unsigned>(code - kCategory0);
            if (r.market && (c == 11 || c == 20)) {
                ctx.message(0x23, 0xCF);  // not on the market
                return Step::keep;
            }
            if (c == r.category) {
                return Step::keep;
            }
            r.category = c;
            r.row = 0;
            top_ = 0;
        } else if (code == kUp || code == kDown) {
            const unsigned top = code == kUp ? (top_ > 0 ? top_ - 1 : 0) : std::min(top_ + 1, max_top(ctx));
            if (top == top_) {
                return Step::keep;
            }
            top_ = top;
        } else if (code == kTrack) {
            const std::int32_t y = ctx.desktop().input().position().y - at(kTrackRect).y;
            const auto total = static_cast<std::int32_t>(std::max(count(ctx), kRows));
            top_ = std::min(static_cast<unsigned>(std::clamp(y, 0, kTrackRect.h - 1) * total / kTrackRect.h),
                            max_top(ctx));
        } else if (code >= kRow0 && code < kRow0 + kRows) {
            const auto row = static_cast<unsigned>(code - kRow0);
            if (row == r.row) {
                return Step::keep;
            }
            r.row = row;
        } else if (code >= kLage && code <= kStandort) {
            const auto view = static_cast<unsigned>(code - kLage);
            if (view == r.view) {
                return Step::keep;
            }
            r.view = view;
            if (view == 2 && entry() < count(ctx)) {
                go_to_site(ctx);
                return Step::close;
            }
        } else if (code == kOk) {
            trade(ctx);
        } else {
            return Step::keep;
        }
        redraw(ctx);
        return Step::keep;
    }

    static const city::City& city_of(WindowContext& ctx) { return *ctx.session()->city(); }
    [[nodiscard]] unsigned entry() const noexcept { return r_.row + top_; }

    unsigned count(WindowContext& ctx) const {
        const city::City& c = city_of(ctx);
        const unsigned cat = r_.category;
        return r_.market ? c.state.offers.count[cat] : c.state.subs.count[cat];
    }
    unsigned max_top(WindowContext& ctx) const { return std::max(count(ctx), kRows) - kRows; }

    // OK box: 5388:167a / 5388:18ce through the commands.
    void trade(WindowContext& ctx) {
        const Choice& r = r_;
        const auto category = static_cast<std::int32_t>(r.category);
        const auto k = static_cast<std::int32_t>(entry());
        const sim::cmd::Result out = r.market ? ctx.issue(sim::cmd::SubsidiaryBuy{.category = category, .entry = k})
                                              : ctx.issue(sim::cmd::SubsidiarySell{.category = category, .entry = k});
        OA4_LOG_INFO("app", "Filialen {} category {} entry {}: {} amount {} index {}", r.market ? "buy" : "sell",
                     category, k, sim::cmd::reason_name(out.reason), out.amount, out.index);
        if (!out.ok()) {
            if (out.message_a != 0) {
                ctx.message(out.message_a, out.message_b);
            }
            return;
        }
        // The list got shorter: keep the window full (5388:0002 after a sale).
        top_ = std::min(top_, max_top(ctx));
        ctx.redraw_map();  // a tower's marker or a demolished factory (6a1a:A280)
    }

    // The site of the chosen row: cell and level (5388:1b0a). False for an empty row.
    bool site(WindowContext& ctx, int& x, int& y, int& level) const {
        const city::City& c = city_of(ctx);
        const unsigned cat = r_.category;
        const unsigned k = entry();
        if (k >= count(ctx)) {
            return false;
        }
        if (r_.market) {
            const city::MarketOffer& o = c.state.offers.offers[cat][k];
            x = o.x;
            y = o.y;
        } else {
            const unsigned i = c.state.subs.first(cat) + k;
            x = c.state.subs.x[i];
            y = c.state.subs.y[i];
        }
        // The original reads the KAUF level at table entry 64 c + k of the owned table (quirk, ui.md 13); the
        // remake takes the offer's own cell.
        level = std::max(c.net->map.ground_level(x, y), 3);
        return true;
    }

    void go_to_site(WindowContext& ctx) const {
        int x = 0;
        int y = 0;
        int level = 0;
        if (site(ctx, x, y, level)) {
            ctx.centre_map(x, y, level);
        }
    }

    void redraw(WindowContext& ctx) {
        close_fmt_windows(ctx);
        draw(ctx);
    }

    void draw(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        draw_fmt(ctx, 79, at(kAt79));
        draw_fmt(ctx, 78, at(kAt78), kHitBase78);
        ui::HitTable extra{ui::HitEntry{.kind = 60,
                                        .flags = ui::kFlagHoverGrey,
                                        .columns = 1,
                                        .cell_w = 392,
                                        .gap_x = 1,
                                        .rows = static_cast<std::int32_t>(kRows),
                                        .cell_h = 17,
                                        .gap_y = 1,  // 1-pixel gaps: rows every 18 px (ui.md 2.9)
                                        .x0 = 24,
                                        .y0 = 69},
                           ui::make_box(ui::kHitOffset, kTrack, kTrackRect.x - kHitOrigin.x,
                                        kTrackRect.y - kHitOrigin.y, kTrackRect.x + kTrackRect.w - 1 - kHitOrigin.x,
                                        kTrackRect.y + kTrackRect.h - 1 - kHitOrigin.y),
                           ui::HitEntry{}};
        add_hit_table(std::move(extra));
        const ui::FmtFonts& fonts = desk.resources().fonts;
        if (fonts.asc16l == nullptr || desk.resources().fmt == nullptr) {
            OA4_LOG_ERROR("app", "Filialen: font ASC16L or A4.FMT missing, content not drawn");
            return;
        }
        draw_categories(ctx, *fonts.asc16l);
        draw_list(ctx, *fonts.asc16l);
        draw_track(ctx);
        draw_preview(ctx);
    }

    static void text(ui::Canvas& c, const formats::BitmapFont& font, std::string_view s, std::int32_t x, std::int32_t y,
                     std::uint8_t ink = kInk) {
        ui::draw_text16(c, font, s, x, y + 2, ink);  // 2965:1c7d: the glyph rows start 2 px below y
    }

    // Opaque cells of a number field (28ad:0150 with the colours of these windows): last cell at x.
    static void cells(ui::Canvas& c, const formats::BitmapFont& font, std::string_view s, std::int32_t x,
                      std::int32_t y, std::int32_t width) {
        const auto n = static_cast<std::int32_t>(s.size());
        for (std::int32_t i = 0; i < std::max(width, n); ++i) {
            const std::int32_t from_right = i;
            const std::int32_t cx = x - 8 * from_right;
            const char ch = from_right < n ? s[static_cast<std::size_t>(n - 1 - from_right)] : ' ';
            c.glyph_inverse(font, static_cast<std::uint8_t>(ch), cx, y, kCell, kGlyphRows, kInk);
        }
    }
    static void money(ui::Canvas& c, const formats::BitmapFont& font, std::int32_t value, const Column& col,
                      std::int32_t y, bool sign) {
        const ui::NumberFormat f{.units_cell = true, .separators = true, .sign = sign};
        cells(c, font, ui::number_cells(value, col.width, f), col.x, y, col.width);
    }
    static void dash(ui::Canvas& c, const formats::BitmapFont& font, const Column& col, std::int32_t y) {
        cells(c, font, "-", col.x, y, col.width);
    }

    // Window 79 (5388:0b78): BAR, mode button, the 21 categories with their counts, LAND.
    void draw_categories(WindowContext& ctx, const formats::BitmapFont& font) const {
        ui::Desktop& desk = ctx.desktop();
        ui::Canvas& c = desk.canvas();
        const city::City& cty = city_of(ctx);
        const Choice& r = r_;
        const bool de = ctx.window_language(79) == Language::de;
        const render::Point a79 = at(kAt79);
        ui::draw_number(c, font, ctx.session()->state().cash, a79.x + 400, a79.y + 13, 14,
                        ui::number_format::box_signed);
        mark(c, font, desk.resources().fmt->window(79), a79, r.market ? 1 : 0);
        for (unsigned cat = 0; cat < city::kCategories; ++cat) {
            const std::int32_t col = static_cast<std::int32_t>(cat / 7);
            const std::int32_t row = static_cast<std::int32_t>(cat % 7);
            const std::int32_t y = a79.y + 0x21 + 19 * row;
            text(c, font, (de ? kNamesDe : kNamesEn)[cat], a79.x + 16 + 136 * col, y);
            const std::int32_t nx = a79.x + 128 + 136 * col;
            if (r.market && (cat == 11 || cat == 20)) {
                cells(c, font, "-", nx, y + 2, 3);
            } else {
                const unsigned n = r.market ? cty.state.offers.count[cat] : cty.state.subs.count[cat];
                cells(c, font, std::to_string(n), nx, y + 2, 3);
            }
        }
        // Chosen category (5388:0aa2): grey -> green, ink -> white inside the row.
        const std::int32_t cx = static_cast<std::int32_t>(r.category / 7) * 136 + 41;
        const std::int32_t cy = static_cast<std::int32_t>(r.category % 7) * 19 + 312;
        swap_colours(c, {o_.x + cx, o_.y + cy, 135, 18});
        const std::array<std::int32_t, 4> land = city::land_counts(cty);
        for (std::size_t k = 0; k < land.size(); ++k) {
            const std::int32_t y = a79.y + 0x21 + 19 * static_cast<std::int32_t>(k);
            text(c, font, (de ? kLandDe : kLandEn)[k], a79.x + 0x1A8, y);
            ui::draw_number(c, font, land[k], a79.x + 0x220, y + 2, 5, ui::number_format::count);
        }
    }

    // Window 78 (5388:04ec, 06ca): title, OK label, the seven rows of the chosen category and the site view button.
    void draw_list(WindowContext& ctx, const formats::BitmapFont& font) const {
        ui::Desktop& desk = ctx.desktop();
        ui::Canvas& c = desk.canvas();
        const city::City& cty = city_of(ctx);
        const sim::GameState& state = ctx.session()->state();
        const Choice& r = r_;
        const bool de = ctx.window_language(78) == Language::de;
        const render::Point a78 = at(kAt78);
        // The list columns moved with the window.
        const auto shift = [this](const Column& k) { return Column{o_.x + k.x, k.width}; };
        const Column turnover = shift(kTurnover);
        const Column profit = shift(kProfit);
        const Column value = shift(kValue);
        const Column commission = shift(kCommission);
        const std::int32_t growth_x = o_.x + kGrowth.x + 8;  // the "%" cell
        c.box(a78.x + 16, a78.y + 11, a78.x + 144, a78.y + 26, kWhite);
        text(c, font,
             r.market ? (de ? "AUF DEM MARKT:" : "ON THE MARKET:") : (de ? "EIGENE       :" : "OWN          :"),
             a78.x + 16, a78.y + 11);
        c.box(a78.x + 0xA0, a78.y + 11, a78.x + 0x101, a78.y + 26, kWhite);
        text(c, font, (de ? kNamesDe : kNamesEn)[r.category], a78.x + 0xA0, a78.y + 11);
        c.box(a78.x + 0x1C6, a78.y + 0xB1, a78.x + 0x1FD, a78.y + 0xC0, kCell);
        text(c, font, r.market ? (de ? "KAUF<OK>" : "BUY<OK>") : (de ? "VERK<OK>" : "SELL<OK>"), a78.x + 0x1C6,
             a78.y + 0xB1);
        mark(c, font, desk.resources().fmt->window(78), a78, 3 + r.view);

        const unsigned n = count(ctx);
        const city::TradeList list = r.market ? city::TradeList::market : city::TradeList::owned;
        for (unsigned k = 0; k < kRows; ++k) {
            const std::int32_t y = o_.y + kRowY + kRowPitch * static_cast<std::int32_t>(k);
            if (top_ + k >= n) {
                dash(c, font, turnover, y);
                dash(c, font, profit, y);
                cells(c, font, "---%", growth_x, y, 4);
                dash(c, font, value, y);
                dash(c, font, commission, y);
                continue;
            }
            const city::OfferFigures f = city::offer_figures(cty, state, list, r.category, top_ + k);
            // Houses and villas (16, 17) have no turnover figures (5388:06ca).
            if (r.category == 16 || r.category == 17) {
                dash(c, font, turnover, y);
                dash(c, font, profit, y);
                cells(c, font, "---%", growth_x, y, 4);
            } else {
                money(c, font, f.turnover * 100, turnover, y, true);
                money(c, font, f.profit * 10, profit, y, true);
                if (f.growth > 998) {
                    cells(c, font, "---%", growth_x, y, 4);
                } else {
                    // number_print with the suffix '%' (28ad:066e) draws cell code 0x45, the ASC16L glyph 'e': the
                    // small per-cent sign of the bank (ui.md 15.2). The "---%" text rows keep the full-height '%'.
                    const ui::NumberFormat plain{.units_cell = false, .separators = false};
                    cells(c, font, ui::number_cells(f.growth, kGrowth.width, plain) + kSmallPercent, growth_x, y, 4);
                }
            }
            money(c, font, f.value * 100, value, y, true);
            money(c, font, f.commission * 100, commission, y, false);
        }
        // Chosen row (5388:09fe).
        swap_colours(c, {o_.x + 56, o_.y + 149 + kRowPitch * static_cast<std::int32_t>(r.row), 392, 17});
    }

    // 1822:1326 marks button `index` (hit order) of `window`: the box green, its text white, 1 px lower than the
    // System-menu buttons (captures of VERK / LAGE).
    static void mark(ui::Canvas& c, const formats::BitmapFont& font, const formats::FmtWindow& window, render::Point at,
                     std::size_t index) {
        std::size_t seen = 0;
        for (const formats::FmtRecord& r : window.records) {
            if (!sysui::has_hit_box(r) || seen++ != index) {
                continue;
            }
            const std::int32_t x = at.x + r.numbers[0];
            const std::int32_t y = at.y + r.numbers[1];
            c.box(x, y, x + r.numbers[2] - 1, y + r.numbers[3] - 1, sysui::kChosenFill);
            const std::int32_t offset = ui::FmtRenderer::centred_text_offset(r.numbers[2], r.text.size());
            ui::draw_text16(c, font, r.text, x + offset + 1, y + 4, kWhite);
            return;
        }
    }

    // 2965:3918 as 09fe / 0aa2 use it: 0x0B <-> 0xCB and 0x90 <-> 0xBF inside `rect`.
    static void swap_colours(ui::Canvas& c, render::Rect rect) {
        render::Framebuffer8& fb = c.framebuffer();
        for (std::int32_t y = rect.y; y < rect.y + rect.h; ++y) {
            for (std::int32_t x = rect.x; x < rect.x + rect.w; ++x) {
                if (x < 0 || y < 0 || x >= fb.width() || y >= fb.height()) {
                    continue;
                }
                const std::uint8_t v = fb.at({x, y});
                if (v == kCell) {
                    fb.put({x, y}, kChosen);
                } else if (v == kInk) {
                    fb.put({x, y}, kWhite);
                }
            }
        }
    }

    // `P` 78, the scroll track (337a:000e / 02fa): a grid of 0x0B lines every 4 px on the interior colour and the
    // white thumb with a 0x90 outline; thumb height 86 x 7 / max(count, 7), top 167 + 86 x top / total, at the bottom
    // when the last row is shown.
    void draw_track(WindowContext& ctx) const {
        render::Framebuffer8& fb = ctx.desktop().canvas().framebuffer();
        const render::Rect t = at(kTrackRect);
        for (std::int32_t y = t.y; y < t.y + t.h; ++y) {
            for (std::int32_t x = t.x; x < t.x + t.w; ++x) {
                const bool line = (x - t.x) % 4 == 0 || (y - t.y) % 4 == 3;
                fb.put({x, y}, line ? kCell : kInterior);
            }
        }
        const auto total = static_cast<std::int32_t>(std::max(count(ctx), kRows));
        const std::int32_t h = t.h * static_cast<std::int32_t>(kRows) / total;
        const std::int32_t y0 = total - static_cast<std::int32_t>(top_) == static_cast<std::int32_t>(kRows)
                                    ? t.y + t.h - h
                                    : t.y + t.h * static_cast<std::int32_t>(top_) / total;
        for (std::int32_t y = y0; y <= y0 + h; ++y) {
            for (std::int32_t x = t.x; x < t.x + t.w; ++x) {
                const bool edge = y == y0 || y == y0 + h || x == t.x || x == t.x + t.w - 1;
                fb.put({x, y}, edge ? kInk : kWhite);
            }
        }
    }

    // 5388:1b0a: LAGE (map view) or PUNKT (satellite strip with a cross) of the chosen row; empty rows: interior.
    void draw_preview(WindowContext& ctx) const {
        render::Framebuffer8& fb = ctx.desktop().canvas().framebuffer();
        const render::Rect preview = at(kPreview);
        int x = 0;
        int y = 0;
        int level = 0;
        if (!site(ctx, x, y, level)) {
            fb.fill_rect(preview, kInterior);
            return;
        }
        if (r_.view == 1) {
            const int first = std::clamp((x - 32) / 4 * 4, 0, 64);
            fb.fill_rect(preview, kInterior);
            ctx.draw_overview({preview.x, preview.y, preview.w, 121}, first);
            const std::int32_t lx = preview.x + 2 * (x - first);
            for (std::int32_t py = preview.y; py <= preview.y + 0x77; ++py) {
                fb.put({lx, py}, kWhite);
            }
            const std::int32_t ly = preview.y + y - 6;
            for (std::int32_t px = preview.x; px <= preview.x + 0x7F; ++px) {
                fb.put({px, ly}, kWhite);
            }
            return;
        }
        // The view origin of 1b0a: x - 15 in -12..108, y - 24 - 2 L in -7..97.
        const int vx = std::clamp(x - 15, -12, 108);
        const int vy = std::clamp(y - 24 - 2 * level, -7, 97);
        ctx.draw_map_preview(preview, {vx, vy}, o_);
    }

    // A position of the original's screen on the canvas.
    [[nodiscard]] render::Point at(render::Point p) const noexcept { return {o_.x + p.x, o_.y + p.y}; }
    [[nodiscard]] render::Rect at(render::Rect r) const noexcept { return {o_.x + r.x, o_.y + r.y, r.w, r.h}; }

    Choice r_;
    unsigned top_ = 0;   // DS:0xAE52, first row shown
    render::Point o_{};  // bottom_bar_origin() at opening
};

}  // namespace

std::unique_ptr<GameWindow> subsidiaries(const WindowEntry& /*entry*/) {
    return std::make_unique<SubsidiariesWindow>();
}

}  // namespace oa4::app::factory
