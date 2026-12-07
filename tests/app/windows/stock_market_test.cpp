// Package G8: the Börse (ui.md 15.1, 8.4) on synthetic data. Pixel tests at Classic 640 x 480 with the positions of
// the original's routines (518d:088c list, 518d:0b5e INFO, 1822:1362 marks, 1822:32f6 digit cursor, 337a:02fa scroll
// bar), and the behaviour: opening hours, the screen and palette, list paging, rows, buy / sell modes, the quantity
// editor, the commands issued with the original's quantities, the refusal messages and the closing command.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../test_tmp.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/save/save_set.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using namespace oa4::ui::test;

constexpr std::uint8_t kScreen = 0x33;   // framebuffer before the window (the map)
constexpr std::uint8_t kPicture = 0x44;  // STOCK.256
constexpr std::uint8_t kInterior = 0x0F;
constexpr std::uint8_t kButton = 0x0B;
constexpr std::uint8_t kGreen = 0xCB;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kYellow = 0xB7;
constexpr std::uint8_t kDark = 0x90;

// The layout records of A4.FMT windows 81 and 82 (German CD).
formats::FmtWindow window81() {
    return win(
        81, 272, 192,
        {rec('D', {24, 9, 81, 20}, "FIRMA"), rec('D', {104, 9, 49, 20}, "ZULET"), rec('D', {152, 9, 57, 20}, "VAR."),
         rec('D', {208, 9, 57, 20}, "AKTIEN"), rec('P', {8, 52, 81}), rec('A', {8, 32, 13, 21}),
         rec('C', {8, 32, 13, 21}), rec('C', {8, 124, 13, 21}), rec('B', {24, 32, 80, 18}), rec('B', {24, 51, 80, 18}),
         rec('B', {24, 70, 80, 18}), rec('B', {24, 89, 80, 18}), rec('B', {24, 108, 80, 18}),
         rec('B', {24, 127, 80, 18}), rec('0', {32, 151}, "AKTIEN GESAMT:"), rec('0', {32, 171}, "AKTUELLER WERT:")});
}

formats::FmtWindow window82() {
    return win(
        82, 288, 192,
        {rec('d', {12, 9, 156, 20}, " INFO"), rec('C', {167, 9, 57, 20}, "KAUF"), rec('C', {224, 9, 57, 20}, "VERK"),
         rec('P', {12, 34, 82}), rec('e', {72, 34, 208, 20}, " BAR"), rec('e', {72, 62, 164, 20}, " ANZ. AKTIEN"),
         rec('e', {72, 81, 164, 20}, " WERT:"), rec('e', {72, 100, 164, 20}, " GEBUEHR:"), rec('C', {241, 83, 19, 17}),
         rec('C', {261, 83, 19, 17}), rec('C', {252, 62, 17, 20}), rec('C', {252, 101, 17, 20}),
         rec('D', {72, 130, 153, 20}, "TRANSAKTION OK?"), rec('C', {225, 130, 56, 20}, " <OK>")});
}

class StockPictures final : public ui::PictureSource {
public:
    StockPictures() : stock{640, 480, std::vector<std::uint8_t>(640U * 480U, kPicture)} {
        for (int i = 0; i < 36; ++i) {
            const std::string name = std::string("CO") + static_cast<char>('A' + (i % 26)) + "     ";
            brand.insert(brand.end(), name.begin(), name.begin() + 8);
            brand.push_back(0);
        }
    }
    const formats::IndexedImage* picture(std::string_view name) override {
        return name == "STOCK.256" ? &stock : nullptr;
    }
    std::vector<std::uint8_t> data_file(std::string_view name) override {
        return name == "BRAND.DAT" ? brand : std::vector<std::uint8_t>{};
    }
    formats::IndexedImage stock;
    std::vector<std::uint8_t> brand;
};

