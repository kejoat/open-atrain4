// Wachstum: growth, A4.FMT window 80 (docs/spec/ui.md 14, `growth_window` 531f:000c, content 531f:0132). The opening
// command growth_open (city_blocks_rebuild, ui.md 8.4) is issued by the window manager before open(). Shows the
// 18-year population graph, the city size / type / citizens, the company's counts and the four-axis distribution
// diagram, and lets the player rename the city and the company.
//
// Name editing: the original opens the on-screen keyboard (window 19, `text_input`), which needs the character grid
// widget that does not exist yet. Until it does, the names are typed in place: click NAME (or the empty company
// button), type (letters are upper-cased, the game's font has no lower case), Backspace deletes, Esc cancels, a
// second click on the same button (or Enter over it) accepts. The name goes through the set_name command.
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <exception>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "factories.hpp"
#include "month_chart.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/ui/input.hpp"
#include "oa4/ui/number_print.hpp"

namespace oa4::app::factory {
namespace {

constexpr render::Point kClassicAt{32, 272};  // 640x480; moved with the bottom bar
constexpr render::Point kHitOrigin{32, 192};
constexpr std::uint32_t kFmtId = 80;
constexpr std::uint16_t kHitCity = 1000;
constexpr std::uint16_t kHitCompany = 1001;

constexpr render::Point kChart{158, 55};  // P 80: series 10, 18 bars (ui.md 2.11)
constexpr std::int32_t kChartSeries = 10;
constexpr render::Point kDiagram{434, 83};  // centre of the distribution diagram
constexpr std::int32_t kAxisTicks = 40;     // pixels of an axis; ticks every 4
constexpr std::uint8_t kTickColour = 0xCB;
constexpr std::uint8_t kShapeColour = 0xCC;

constexpr std::int32_t kLeftNumberX = 128;    // last cell of the left panel's numbers (window relative)
constexpr std::int32_t kRightNumberX = 376;   // and of the company panel's
constexpr std::int32_t kCitizenFactor = 100;  // BÜRGER = population index * 100 (capture: 468 -> 46800)

constexpr std::uint8_t kNameFill = 0x0B;  // the button's grey
constexpr std::uint8_t kTextColour = ui::colour::black;

struct NameField {
    std::int32_t x = 0;  // window relative
    std::int32_t y = 0;
    std::int32_t cells = 0;  // 28ad:0a08: 16 px per unit, so 9 -> 144 px (city), 8 -> 128 px (company)
};
constexpr NameField kCityField{78, 11, 9};
constexpr NameField kCompanyField{246, 30, 8};

// Remake wording of the size and type names (the original's table at DS:0xD36 / 0xD5A is German only); right-aligned
// by padding, 6 and 11 characters wide like the original's entries. Game encoding: Ä = 'f'.
constexpr std::array<std::string_view, 5> kSizeDe{"  LAND", " STADT", " KLEIN", "MITTEL", " GROSS"};
constexpr std::array<std::string_view, 5> kSizeEn{" RURAL", "  TOWN", " SMALL", "MEDIUM", " LARGE"};
constexpr std::array<std::string_view, 5> kTypeDe{"  WOHNSTADT", "  TOURISMUS", "  GESCHfFTE", "  INDUSTRIE",
                                                  "LANDWIRTSCH"};
constexpr std::array<std::string_view, 5> kTypeEn{"RESIDENTIAL", "    TOURISM", "   COMMERCE", "   INDUSTRY",
                                                  "    FARMING"};

std::string_view pick(const std::array<std::string_view, 5>& de, const std::array<std::string_view, 5>& en,
                      Language language, std::uint16_t index) {
    const auto& table = language == Language::de ? de : en;
    return table.at(std::min<std::size_t>(index, table.size() - 1));
}

std::string name_of(const std::array<std::uint8_t, 20>& field) {
    std::string text(field.begin(), field.end());
    const std::size_t nul = text.find('\0');
    if (nul != std::string::npos) {
        text.resize(nul);
    }
    while (!text.empty() && text.back() == ' ') {
        text.pop_back();
    }
    return text;
}

class GrowthWindow final : public GameWindow {
public:
    explicit GrowthWindow(const WindowEntry& entry) : entry_(&entry) {}

