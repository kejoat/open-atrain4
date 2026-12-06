// G7 Wachstum (docs/spec/ui.md 14): window 80 at Classic 640x480 on a synthetic A4.FMT window of the original size
// and synthetic fonts (no game data): the 18-year chart, the distribution diagram, the names and the typing of new
// ones, plus the set_name command it issues.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../../ui/ui_test_support.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/ui/input.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;

constexpr std::uint8_t kInk = 0xBB;
constexpr std::uint8_t kButton = 0x0B;
constexpr std::uint8_t kTick = 0xCB;
constexpr std::uint16_t kHitCity = 1000;
constexpr std::uint16_t kHitCompany = 1001;

std::unique_ptr<app::GameSession> make_session(const std::string& city, const std::string& company) {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    for (std::size_t i = 0; i < city.size(); ++i) {
        av.raw[save::av::name + i] = static_cast<std::uint8_t>(city[i]);
    }
    for (std::size_t i = 0; i < company.size(); ++i) {
        av.raw[0x0E3E + i] = static_cast<std::uint8_t>(company[i]);
    }
    av.state.population_history[0] = 468;  // the running year's population index (AV 0x0E52)
    set.set_av(av, save::AvWriteMode::preserve);
    return app::GameSession::new_game(std::move(set), "growth test", 1, nullptr);
}

class Context final : public app::WindowContext {
public:
    explicit Context(app::GameSession* s, render::Size size = {640, 480}, render::Point bar_origin = {})
        : origin(bar_origin),
          big(make_font(16, "0123456789,-ABCDEFGHIJKLMNOPQRSTUVWXYZ_ ")),
          small(make_font(8, "0123456789", "", formats::FontVariant::small)),
          fmt(make_fmt(100, {win(80, 560, 176, {rec('D', {8, 9, 65, 20}, "X")})})),
          fb(size, 0x33),
          game(s) {
        const ui::UiResources res{.fmt = &fmt, .fonts = {&big, &big, &small, &small}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
    }
    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return game; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    [[nodiscard]] render::Point bottom_bar_origin() const override { return origin; }
    sim::cmd::Result issue(const sim::cmd::Command& c) override {
        issued.emplace_back(sim::cmd::name(c));
        return game->simulation().execute_now(c);
    }
    void message(int /*speaker*/, int /*dialog*/) override {}
    void own_message(const std::string& /*text*/) override {}
    bool open_window(std::string_view /*name*/) override { return false; }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override {}
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}

    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const { return fb.at({x, y}); }
    void send(app::GameWindow& w, std::string_view codes) {
        for (const char c : codes) {
            REQUIRE(w.on_event(*this, static_cast<std::uint8_t>(c)) == app::Step::keep);
        }
    }

    render::Point origin;
    formats::BitmapFont big;
    formats::BitmapFont small;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    app::GameSession* game;
    std::vector<std::string> issued;
};

std::unique_ptr<app::GameWindow> make_growth() {
    const app::WindowEntry* e = app::find_window("growth");
    REQUIRE(e != nullptr);
    return e->make(*e);
}

std::string text_of(const std::array<std::uint8_t, 20>& field) {
    std::string s(field.begin(), field.end());
    s.resize(s.find('\0') == std::string::npos ? s.size() : s.find('\0'));
    return s;
}

}  // namespace

TEST_CASE("growth window: names, chart and diagram at Classic 640x480", "[app][ui][g7]") {
    auto session = make_session("COMO", "AR COMPANY");
    Context ctx(session.get());
    auto w = make_growth();
    REQUIRE(w->open(ctx) == app::Step::keep);
    CHECK(w->modal());
    CHECK(w->shrinks_map_view());
    CHECK(w->hit_offset().x == 32);
    CHECK(w->hit_offset().y == 192);
    CHECK_FALSE(w->captures_escape());

    // City name: grey 144 x 16 button field at (110, 283), glyph rows from y + 2 (ASC16L).
    CHECK(ctx.at(110 + 100, 283) == kButton);
    CHECK(ctx.at(110, 283 + 2) == kInk);  // 'C' is solid in the synthetic font
    CHECK(ctx.at(110 + 16 * 9 - 1, 283 + 15) == kButton);
    // Company name at (278, 302), 128 px wide.
    CHECK(ctx.at(278 + 100, 302) == kButton);
    CHECK(ctx.at(278, 302 + 2) == kInk);

    // 18-year chart (series 10) at (190, 327): population index 468 -> step 20, 23 cells; index 0 is the right bar,
    // hollow, top line at yb - 4 * 23 = 431 - 92.
    CHECK(ctx.at(190 + 4 * 17 + 1, 431 - 92) == kInk);
    CHECK(ctx.at(190 + 4 * 17 + 2, 431 - 92 + 1) != kInk);  // hollow inside
    CHECK(ctx.at(190 + 4 * 16 + 1, 431 - 92) == kInk);      // the new game's 1 April shift copied it a year back
    CHECK(ctx.at(190 + 4 * 15 + 1, 431 - 92) != kInk);      // two years back is empty

    // Distribution diagram, centre (466, 355): ticks every 4 px on the axes, 5 px long at 0 and 20, else 3 px.
    CHECK(ctx.at(466 + 2, 355 - 20) == kTick);
    CHECK(ctx.at(466 + 8, 355 - 1) == kTick);
    CHECK(ctx.at(466 + 8, 355 - 2) != kTick);
    CHECK(ctx.at(466 + 3, 355 - 20) != kTick);
}