class StockContext final : public app::WindowContext {
public:
    explicit StockContext(std::unique_ptr<app::GameSession> game, render::Size size = {640, 480},
                          render::Point dialog = {})
        : origin(dialog),
          l16(make_font(16, "0123456789,jk")),
          s16(make_font(16, "")),
          f8(make_font(8, "")),
          fmt(make_fmt(100, {window81(), window82()})),
          fb(size, kScreen),
          session_(std::move(game)) {
        ui::UiResources res{.fmt = &fmt, .fonts = {&l16, &s16, &f8, &f8}, .pictures = &pictures};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->input().set_range(ui::mouse_range(size));
        desk->hide_cursor();
    }

    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return session_.get(); }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    [[nodiscard]] render::Point dialog_origin() const override { return origin; }
    [[nodiscard]] bool boerse_refresh() override { return refresh; }
    sim::cmd::Result issue(const sim::cmd::Command& c) override {
        issued.push_back(sim::cmd::to_string(c));
        if (accept_buy && std::holds_alternative<sim::cmd::SharesBuy>(c)) {
            return {};  // no city model in this fixture: a buy that goes through
        }
        return session_->simulation().execute_now(c);
    }
    void message(int speaker, int dialog) override {
        messages.push_back(std::to_string(speaker) + "/" + std::to_string(dialog));
    }
    void own_message(const std::string& text) override { messages.push_back(text); }
    bool open_window(std::string_view /*name*/) override { return false; }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override {}
    void view_bounds_changed() override { ++bounds_changes; }
    void play_sound(std::string_view clip) override { sounds.emplace_back(clip); }
    void set_palette(std::optional<app::PaletteChoice> p) override { palette = std::move(p); }

    void click(render::Point p) {
        desk->input().mouse_move(p);
        desk->input().mouse_button(ui::Button::left, true);
        desk->input().mouse_button(ui::Button::left, false);
    }
    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const { return fb.at({x, y}); }

    render::Point origin;
    formats::BitmapFont l16;
    formats::BitmapFont s16;
    formats::BitmapFont f8;
    formats::A4Fmt fmt;
    StockPictures pictures;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    std::vector<std::string> messages;
    std::vector<std::string> sounds;
    std::vector<std::string> issued;
    std::optional<app::PaletteChoice> palette;
    int bounds_changes = 0;
    bool refresh = false;     // the comfort extra (issue #49)
    bool accept_buy = false;  // shares_buy succeeds

private:
    std::unique_ptr<app::GameSession> session_;
};

// A new game on a zeroed map (1 April, year 1, a working day) advanced to `hour`.
std::unique_ptr<app::GameSession> make_game(int hour) {
    const fs::path root = oa4::test::unique_root("oa4-stock-test") / "game";
    fs::remove_all(root);
    fs::create_directories(root);
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.stammkapital = 4000;
    set.set_av(av, save::AvWriteMode::preserve);
    const fs::path folder = root / "MAP01";
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    auto game = app::GameSession::new_game(folder, 1, nullptr);
    REQUIRE(game != nullptr);
    for (int i = 0; i < 312 * hour; ++i) {
        REQUIRE(game->tick() == sim::Outcome::running);
    }
    return game;
}

// Box centres (window 81 at (32, 100), window 82 at (304, 100)).
render::Point row_at(int r) {
    return {32 + 24 + 40, 100 + 32 + (19 * r) + 9};
}
const render::Point kUp{32 + 8 + 6, 100 + 32 + 10};
const render::Point kDown{32 + 8 + 6, 100 + 124 + 10};
const render::Point kSell{304 + 224 + 28, 100 + 9 + 10};
const render::Point kLeft{304 + 241 + 9, 100 + 83 + 8};
const render::Point kRight{304 + 261 + 9, 100 + 83 + 8};
const render::Point kDigitUp{304 + 252 + 8, 100 + 62 + 10};
const render::Point kDigitDown{304 + 252 + 8, 100 + 101 + 10};
const render::Point kOk{304 + 225 + 28, 100 + 130 + 10};

struct Visit {
    explicit Visit(int hour, render::Size size = {640, 480}, render::Point dialog = {})
        : ctx(make_game(hour), size, dialog) {}
    bool open() { return wm.open(ctx, *app::find_window("stock_market")); }
    void press(render::Point p) {
        ctx.click(p);
        wm.update(ctx);
    }
    void escape() {
        ctx.desk->input().key({.key = ui::Key::escape});
        wm.update(ctx);
    }
    sim::GameState& state() { return ctx.session()->state(); }
    StockContext ctx;
    app::WindowManager wm;
};

bool has(const std::vector<std::string>& list, const std::string& item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

}  // namespace