    Step open(WindowContext& ctx) override {
        const GameSession* session = ctx.session();
        if (session == nullptr) {
            OA4_LOG_WARN("app", "window '{}': no game running, nothing to show", entry_->name);
            return Step::close;
        }
        OA4_LOG_SCOPE("GrowthWindow::open", "city_name='{}' company_name='{}' population={}",
                      name_of(session->state().city_name), name_of(session->state().company_name),
                      session->state().population_history[0]);
        const render::Point o = ctx.bottom_bar_origin();
        at_ = {kClassicAt.x + o.x, kClassicAt.y + o.y};
        set_hit_offset({kHitOrigin.x + o.x, kHitOrigin.y + o.y});
        try {
            draw_fmt(ctx, kFmtId, at_);
            draw_content(ctx, *session);
        } catch (const std::exception& e) {  // A4.FMT without window 80: close() restores what was drawn
            OA4_LOG_ERROR("app", "window '{}' (A4.FMT {}) cannot be drawn: {}", entry_->name, kFmtId, e.what());
            return Step::close;
        }
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (code == kHitCity || code == kHitCompany) {
            const Edit wanted = code == kHitCity ? Edit::city : Edit::company;
            if (editing_ == wanted) {
                accept(ctx);
            } else {
                accept(ctx);  // the other field's pending edit is accepted first
                editing_ = wanted;
                buffer_ = name_of(wanted == Edit::city ? state(ctx).city_name : state(ctx).company_name);
            }
            redraw_names(ctx);
        } else if (editing_ != Edit::none) {
            if (code == ui::event::escape) {
                editing_ = Edit::none;
                redraw_names(ctx);
            } else if (code == ui::event::backspace) {
                if (!buffer_.empty()) {
                    buffer_.pop_back();
                }
                redraw_names(ctx);
            } else if (code >= 0x20 && code <= 0x7A && buffer_.size() < kMaxName) {
                // Lower-case codes are the font's umlaut glyphs (f/g/h); typed letters are upper-cased.
                buffer_.push_back(static_cast<char>(std::toupper(static_cast<int>(code))));
                redraw_names(ctx);
            }
        }
        return Step::keep;
    }

    [[nodiscard]] bool shrinks_map_view() const noexcept override { return true; }  // DS:0x1646 = 1
    [[nodiscard]] bool captures_escape() const noexcept override { return editing_ != Edit::none; }

private:
    enum class Edit : std::uint8_t { none, city, company };
    static constexpr std::size_t kMaxName = sim::cmd::SetName::kMaxLength;

    static const sim::GameState& state(WindowContext& ctx) { return ctx.session()->state(); }

    void accept(WindowContext& ctx) {
        if (editing_ == Edit::none) {
            return;
        }
        if (!buffer_.empty()) {
            const sim::cmd::Result r = ctx.issue(sim::cmd::make_set_name(editing_ == Edit::company, buffer_));
            if (!r.ok()) {
                OA4_LOG_WARN("app", "set_name '{}' refused: {}", buffer_, sim::cmd::reason_name(r.reason));
            }
        }
        editing_ = Edit::none;
    }

    void draw_name(WindowContext& ctx, const NameField& f, const std::string& text, bool caret) const {
        ui::Canvas& c = ctx.desktop().canvas();
        const ui::FmtFonts& fonts = ctx.desktop().resources().fonts;
        const std::int32_t x = at_.x + f.x;
        const std::int32_t y = at_.y + f.y;
        c.rect(x, y, x + 16 * f.cells - 1, y + 15, kNameFill, ui::DrawMode::box);
        if (fonts.asc16l != nullptr) {
            ui::draw_text16(c, *fonts.asc16l, caret ? text + "_" : text, x, y + 2, kTextColour);
        }
    }

    void redraw_names(WindowContext& ctx) const {
        const ui::CursorPause pause(ctx.desktop());
        const sim::GameState& s = state(ctx);
        draw_name(ctx, kCityField, editing_ == Edit::city ? buffer_ : name_of(s.city_name), editing_ == Edit::city);
        draw_name(ctx, kCompanyField, editing_ == Edit::company ? buffer_ : name_of(s.company_name),
                  editing_ == Edit::company);
    }