TEST_CASE("growth window: typing a name issues set_name; Esc cancels only the edit", "[app][ui][g7]") {
    auto session = make_session("COMO", "AR COMPANY");
    Context ctx(session.get());
    auto w = make_growth();
    REQUIRE(w->open(ctx) == app::Step::keep);

    // NAME opens the edit with the old text; clear it, type in lower case (upper-cased), accept with a second click.
    REQUIRE(w->on_event(ctx, kHitCity) == app::Step::keep);
    CHECK(w->captures_escape());
    for (int i = 0; i < 4; ++i) {
        REQUIRE(w->on_event(ctx, ui::event::backspace) == app::Step::keep);
    }
    ctx.send(*w, "ab");
    CHECK(ctx.at(110, 283 + 2) == kInk);  // 'A'
    REQUIRE(w->on_event(ctx, kHitCity) == app::Step::keep);
    CHECK_FALSE(w->captures_escape());
    CHECK(ctx.issued == std::vector<std::string>{"set_name"});
    CHECK(text_of(session->state().city_name) == "AB");
    CHECK(text_of(session->state().company_name) == "AR COMPANY");

    // Esc during an edit throws the typing away and keeps the window open.
    REQUIRE(w->on_event(ctx, kHitCompany) == app::Step::keep);
    ctx.send(*w, "x");
    REQUIRE(w->on_event(ctx, ui::event::escape) == app::Step::keep);
    CHECK_FALSE(w->captures_escape());
    CHECK(text_of(session->state().company_name) == "AR COMPANY");
    CHECK(ctx.at(278, 302 + 2) == kInk);  // 'A' of AR COMPANY is back

    // The name is cut at 16 characters.
    REQUIRE(w->on_event(ctx, kHitCompany) == app::Step::keep);
    ctx.send(*w, "0123456789ABCDEFGHI");
    REQUIRE(w->on_event(ctx, kHitCompany) == app::Step::keep);
    CHECK(text_of(session->state().company_name) == "AR COMPANY012345");
}

TEST_CASE("set_name command: both names, limits and the journal form", "[app][g7][cmd]") {
    auto session = make_session("COMO", "AR COMPANY");
    sim::Simulation& sim = session->simulation();
    CHECK(sim.execute_now(sim::cmd::make_set_name(false, "BERLIN")).ok());
    CHECK(text_of(session->state().city_name) == "BERLIN");
    CHECK(sim.execute_now(sim::cmd::make_set_name(true, "ACME")).ok());
    CHECK(text_of(session->state().company_name) == "ACME");
    // Empty, a control character and a code above the font are refused and change nothing.
    CHECK(sim.execute_now(sim::cmd::make_set_name(false, "")).reason == sim::cmd::Reason::invalid_argument);
    CHECK(sim.execute_now(sim::cmd::make_set_name(false, "A\x01")).reason == sim::cmd::Reason::invalid_argument);
    CHECK(sim.execute_now(sim::cmd::make_set_name(false, "A\x80")).reason == sim::cmd::Reason::invalid_argument);
    CHECK(text_of(session->state().city_name) == "BERLIN");
    // Records carry the name in four integers.
    const sim::cmd::SetName c = sim::cmd::make_set_name(true, "ABCDE");
    CHECK(sim::cmd::name_text(c) == "ABCDE");
    CHECK(sim::cmd::to_record(c).fields.size() == 6);
}

TEST_CASE("growth window: in widescreen it moves with the centred bottom bar", "[app][ui][g7][layout]") {
    auto session = make_session("COMO", "AR COMPANY");
    const render::Point o{160, 60};  // ui::bottom_bar_origin at 960 x 540
    Context ctx(session.get(), {960, 540}, o);
    auto w = make_growth();
    REQUIRE(w->open(ctx) == app::Step::keep);
    CHECK(w->hit_offset().x == 32 + o.x);
    CHECK(w->hit_offset().y == 192 + o.y);
    CHECK(ctx.at(o.x + 110 + 100, o.y + 283) == kButton);   // city name field
    CHECK(ctx.at(o.x + 466 + 2, o.y + 355 - 20) == kTick);  // diagram
    CHECK(ctx.at(110 + 100, 283) == 0x33);                  // nothing at the original's absolute place
    CHECK(2 * o.x + 640 == 960);                            // the original's screen is centred
}