TEST_CASE("Boerse: closed outside office hours with the broker's message", "[app][windows][stock]") {
    Visit v(0);  // 0:00 -> before 9:00, text 8
    CHECK_FALSE(v.open());
    CHECK(v.ctx.messages == std::vector<std::string>{"32/8"});
    CHECK(v.ctx.sounds.empty());
    CHECK_FALSE(v.ctx.palette.has_value());
    CHECK(v.ctx.at(0, 0) == kScreen);
    CHECK(v.ctx.issued == std::vector<std::string>{"stock_open"});
}

TEST_CASE("Boerse: the screen, both windows, list, marks, scroll bar and digit cursor", "[app][windows][stock]") {
    Visit v(10);
    v.state().share_price[0] = 290;
    v.state().share_price2[0] = 471;  // falling: change -181
    v.state().shares_held[0] = 6'000;
    v.state().share_price[1] = 279;
    v.state().share_price2[1] = 76;  // rising: +203
    REQUIRE(v.open());
    CHECK(v.ctx.sounds == std::vector<std::string>{"STOCK.VOC"});
    REQUIRE(v.ctx.palette.has_value());
    CHECK(*v.ctx.palette == app::PaletteChoice{.file = "PLTJ.COL", .bank = 2});
    CHECK(v.ctx.bounds_changes == 1);
    CHECK(v.ctx.at(0, 0) == kPicture);
    CHECK(v.ctx.at(620, 400) == kPicture);
    CHECK(v.ctx.at(40, 300) == kPicture);  // below both windows
    // stock_open recomputed the totals.
    CHECK(v.state().shares_total == 6'000);
    CHECK(v.state().shares == 6'000 * 290);
    // Row 0 marked green, the others grey; KAUF marked (buy mode), VERK grey.
    CHECK(v.ctx.at(58, 134) == kGreen);
    CHECK(v.ctx.at(58, 153) == kButton);
    CHECK(v.ctx.at(473, 111) == kGreen);
    CHECK(v.ctx.at(530, 111) == kButton);
    // ZULET: "290" with its last cell at x 176 (solid test digits), blanks to the left up to 5 cells.
    CHECK(v.ctx.at(177, 136) == 0);
    CHECK(v.ctx.at(161, 136) == 0);
    CHECK(v.ctx.at(153, 136) == kInterior);
    // VAR.: the falling triangle at x 200 drawn 2 px higher (row 0 of the cell = glyph row 15), then 181.
    CHECK(v.ctx.at(201, 133) == 0);
    CHECK(v.ctx.at(233, 136) == 0);
    CHECK(v.ctx.at(201, 136 + 19) == 0);  // row 1 rising
    // AKTIEN: 6,000 shares -> "60K": the units cell cleared (the K is a test glyph without pixels).
    CHECK(v.ctx.at(281, 136) == 0);
    CHECK(v.ctx.at(273, 136) == 0);
    CHECK(v.ctx.at(289, 136) == kInterior);
    // AKTIEN GESAMT "60,000" and AKTUELLER WERT at x 288.
    CHECK(v.ctx.at(289, 253) == 0);
    CHECK(v.ctx.at(289, 272) == 0);
    // Scroll bar: thumb 40..52 x 153..164, white inside a dark outline, the track below.
    CHECK(v.ctx.at(40, 153) == kDark);
    CHECK(v.ctx.at(46, 158) == kWhite);
    CHECK(v.ctx.at(46, 170) != kWhite);
    // The digit cursor on the units of the share count: yellow around x 520..526, y 163..180.
    CHECK(v.ctx.at(522, 164) == kYellow);
    CHECK(v.ctx.at(522, 180) == kYellow);
    CHECK(v.ctx.at(514, 164) == kWhite);
    // The 13-week chart grid at (316, 134) and the backdrop left of it.
    CHECK(v.ctx.at(316, 140) == kGreen);
    CHECK(v.ctx.at(307, 140) == kInterior);
    v.escape();
    CHECK_FALSE(v.wm.modal_open());
    CHECK(v.ctx.at(0, 0) == kScreen);
    CHECK(v.ctx.at(100, 200) == kScreen);
    CHECK_FALSE(v.ctx.palette.has_value());
    CHECK(v.ctx.issued.back() == "stock_close held_at_open=0 trend_key=0");
    CHECK(v.ctx.bounds_changes == 2);
}

TEST_CASE("Boerse: widescreen centres the 640x480 screen in the dialog area", "[app][windows][stock]") {
    const render::Point o{640, 300};  // 1920x1080: dialog area (640, 300) 640 x 480
    const auto at = [&](render::Point p) { return render::Point{p.x + o.x, p.y + o.y}; };
    Visit v(10, {1920, 1080}, o);
    REQUIRE(v.open());
    // The picture fills exactly the dialog area; the map screen around it stays.
    CHECK(v.ctx.at(o.x, o.y) == kPicture);
    CHECK(v.ctx.at(o.x + 639, o.y + 479) == kPicture);
    CHECK(v.ctx.at(o.x - 1, o.y) == kScreen);
    CHECK(v.ctx.at(o.x + 640, o.y + 479) == kScreen);
    CHECK(v.ctx.at(o.x, o.y + 480) == kScreen);
    CHECK(v.ctx.at(0, 0) == kScreen);
    // Row 0 and KAUF marked, the scroll thumb and digit cursor at the original's positions plus the origin.
    CHECK(v.ctx.at(o.x + 58, o.y + 134) == kGreen);
    CHECK(v.ctx.at(o.x + 473, o.y + 111) == kGreen);
    CHECK(v.ctx.at(o.x + 40, o.y + 153) == kDark);
    CHECK(v.ctx.at(o.x + 522, o.y + 164) == kYellow);
    // Clicks hit the moved boxes: VERK, then the second row.
    v.state().shares_held[0] = 50;
    v.press(at(kSell));
    CHECK(v.ctx.at(o.x + 530, o.y + 111) == kGreen);
    v.press(at(row_at(1)));
    CHECK(v.ctx.at(o.x + 58, o.y + 153) == kGreen);
    v.escape();
    CHECK(v.ctx.at(o.x, o.y) == kScreen);
    CHECK(v.ctx.at(o.x + 320, o.y + 240) == kScreen);
    CHECK_FALSE(v.ctx.palette.has_value());
}

TEST_CASE("Boerse: the mouse wheel pages the company list like the arrows", "[app][windows][stock][wheel]") {
    Visit v(10);
    REQUIRE(v.open());
    CHECK(v.wm.wheel(v.ctx, 1, {100, 200}));  // up at the top: nothing, the thumb stays
    CHECK(v.ctx.at(46, 158) == kWhite);
    CHECK(v.wm.wheel(v.ctx, -2, {100, 200}));  // two notches down = two clicks on the down arrow
    CHECK(v.ctx.at(40, 156) == kDark);
    CHECK(v.wm.wheel(v.ctx, 2, {100, 200}));
    CHECK(v.ctx.at(46, 158) == kWhite);
}

TEST_CASE("Boerse: at the end of the list the wheel moves the selection (issue 82)", "[app][windows][stock][wheel]") {
    Visit v(10);
    REQUIRE(v.open());
    CHECK(v.wm.wheel(v.ctx, -30, {100, 200}));  // 30 scroll steps: the list is at its end, row 0 still chosen
    CHECK(v.ctx.at(58, 134) == kGreen);
    CHECK(v.wm.wheel(v.ctx, -2, {100, 200}));  // now the selection steps: row 2
    CHECK(v.ctx.at(58, 134) == kButton);
    CHECK(v.ctx.at(58, 134 + 2 * 19) == kGreen);
    CHECK(v.wm.wheel(v.ctx, -20, {100, 200}));  // stops at the last row
    CHECK(v.ctx.at(58, 134 + 5 * 19) == kGreen);
    CHECK(v.wm.wheel(v.ctx, 100, {100, 200}));  // up: selection to row 0, then 30 scroll steps back to the top
    CHECK(v.ctx.at(58, 134) == kGreen);
    CHECK(v.ctx.at(46, 158) == kWhite);
}

TEST_CASE("Boerse: paging, choosing a row, the digit editor and buying", "[app][windows][stock]") {
    Visit v(10);
    REQUIRE(v.open());
    v.press(kUp);  // already at the top: nothing
    CHECK(v.ctx.at(46, 158) == kWhite);
    v.press(kDown);
    v.press(kDown);
    // Thumb at 70 * 2 / 36 + 153 = 156; row 0 is now company 2.
    CHECK(v.ctx.at(40, 156) == kDark);
    CHECK(v.ctx.at(58, 134) == kGreen);
    v.press(row_at(1));
    CHECK(v.ctx.at(58, 134) == kButton);
    CHECK(v.ctx.at(58, 153) == kGreen);
    // Buy mode: no volume on offer without the city model, so the quantity is 0; OK -> broker message, no command.
    v.press(kOk);
    CHECK(v.ctx.messages.back() == "31/89");
    CHECK_FALSE(has(v.ctx.issued, "shares_buy company=3 quantity=0"));
    // Cursor one digit left (tens), up twice, back right, up once: 21 shares.
    v.press(kLeft);
    CHECK(v.ctx.at(514, 164) == kYellow);
    CHECK(v.ctx.at(522, 164) == kWhite);
    v.press(kDigitUp);
    v.press(kDigitUp);
    v.press(kRight);
    v.press(kDigitUp);
    v.press(kDigitDown);
    v.press(kDigitDown);  // 1 -> 0 -> 9
    CHECK(v.ctx.at(522, 164) == kYellow);
    v.press(kOk);
    CHECK(v.ctx.issued.back() == "shares_buy company=3 quantity=29");
}

TEST_CASE("Boerse: sell mode, refusals, selling, remembered state and news 0x26", "[app][windows][stock]") {
    Visit v(10);
    v.state().shares_held[0] = 6'000;
    REQUIRE(v.open());
    v.press(kSell);
    CHECK(v.ctx.at(530, 111) == kGreen);
    CHECK(v.ctx.at(473, 111) == kButton);
    // The whole holding is offered; OK issues the sale (refused here: no city model, no message).
    v.press(kOk);
    CHECK(v.ctx.issued.back() == "shares_sell company=0 quantity=6000");
    // A company without shares: the digit buttons are refused.
    v.press(row_at(1));
    v.press(kDigitUp);
    CHECK(v.ctx.messages.back() == "31/11");
    v.press(kLeft);
    CHECK(v.ctx.messages.back() == "31/11");
    v.press(kOk);  // quantity 0
    CHECK(v.ctx.messages.back() == "31/89");
    v.escape();
    // DS:0x1ABE is read before the list recomputes it: the holding set by the test was not counted yet.
    CHECK(v.ctx.issued.back() == "stock_close held_at_open=0 trend_key=0");
    // The next visit keeps row, company and mode.
    v.ctx.issued.clear();
    REQUIRE(v.open());
    CHECK(v.ctx.at(58, 153) == kGreen);
    CHECK(v.ctx.at(530, 111) == kGreen);
    // Shares gone during the visit (a test shortcut for a sale): the closing command carries the opening total.
    v.state().shares_held[0] = 999;
    v.escape();
    CHECK(v.ctx.issued.back() == "stock_close held_at_open=6000 trend_key=0");
    // #225: an unshifted '@' (event 0x40) is remembered for the closing command; Shift+2 is not a plain key.
    REQUIRE(v.open());
    v.ctx.desk->input().key({.key = ui::Key::character, .ch = '2', .shift_left = true});
    v.wm.update(v.ctx);
    v.escape();
    CHECK(v.ctx.issued.back().ends_with(" trend_key=0"));
    REQUIRE(v.open());
    v.ctx.desk->input().key({.key = ui::Key::character, .ch = '@'});
    v.wm.update(v.ctx);
    CHECK(v.wm.modal_open());
    v.escape();
    CHECK(v.ctx.issued.back().ends_with(" trend_key=1"));
}

TEST_CASE("Boerse: refresh after a buy redraws the quantity and values, vanilla keeps them", "[app][windows][stock]") {
    for (const bool refresh : {false, true}) {
        Visit v(10);
        v.ctx.refresh = refresh;
        v.ctx.accept_buy = true;
        REQUIRE(v.open());
        v.press(kLeft);  // tens digit, up twice: 20 shares
        v.press(kDigitUp);
        v.press(kDigitUp);
        CHECK(v.ctx.at(514, 170) == 0);  // the tens digit is drawn
        v.press(kOk);
        CHECK(v.ctx.issued.back() == "shares_buy company=0 quantity=20");
        // On: the quantity is the volume still on offer again (0 here) and the cursor is back on the units; off
        // (vanilla): the field and cursor stay until another share is chosen.
        CHECK(v.ctx.at(514, 170) == (refresh ? kWhite : 0));
        CHECK(v.ctx.at(522, 164) == (refresh ? kYellow : kWhite));
    }
}