    void draw_diagram(ui::Canvas& c, const sim::city::CityStats& st) const {
        const std::int32_t cx = at_.x + kDiagram.x;
        const std::int32_t cy = at_.y + kDiagram.y;
        // Tick marks on the four axes: 3 px long, 5 px at the centre and at 20 (10 steps of 4 px).
        for (std::int32_t i = 0; i < kAxisTicks; i += 4) {
            const std::int32_t half = i % 20 == 0 ? 2 : 1;
            c.rect(cx - half, cy - i, cx + half, cy - i, kTickColour, ui::DrawMode::line);
            c.rect(cx + i, cy - half, cx + i, cy + half, kTickColour, ui::DrawMode::line);
            c.rect(cx - half, cy + i, cx + half, cy + i, kTickColour, ui::DrawMode::line);
            c.rect(cx - i, cy - half, cx - i, cy + half, kTickColour, ui::DrawMode::line);
        }
        // DS:0x16B0..16B6 in this order: top (raw materials), left (industry), bottom (services), right (housing);
        // 40 px = 100 % (value * 4 / 10, truncated).
        const auto scaled = [&st](std::size_t k) { return static_cast<std::int32_t>(st.distribution.at(k)) * 4 / 10; };
        const std::int32_t top = cy - scaled(0);
        const std::int32_t left = cx - scaled(1);
        const std::int32_t bottom = cy + scaled(2);
        const std::int32_t right = cx + scaled(3);
        c.line(cx, top, right, cy, kShapeColour);
        c.line(right, cy, cx, bottom, kShapeColour);
        c.line(cx, bottom, left, cy, kShapeColour);
        c.line(left, cy, cx, top, kShapeColour);
    }

    void draw_content(WindowContext& ctx, const GameSession& session) const {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        ui::Canvas& c = desk.canvas();
        const ui::FmtFonts& fonts = desk.resources().fonts;
        const sim::GameState& s = session.state();
        const sim::city::City* city = session.city();
        const sim::city::CityStats stats = city != nullptr ? city->state.stats : sim::city::CityStats{};

        // 18 years of the population index, signed words, index 0 = the running year at the right (ui.md 14).
        std::array<std::int32_t, 18> history{};
        for (std::size_t i = 0; i < history.size(); ++i) {
            history[i] = static_cast<std::int16_t>(s.population_history[i]);
        }
        chart::draw_grid(c, at_.x + kChart.x, at_.y + kChart.y, kChartSeries);
        chart::draw_chart(c, fonts.asc08s, at_.x + kChart.x, at_.y + kChart.y, kChartSeries,
                          std::span<const std::int32_t>(history));
        draw_diagram(c, stats);

        redraw_names_unpaused(ctx, s);
        if (fonts.asc16l == nullptr) {
            OA4_LOG_ERROR("app", "growth window: ASC16L missing, texts and numbers not drawn");
            return;
        }
        const Language language = ctx.window_language(kFmtId);  // #169: the window's language
        const std::uint16_t size = city != nullptr ? city->net->city.size_class : 0;
        ui::draw_text16(c, *fonts.asc16l, pick(kSizeDe, kSizeEn, language, size), at_.x + 88, at_.y + 33 + 2,
                        kTextColour);
        ui::draw_text16(c, *fonts.asc16l, pick(kTypeDe, kTypeEn, language, stats.type), at_.x + 48, at_.y + 52 + 2,
                        kTextColour);

        const auto number = [&](std::int32_t value, std::int32_t x, std::int32_t y, std::int32_t width) {
            ui::draw_number(c, *fonts.asc16l, value, at_.x + x, at_.y + y, width, ui::number_format::count);
        };
        number(static_cast<std::int32_t>(stats.population) * kCitizenFactor, kLeftNumberX, 73, 8);
        number(stats.tunnels, kLeftNumberX, 92, 5);
        number(stats.bridges, kLeftNumberX, 111, 5);
        number(stats.airport, kLeftNumberX, 130, 5);
        number(stats.ports, kLeftNumberX, 149, 5);
        number(stats.stations, kRightNumberX, 54, 5);
        number(stats.train_slots, kRightNumberX, 73, 5);
        number(s.track_length, kRightNumberX, 92, 5);
        number(stats.bus_stops, kRightNumberX, 111, 5);
        number(stats.bus_slots, kRightNumberX, 130, 5);
        number(stats.bus_slots_flag, kRightNumberX, 149, 5);
    }

    void redraw_names_unpaused(WindowContext& ctx, const sim::GameState& s) const {
        draw_name(ctx, kCityField, name_of(s.city_name), false);
        draw_name(ctx, kCompanyField, name_of(s.company_name), false);
    }

    const WindowEntry* entry_;
    render::Point at_ = kClassicAt;  // window 80 on the canvas
    Edit editing_ = Edit::none;
    std::string buffer_;
};

}  // namespace

std::unique_ptr<GameWindow> growth(const WindowEntry& entry) {
    return std::make_unique<GrowthWindow>(entry);
}

}  // namespace oa4::app::factory
