// G6 Filialen (docs/spec/ui.md 13): windows 79 (categories) and 78 (list, site) at Classic 640x480 on synthetic A4.FMT
// windows of the original size and records, a synthetic font (digits and letters solid) and a game on a zeroed map
// with zero-filled transport tables, so the session has the city model the window reads.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../../test_tmp.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/news_notices.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/ui/hit.hpp"
#include "oa4/world/game_tables.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;

constexpr std::uint8_t kCell = 0x0B;
constexpr std::uint8_t kInk = 0x90;
constexpr std::uint8_t kChosen = 0xCB;
constexpr std::uint8_t kWhite = 0xBF;

world::GameTables zero_tables() {
    world::GameTables t;
    for (const auto& r : sim::transport::kDsRanges) {
        t.transport.windows.push_back(
            {.ds = static_cast<std::uint16_t>(r.begin), .bytes = std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    return t;
}

// A map with three owned hotels (counters 120, 2500, 10; cells (60, 60), (61, 60), (62, 61)) and the window's choice
// VERK / HOTEL / row 0 / LAGE stored in AV.DAT.
std::unique_ptr<app::GameSession> make_session(const world::GameTables& tables) {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.economy_index = 131;
    av.state.subsidiary_category = 4;
    const std::array<std::uint16_t, 3> counters{120, 2500, 10};
    for (std::size_t i = 0; i < counters.size(); ++i) {
        av.set_word(0x0194 + 2 * i, counters[i]);
        av.raw[0x0994 + 2 * i] = static_cast<std::uint8_t>(60 + i / 2);  // y
        av.raw[0x0995 + 2 * i] = static_cast<std::uint8_t>(60 + i);      // x
    }
    av.set_word(0x0E14 + 2 * 4, 3);
    set.set_av(av, save::AvWriteMode::preserve);
    return app::GameSession::new_game(std::move(set), "subsidiaries test", 1, &tables);
}

class Context final : public app::WindowContext {
public:
    explicit Context(app::GameSession* s, render::Size size = {640, 480}, render::Point bar_origin = {})
        : origin(bar_origin),
          font(make_font(16, "0123456789,-%<>:ABCDEFGHIJKLMNOPQRSTUVWXYZ")),
          small(make_font(8, "0123456789", "", formats::FontVariant::small)),
          fmt(make_fmt(100, {window79(), window78()})),
          fb(size, 0x33),
          game(s) {
        const ui::UiResources res{.fmt = &fmt, .fonts = {&font, &font, &small, &small}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
    }
    static formats::FmtWindow window79() {
        std::vector<formats::FmtRecord> r{rec('C', {104, 9, 65, 20}, "VERK"), rec('C', {169, 9, 65, 20}, "KAUF")};
        for (int col = 0; col < 3; ++col) {
            for (int row = 0; row < 7; ++row) {
                r.push_back(rec('b', {9 + 136 * col, 32 + 19 * row, 135, 18}));
            }
        }
        return win(79, 560, 168, r);
    }
    static formats::FmtWindow window78() {
        return win(78, 560, 200,
                   {rec('A', {8, 66, 13, 21}), rec('C', {8, 66, 13, 21}), rec('C', {8, 172, 13, 21}),
                    rec('C', {424, 9, 64, 20}, "LAGE"), rec('C', {488, 9, 65, 20}, "PUNKT"),
                    rec('C', {424, 29, 128, 20}, "ZU STANDORT"), rec('B', {424, 176, 128, 18})});
    }
    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return game; }
    [[nodiscard]] render::Point bottom_bar_origin() const override { return origin; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    sim::cmd::Result issue(const sim::cmd::Command& c) override {
        issued.emplace_back(sim::cmd::name(c));
        return game->simulation().execute_now(c);
    }
    void message(int speaker, int dialog) override { messages.emplace_back(speaker, dialog); }
    void own_message(const std::string& /*text*/) override {}
    bool open_window(std::string_view /*name*/) override { return false; }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override { ++map_redraws; }
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    void draw_map_preview(render::Rect rect, render::Point camera, render::Point shift) override {
        previews.push_back(rect);
        preview_shift = shift;
        preview_camera = camera;
    }
    void centre_map(int x, int y, int level) override { centred = {x, y, level}; }

    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const { return fb.at({x, y}); }

    render::Point origin;
    render::Point preview_shift{};
    formats::BitmapFont font;
    formats::BitmapFont small;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    app::GameSession* game;
    std::vector<std::string> issued;
    std::vector<std::pair<int, int>> messages;
    std::vector<render::Rect> previews;
    render::Point preview_camera{};
    std::array<int, 3> centred{-1, -1, -1};
    int map_redraws = 0;
};

std::unique_ptr<app::GameWindow> make_window() {
    const app::WindowEntry* e = app::find_window("subsidiaries");
    REQUIRE(e != nullptr);
    return e->make(*e);
}

sim::city::City& city_of(app::GameSession& s) {
    return const_cast<sim::city::City&>(*s.city());  // NOLINT(cppcoreguidelines-pro-type-const-cast): test set-up
}

}  // namespace

TEST_CASE("Filialen: owned hotels at Classic 640x480 (windows 78 / 79)", "[app][ui][g6]") {
    const world::GameTables tables = zero_tables();
    auto session = make_session(tables);
    REQUIRE(session->city() != nullptr);
    REQUIRE(session->city()->state.subs.count[4] == 3);
    Context ctx(session.get());
    auto w = make_window();
    REQUIRE(w->open(ctx) == app::Step::keep);
    CHECK(w->modal());
    CHECK(w->shrinks_map_view());
    CHECK(w->hit_offset().x == 32);
    CHECK(w->hit_offset().y == 80);
    // The row grid: kind 60, ids 306..312 every 18 px from (56, 149) (hit origin (32, 80)).
    std::vector<const ui::HitTable*> tabs;
    for (const ui::HitTable& t : w->hit_tables()) {
        tabs.push_back(&t);
    }
    const auto row6 = ui::hit_test(tabs, {100, 149 + 18 * 6 + 3}, w->hit_offset());
    REQUIRE(row6.has_value());
    CHECK(row6->id == 312);
    const auto ok = ui::hit_test(tabs, {500, 262}, w->hit_offset());
    REQUIRE(ok.has_value());
    CHECK(ok->id == 1033);

    // VERK chosen (green), KAUF not; HOTEL (category 4: column 0, row 4) chosen.
    CHECK(ctx.at(32 + 104 + 2, 280 + 9 + 1) == kChosen);
    CHECK(ctx.at(32 + 169 + 2, 280 + 9 + 1) != kChosen);
    CHECK(ctx.at(41 + 2, 312 + 19 * 4 + 1) == kChosen);
    CHECK(ctx.at(41 + 2, 312 + 19 * 3 + 1) == kCell);
    // HOTEL's count: "3" in the last of three cells at x 160 (ink on the chosen row is white).
    CHECK(ctx.at(160 + 3, 315 + 19 * 4 + 5) == kWhite);
    CHECK(ctx.at(160 - 8 + 3, 315 + 19 * 4 + 5) == kChosen);
    // Count of FABRIK: "0" ink in the grey row.
    CHECK(ctx.at(160 + 3, 315 + 5) == kInk);

    // Row 0 (counter 120): GESAMT 30,000 = six cells ending at x 136, the chosen row is green / white.
    CHECK(ctx.at(136 + 3, 151 + 5) == kWhite);
    CHECK(ctx.at(136 - 8 * 5 + 3, 151 + 5) == kWhite);
    CHECK(ctx.at(136 - 8 * 6 + 3, 151 + 5) == kChosen);
    // Row 1 (counter 2500): 625,000 in black on grey.
    CHECK(ctx.at(136 + 3, 169 + 5) == kInk);
    CHECK(ctx.at(136 - 8 * 7 + 3, 169 + 5) == kCell);
    // Row 3 is empty: a dash in the last cell only.
    CHECK(ctx.at(136 + 3, 205 + 5) == kInk);
    CHECK(ctx.at(136 - 8 + 3, 205 + 5) == kCell);
    // Scroll track: three rows of seven -> full-height thumb (white inside a 0x90 outline).
    CHECK(ctx.at(40, 170) == kInk);
    CHECK(ctx.at(45, 200) == kWhite);
    // LAGE preview of hotel 0 at (60, 60): view origin (45, 60 - 24 - 6) into (456, 129) 128 x 126.
    REQUIRE(!ctx.previews.empty());
    CHECK(ctx.previews.back().x == 456);
    CHECK(ctx.previews.back().w == 128);
    CHECK(ctx.preview_camera.x == 45);
    CHECK(ctx.preview_camera.y == 30);
}

TEST_CASE("Filialen: widescreen moves both windows with the centred bottom bar", "[app][ui][g6]") {
    // 1920x1080: bottom_bar_origin (640, 600), like Bericht, Wachstum and Bank.
    const render::Point o{640, 600};
    const world::GameTables tables = zero_tables();
    auto session = make_session(tables);
    Context ctx(session.get(), {1920, 1080}, o);
    auto w = make_window();
    REQUIRE(w->open(ctx) == app::Step::keep);
    CHECK(w->hit_offset() == render::Point{32 + o.x, 80 + o.y});
    std::vector<const ui::HitTable*> tabs;
    for (const ui::HitTable& t : w->hit_tables()) {
        tabs.push_back(&t);
    }
    const auto row6 = ui::hit_test(tabs, {o.x + 100, o.y + 149 + 18 * 6 + 3}, w->hit_offset());
    REQUIRE(row6.has_value());
    CHECK(row6->id == 312);
    // The same pixels as the Classic test, moved by the origin; nothing at the original's place.
    CHECK(ctx.at(o.x + 32 + 104 + 2, o.y + 280 + 9 + 1) == kChosen);
    CHECK(ctx.at(o.x + 41 + 2, o.y + 312 + 19 * 4 + 1) == kChosen);
    CHECK(ctx.at(o.x + 160 + 3, o.y + 315 + 19 * 4 + 5) == kWhite);
    CHECK(ctx.at(o.x + 136 + 3, o.y + 151 + 5) == kWhite);
    CHECK(ctx.at(o.x + 136 + 3, o.y + 169 + 5) == kInk);
    CHECK(ctx.at(o.x + 40, o.y + 170) == kInk);
    CHECK(ctx.at(32 + 104 + 2, 280 + 9 + 1) == 0x33);
    CHECK(ctx.at(136 + 3, 151 + 5) == 0x33);
    REQUIRE(!ctx.previews.empty());
    CHECK(ctx.previews.back().x == o.x + 456);
    CHECK(ctx.previews.back().y == o.y + 129);
    CHECK(ctx.preview_shift == o);
}

TEST_CASE("Filialen: rows, KAUF refusals, buying and selling through the commands", "[app][ui][g6]") {
    const world::GameTables tables = zero_tables();
    auto session = make_session(tables);
    sim::city::City& cty = city_of(*session);
    cty.tables.set_u8(sim::city::kDsCategoryValue + 2 * 4, 50);  // hotels are worth something
    Context ctx(session.get());
    auto w = make_window();
    REQUIRE(w->open(ctx) == app::Step::keep);

    // Row 2 (grid id 0x134) becomes the chosen row and is kept in the game state (DS:0x15F6).
    REQUIRE(w->on_event(ctx, 306 + 2) == app::Step::keep);
    CHECK(session->state().subsidiary_row == 2);
    CHECK(ctx.at(136 + 3, 187 + 5) == kWhite);
    CHECK(ctx.at(136 + 3, 151 + 5) == kInk);

    // Sell hotel 2: the command runs, cash rises, the sales counter counts.
    const std::int64_t cash = session->state().cash;
    REQUIRE(w->on_event(ctx, 1033) == app::Step::keep);
    CHECK(ctx.issued == std::vector<std::string>{"subsidiary_sell"});
    CHECK(session->city()->state.subs.count[4] == 2);
    CHECK(session->state().cash > cash);
    CHECK(session->state().subsidiary_sales == 1);
    CHECK(ctx.map_redraws == 1);
    // The row is empty now: selling again does nothing (no message).
    REQUIRE(w->on_event(ctx, 1033) == app::Step::keep);
    CHECK(ctx.messages.empty());

    // KAUF: JACHTHAFEN (11) and WOLKENKRAT (20) are refused with (0x23, 0xCF); their counts show a dash.
    REQUIRE(w->on_event(ctx, 1001) == app::Step::keep);
    CHECK(session->state().subsidiary_list == 1);
    CHECK(session->state().subsidiary_row == 0);
    CHECK(ctx.at(296 + 3, 315 + 19 * 4 + 5) == kInk);  // JACHTHAFEN: column 1, row 4, dash
    REQUIRE(w->on_event(ctx, 1002 + 11) == app::Step::keep);
    REQUIRE(ctx.messages.size() == 1);
    CHECK(ctx.messages[0] == std::pair<int, int>{0x23, 0xCF});
    CHECK(session->state().subsidiary_category == 4);

    // An offer of category 4 (a hotel for sale at (70, 80)): KAUF<OK> buys it.
    session->state().cash = 100'000'000;
    sim::city::SubsidiaryMarket& m = cty.state.offers;
    m.count[4] = 1;
    m.offers[4][0] = {.counter = 76, .last = 100, .x = 70, .y = 80, .rating = 3};
    REQUIRE(w->on_event(ctx, 1002 + 3) == app::Step::keep);  // AQUARIUM ...
    REQUIRE(w->on_event(ctx, 1002 + 4) == app::Step::keep);  // ... and back: the list is drawn anew
    REQUIRE(w->on_event(ctx, 1033) == app::Step::keep);
    CHECK(ctx.issued.back() == "subsidiary_buy");
    CHECK(m.count[4] == 0);
    CHECK(session->city()->state.subs.count[4] == 3);

    // Not enough cash: the original's message (0x1F, 0x0C).
    m.count[4] = 1;
    m.offers[4][0] = {.counter = 76, .last = 100, .x = 71, .y = 80, .rating = 3};
    session->state().cash = 0;
    REQUIRE(w->on_event(ctx, 1033) == app::Step::keep);
    CHECK(ctx.messages.back() == std::pair<int, int>{0x1F, 0x0C});
    CHECK(m.count[4] == 1);
}

TEST_CASE("Filialen: the mouse wheel scrolls the list like the arrows", "[app][ui][g6][wheel]") {
    const world::GameTables tables = zero_tables();
    auto session = make_session(tables);
    sim::city::Subsidiaries& subs = city_of(*session).state.subs;
    for (int k = 0; k < 7; ++k) {
        REQUIRE(subs.alloc(4, static_cast<std::uint8_t>(20 + k), 40) >= 0);
    }
    Context ctx(session.get());
    auto w = make_window();
    REQUIRE(w->open(ctx) == app::Step::keep);
    REQUIRE(w->on_wheel(ctx, 1, {100, 200}) == app::Step::keep);  // up at the top: nothing
    CHECK(ctx.at(45, 167 + 30) == kWhite);
    REQUIRE(w->on_wheel(ctx, -1, {100, 200}) == app::Step::keep);  // one step down, as on_event(1029)
    CHECK(ctx.at(40 + 5, 167 + 8) == kInk);
    CHECK(ctx.at(136 - 8 * 6 + 3, 151 + 5) == kWhite);
    REQUIRE(w->on_wheel(ctx, 1, {100, 200}) == app::Step::keep);  // and back up
    CHECK(ctx.at(45, 167 + 30) == kWhite);
    CHECK(ctx.at(45, 167 + 75) != kWhite);
}

TEST_CASE("Filialen: at the end of the list the wheel moves the selection (issue 82)", "[app][ui][g6][wheel]") {
    const world::GameTables tables = zero_tables();
    auto session = make_session(tables);
    sim::city::Subsidiaries& subs = city_of(*session).state.subs;
    for (int k = 0; k < 7; ++k) {
        REQUIRE(subs.alloc(4, static_cast<std::uint8_t>(20 + k), 40) >= 0);
    }
    Context ctx(session.get());
    auto w = make_window();
    REQUIRE(w->open(ctx) == app::Step::keep);
    const unsigned total = session->city()->state.subs.count[4];
    REQUIRE(total > 7);
    const auto choice = [&] { return session->state().subsidiary_row; };
    REQUIRE(w->on_wheel(ctx, -static_cast<int>(total - 7), {100, 200}) == app::Step::keep);  // scroll to the end
    CHECK(choice() == 0);
    REQUIRE(w->on_wheel(ctx, -3, {100, 200}) == app::Step::keep);  // the selection moves, like a click
    CHECK(choice() == 3);
    REQUIRE(w->on_wheel(ctx, -20, {100, 200}) == app::Step::keep);
    CHECK(choice() == 6);                                         // the last row
    REQUIRE(w->on_wheel(ctx, 1, {100, 200}) == app::Step::keep);  // up: the list still scrolls first
    CHECK(choice() == 6);
    REQUIRE(w->on_wheel(ctx, 100, {100, 200}) == app::Step::keep);  // then the selection runs to the first row
    CHECK(choice() == 0);
}

TEST_CASE("Filialen: PUNKT, scrolling and ZU STANDORT", "[app][ui][g6]") {
    const world::GameTables tables = zero_tables();
    auto session = make_session(tables);
    sim::city::Subsidiaries& subs = city_of(*session).state.subs;
    for (int k = 0; k < 7; ++k) {  // ten hotels
        REQUIRE(subs.alloc(4, static_cast<std::uint8_t>(20 + k), 40) >= 0);
    }
    Context ctx(session.get());
    auto w = make_window();
    REQUIRE(w->open(ctx) == app::Step::keep);
    // Ten rows: the thumb is 86 x 7 / 10 = 60 px high; one step down moves it to 167 + 8.
    CHECK(ctx.at(45, 167 + 30) == kWhite);
    CHECK(ctx.at(45, 167 + 75) != kWhite);
    REQUIRE(w->on_event(ctx, 1029) == app::Step::keep);
    CHECK(ctx.at(40 + 5, 167 + 8) == kInk);  // the thumb's top edge
    // The first row now shows hotel 1 (counter 2500): 625,000.
    CHECK(ctx.at(136 - 8 * 6 + 3, 151 + 5) == kWhite);

    // PUNKT: no map preview call, the white cross at the site (hotel 1 at (61, 60)): x 456 + 2 (61 - 28).
    const std::size_t before = ctx.previews.size();
    REQUIRE(w->on_event(ctx, 1031) == app::Step::keep);
    CHECK(session->state().subsidiary_view == 1);
    CHECK(ctx.previews.size() == before);
    CHECK(ctx.at(456 + 2 * (61 - 28), 129 + 5) == kWhite);
    CHECK(ctx.at(456 + 5, 129 + 60 - 6) == kWhite);

    // ZU STANDORT closes the window and moves the map to the site (level 3 on the flat zero map).
    REQUIRE(w->on_event(ctx, 1032) == app::Step::close);
    CHECK(ctx.centred == std::array<int, 3>{61, 60, 3});
    // The next opening starts in LAGE again (DS:0x15FA 2 -> 0).
    w->close(ctx);
    auto again = make_window();
    REQUIRE(again->open(ctx) == app::Step::keep);
    CHECK(session->state().subsidiary_view == 0);
}

namespace {

// Zeroed transport and city tables plus the greeting window of the EXE texts (DS:0x52C8..0x5330) holding a synthetic
// 76-byte greeting at DS:0x52D3 that ends like the German one ("... PRESSE GELESEN ?", issue #160).
world::GameTables greeting_tables() {
    world::GameTables t = zero_tables();
    for (const auto& r : sim::city::kCityDsRanges) {
        t.city_windows.push_back(
            {.ds = static_cast<std::uint16_t>(r.begin), .bytes = std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    world::DgroupWindow text{.ds = 0x52C8, .bytes = std::vector<std::uint8_t>(0x5330 - 0x52C8, 0)};
    const std::string greeting = std::string(60, 'X') + "PRESSE GELESEN ?";
    std::ranges::copy(greeting, text.bytes.begin() + static_cast<std::ptrdiff_t>(app::kIntroText - 0x52C8));
    t.text_windows.push_back(std::move(text));
    return t;
}

// A zeroed map AV.DAT on 1 April of year 1 (economy index 131).
save::AvImage blank_av() {
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.economy_index = 131;
    return av;
}

std::unique_ptr<app::GameSession> start(const save::AvImage& av, const world::GameTables& tables,
                                        const sim::RuleOptions& rules, bool first_of_run) {
    save::SaveSet files(save::SetKind::map);
    files.set_av(av, save::AvWriteMode::preserve);
    return app::GameSession::new_game(std::move(files), "subsidiaries test", 6, &tables, rules, {}, nullptr, nullptr,
                                      first_of_run);
}

// Moskau's start: its two factories (category 0) at (86, 103) and (118, 48).
save::AvImage moskau_av() {
    save::AvImage av = blank_av();
    av.raw[0x0994] = 103;  // y, x of entry 0
    av.raw[0x0995] = 86;
    av.raw[0x0996] = 48;
    av.raw[0x0997] = 118;
    av.set_word(0x0E14, 2);
    return av;
}

std::vector<std::uint8_t> saved_av(app::GameSession& s, const std::string& name) {
    const std::filesystem::path folder = oa4::test::unique_root("oa4-subsidiaries-test") / name / "SAV01";
    REQUIRE(s.save(folder).ok());
    std::ifstream in(folder / "AV.DAT", std::ios::binary);
    std::vector<std::uint8_t> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    REQUIRE(raw.size() == save::kAvSize);
    return raw;
}

}  // namespace

TEST_CASE("Filialen: the start greeting moves the first factories in Classic, not with the fix (issue 160)",
          "[app][ui][g6][quirk]") {
    const world::GameTables tables = greeting_tables();
    SECTION("Classic (vanilla rules): x 86 / 118 become 69 / 83, also in the save") {
        auto s = start(moskau_av(), tables, {}, true);
        REQUIRE(s->city() != nullptr);
        const sim::city::Subsidiaries& subs = s->city()->state.subs;
        CHECK(subs.count[0] == 2);
        CHECK(subs.x[0] == 69);
        CHECK(subs.x[1] == 83);
        CHECK(subs.y[0] == 103);
        CHECK(subs.y[1] == 48);
        CHECK(s->city()->state.tool_area_h == static_cast<std::int16_t>('P' | ('R' << 8)));
        const std::vector<std::uint8_t> av = saved_av(*s, "classic");
        CHECK(av[0x0995] == 69);
        CHECK(av[0x0997] == 83);
        CHECK(av[0x0994] == 103);
    }
    SECTION("Modern (fix.ui.message_overflow): the factories stay") {
        sim::RuleOptions rules;
        rules.fix.message_overflow = true;
        auto s = start(moskau_av(), tables, rules, true);
        REQUIRE(s->city() != nullptr);
        CHECK(s->city()->state.subs.x[0] == 86);
        CHECK(s->city()->state.subs.x[1] == 118);
        const std::vector<std::uint8_t> av = saved_av(*s, "modern");
        CHECK(av[0x0995] == 86);
        CHECK(av[0x0997] == 118);
    }
    SECTION("a later new game of the run has no greeting and keeps the table") {
        auto s = start(moskau_av(), tables, {}, false);
        REQUIRE(s->city() != nullptr);
        CHECK(s->city()->state.subs.x[0] == 86);
        CHECK(s->city()->state.subs.x[1] == 118);
    }
}

TEST_CASE("Filialen: a growth figure ends in the small per-cent glyph, '---%' in the full one (issue 161)",
          "[app][ui][g6]") {
    const world::GameTables tables = zero_tables();
    // Hotels: row 0 without last year's counter (growth 999: "---%"), row 1 with growth 100 (100 x 100 / 100).
    save::AvImage av = blank_av();
    av.state.subsidiary_category = 4;
    av.set_word(0x0194, 120);
    av.set_word(0x0196, 100);
    av.set_word(0x0596, 100);
    for (std::size_t i = 0; i < 2; ++i) {
        av.raw[0x0994 + 2 * i] = 60;
        av.raw[0x0995 + 2 * i] = static_cast<std::uint8_t>(60 + i);
    }
    av.set_word(0x0E14 + 2 * 4, 2);
    auto session = start(av, tables, {}, false);
    Context ctx(session.get());
    // The reference glyphs: '%' full height; 'e', the font's small per-cent sign, only on rows 6..12 (ui.md 15.2).
    std::vector<std::uint8_t> rows(128 * 16, 0);
    for (const char c : std::string_view{"0123456789,-%"}) {
        std::fill_n(rows.begin() + (c - 0x20) * 16, 16, std::uint8_t{0xFF});
    }
    std::fill_n(rows.begin() + ('e' - 0x20) * 16 + 6, 7, std::uint8_t{0xFF});
    ctx.font = formats::BitmapFont("TEST", formats::FontVariant::large, 16, std::move(rows));
    auto w = make_window();
    REQUIRE(w->open(ctx) == app::Step::keep);

    constexpr std::int32_t kPercentX = 251;
    // Row 1 (not chosen): the per-cent cell is the 'e' glyph pixel for pixel.
    for (std::int32_t dy = 0; dy < 14; ++dy) {
        for (std::int32_t dx = 0; dx < 8; ++dx) {
            INFO("pixel (" << dx << ", " << dy << ")");
            CHECK(ctx.at(kPercentX + dx, 169 + dy) == (dy >= 6 && dy <= 12 ? kInk : kCell));
        }
    }
    CHECK(ctx.at(kPercentX - 8 + 3, 169 + 2) == kInk);  // the last digit of "100"
    // Row 0 (chosen, white ink): "---%" keeps the full-height sign.
    CHECK(ctx.at(kPercentX + 3, 151 + 1) == kWhite);
    CHECK(ctx.at(kPercentX + 3, 151 + 13) == kWhite);
}
