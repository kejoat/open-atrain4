// Package G9: the bank in A4.FMT form (windows 83 / 84, ui.md 15.2, economy.md 9) on synthetic data. Pixel tests at
// Classic 640 x 480 against the positions measured on the capture of the original, and the behaviour: opening hours
// and refusals, the digit-by-digit amount, the term, taking a loan, the list of loans.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../../test_tmp.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/ui/number_print.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using namespace oa4::ui::test;

constexpr std::uint8_t kInterior = 0x0F;
constexpr std::uint8_t kGreyBox = 0x0C;
constexpr std::uint8_t kYellow = 0xB7;
constexpr std::uint8_t kGreen = 0xCB;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kButton = 0x0B;

// The records of A4.FMT windows 83 and 84 (layout only; the German file's texts).
formats::FmtWindow window83() {
    return win(
        83, 288, 176,
        {rec('d', {8, 9, 273, 20}, " FALLIGE KREDITE"), rec('0', {80, 11}, ""),
         rec('E', {8, 33, 105, 20}, "FAELLIG AM"), rec('E', {105, 33, 65, 20}, "ZINS."),
         rec('E', {169, 33, 112, 20}, "GESAMT"), rec('L', {8, 69, 280, 69, 0, 0}), rec('L', {8, 87, 280, 87, 0, 0}),
         rec('L', {8, 105, 280, 105, 0, 0}), rec('L', {8, 123, 280, 123, 0, 0}), rec('L', {8, 141, 280, 141, 0, 0}),
         rec('L', {8, 168, 280, 168, 0, 0}), rec('0', {20, 151}, "SUMME")});
}

formats::FmtWindow window84() {
    return win(84, 272, 176,
               {rec('d', {8, 9, 257, 20}, " DIESER KREDIT"), rec('0', {144, 11}, "ZINSSATZ"),
                rec('D', {8, 33, 77, 20}, "LAUFZ.:"), rec('C', {85, 33, 60, 20}, "1 JAHR"),
                rec('C', {145, 33, 60, 20}, "2 JAHRE"), rec('C', {205, 33, 60, 20}, "3 JAHRE"),
                rec('0', {10, 57}, "MAX."), rec('5', {176, 65}, "  =  AKTIVA * 70%"), rec('L', {9, 74, 263, 74, 0, 0}),
                rec('e', {8, 80, 177, 20}, " KREDIT"), rec('e', {8, 99, 177, 20}, " ZINSEN"),
                rec('e', {8, 118, 177, 20}, " FAELLIG"), rec('C', {216, 100, 19, 17}, ""),
                rec('C', {236, 100, 19, 17}, ""), rec('C', {227, 79, 17, 20}, ""), rec('C', {227, 118, 17, 20}, ""),
                rec('D', {8, 149, 153, 20}, "KREDITSUMME?"), rec('C', {161, 149, 105, 20}, " <OK>")});
}

class BankContext final : public app::WindowContext {
public:
    explicit BankContext(std::unique_ptr<app::GameSession> game, render::Size size = {640, 480},
                         render::Point bar_origin = {})
        : origin(bar_origin),
          l16(make_font(16, "", "0123456789,e")),  // e: the per-cent sign
          s16(make_font(16, "")),
          f8(make_font(8, "")),
          fmt(make_fmt(100, {window83(), window84()})),
          fb(size, 0x33),
          session_(std::move(game)) {
        ui::UiResources res{.fmt = &fmt, .fonts = {&l16, &s16, &f8, &f8}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
    }

    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return session_.get(); }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    [[nodiscard]] render::Point bottom_bar_origin() const override { return origin; }
    sim::cmd::Result issue(const sim::cmd::Command& c) override { return session_->simulation().execute_now(c); }
    void message(int speaker, int dialog) override {
        messages.push_back(std::to_string(speaker) + "/" + std::to_string(dialog));
    }
    void own_message(const std::string& text) override { messages.push_back(text); }
    bool open_window(std::string_view /*name*/) override { return false; }
    void open_legacy(app::LegacyWindow w) override { legacy.push_back(w); }
    void redraw_map() override {}
    void view_bounds_changed() override {}
    void play_sound(std::string_view clip) override { sounds.emplace_back(clip); }
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}

    void click(render::Point p, ui::Button b = ui::Button::left) {
        desk->input().mouse_move(p);
        desk->input().mouse_button(b, true);
        desk->input().mouse_button(b, false);
    }
    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const { return fb.at({x, y}); }

    render::Point origin;
    formats::BitmapFont l16;
    formats::BitmapFont s16;
    formats::BitmapFont f8;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    std::vector<std::string> messages;
    std::vector<std::string> sounds;
    std::vector<app::LegacyWindow> legacy;

private:
    std::unique_ptr<app::GameSession> session_;
};

// A new game on a zeroed map (1 April, year 1, a Tuesday) advanced to `hour`.
std::unique_ptr<app::GameSession> make_game(int hour) {
    const fs::path root = oa4::test::unique_root("oa4-bank-test") / "game";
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

// Hit boxes of window 84 (at 320, 272): the centre of each.
const render::Point kTerm1{320 + 85 + 30, 272 + 33 + 10};
const render::Point kTerm2{320 + 145 + 30, 272 + 33 + 10};
const render::Point kLeft{320 + 216 + 9, 272 + 100 + 8};
const render::Point kRight{320 + 236 + 9, 272 + 100 + 8};
const render::Point kUp{320 + 227 + 8, 272 + 79 + 10};
const render::Point kDown{320 + 227 + 8, 272 + 118 + 10};
const render::Point kOk{320 + 161 + 50, 272 + 149 + 10};

struct Visit {
    explicit Visit(int hour) : ctx(make_game(hour)) {}
    bool open() { return wm.open(ctx, *app::find_window("bank")); }
    void press(render::Point p) {
        ctx.click(p);
        wm.update(ctx);
    }
    BankContext ctx;
    app::WindowManager wm;
};

}  // namespace

TEST_CASE("bank: closed outside office hours, the banker says so and nothing is drawn", "[app][windows][bank]") {
    Visit v(0);  // 0:00 on a Tuesday: before 9:00 -> text 8 of the banker (economy.md 9.1)
    const std::vector<std::uint8_t> before(v.ctx.fb.pixels().begin(), v.ctx.fb.pixels().end());
    CHECK_FALSE(v.open());
    CHECK(v.wm.empty());
    CHECK(v.ctx.messages == std::vector<std::string>{"28/8"});
    CHECK(v.ctx.sounds.empty());
    CHECK(v.ctx.legacy.empty());
    CHECK(std::vector<std::uint8_t>(v.ctx.fb.pixels().begin(), v.ctx.fb.pixels().end()) == before);
}

TEST_CASE("bank: opens as windows 83 and 84 with ENTRBANK, closes with Esc and restores the screen",
          "[app][windows][bank]") {
    Visit v(10);
    const std::vector<std::uint8_t> before(v.ctx.fb.pixels().begin(), v.ctx.fb.pixels().end());
    REQUIRE(v.open());
    CHECK(v.ctx.sounds == std::vector<std::string>{"ENTRBANK.VOC"});
    CHECK(v.ctx.legacy.empty());
    CHECK(v.ctx.messages.empty());
    // Frames at (32,272) and (320,272): border 0xBB, interior 0x0F.
    CHECK(v.ctx.at(32, 272) == ui::colour::black);
    CHECK(v.ctx.at(320, 272) == ui::colour::black);
    CHECK(v.ctx.at(40, 330) == kInterior);
    // The three terms: 1 JAHR is the chosen one (green), the others stay grey (capture: box 405..464 x 305..324).
    CHECK(v.ctx.at(406, 306) == kGreen);
    CHECK(v.ctx.at(464, 324) == kGreen);
    CHECK(v.ctx.at(466, 306) == kButton);
    // The rate in its grey box (552..575 x 285..298), the limit and the cursor cell beside the units cell.
    CHECK(v.ctx.at(553, 286) == kGreyBox);
    // The per-cent sign is ASC16L 'e' in the cell after the digit (568..575), black on the box like the digits.
    CHECK(v.ctx.at(568, 286) == 0);
    CHECK(v.ctx.at(569, 286) == kGreyBox);
    CHECK(v.ctx.at(481, 354) == kYellow);  // cursor box 480..486 x 353..370
    CHECK(v.ctx.at(487, 354) == kWhite);
    CHECK(v.ctx.at(481, 372) == kWhite);  // field is 352..371, the cursor box stops at 370
    // The due date of the new loan: today's day and month, the year of the term (box 400..495 x 394..407).
    CHECK(v.ctx.at(407, 395) == kGreyBox);
    CHECK(v.ctx.at(495, 406) == kGreyBox);
    CHECK(v.ctx.at(496, 395) == kWhite);
    // Right click closes (Esc); the background is back.
    v.ctx.click({300, 100}, ui::Button::right);
    v.wm.update(v.ctx);
    CHECK(v.wm.empty());
    CHECK(std::vector<std::uint8_t>(v.ctx.fb.pixels().begin(), v.ctx.fb.pixels().end()) == before);
}

TEST_CASE("bank: term buttons move the green highlight", "[app][windows][bank]") {
    Visit v(10);
    REQUIRE(v.open());
    v.press(kTerm2);
    CHECK(v.ctx.at(466, 306) == kGreen);
    CHECK(v.ctx.at(406, 306) == kButton);
    v.press(kTerm1);
    CHECK(v.ctx.at(406, 306) == kGreen);
    CHECK(v.ctx.at(466, 306) == kButton);
}

TEST_CASE("bank: the amount is entered digit by digit, the cursor follows and the amount is kept",
          "[app][windows][bank]") {
    Visit v(10);
    REQUIRE(v.open());
    // Digit up on the last digit (wraps 9 -> 0, no carry): amount 1 shows '1' on the cursor, units cell '0'.
    v.press(kUp);
    CHECK(v.ctx.at(481, 354) == kYellow);
    CHECK(v.ctx.at(480, 357) == ui::kNumberBoxForeground);  // glyph '1' (left column) over the cursor
    CHECK(v.ctx.at(488, 357) == ui::kNumberBoxForeground);  // the units cell '0'
    // One digit left: the cursor cell moves 8 px; the tens digit of the number is empty until it is raised.
    v.press(kLeft);
    CHECK(v.ctx.at(473, 354) == kYellow);
    v.press(kUp);  // 11 units
    CHECK(v.ctx.at(472, 357) == ui::kNumberBoxForeground);
    CHECK(v.ctx.at(480, 357) == ui::kNumberBoxForeground);
    v.press(kDown);
    v.press(kDown);  // 1 -> 0 -> 9 wraps without a borrow: 91 units
    CHECK(v.ctx.at(472, 357) == ui::kNumberBoxForeground);
    v.press(kRight);
    CHECK(v.ctx.at(481, 354) == kYellow);
    // Left at the leftmost digit stays; the cursor cell is left of the separators (digit 9 = cell 10 + 3 commas).
    for (int i = 0; i < 12; ++i) {
        v.press(kLeft);
    }
    CHECK(v.ctx.at(488 - 8 * (9 + 3) + 1, 354) == kYellow);
    // Closing and opening again: the last amount stays (DS:0x1B58), the cursor is back on the last digit.
    v.ctx.click({300, 100}, ui::Button::right);
    v.wm.update(v.ctx);
    REQUIRE(v.open());
    CHECK(v.ctx.at(481, 354) == kYellow);
    CHECK(v.ctx.at(480, 357) == ui::kNumberBoxForeground);  // the 1 of 91
    CHECK(v.ctx.at(472, 357) == ui::kNumberBoxForeground);  // the 9
}

TEST_CASE("bank: taking a loan fills the list, redraws it and shows the sum", "[app][windows][bank]") {
    Visit v(10);
    REQUIRE(v.open());
    const sim::GameState& s = v.ctx.session()->state();
    CHECK(s.loans == 0);
    CHECK(v.ctx.at(47, 328) == kInterior);  // list empty: no due-date box in the first row
    v.press(kUp);                           // 1 unit
    v.press(kTerm2);
    const std::int64_t cash = s.cash;
    v.press(kOk);
    REQUIRE(v.ctx.messages.empty());
    CHECK(s.loans == 1);
    CHECK(s.loan_slots[0].amount == 1);
    CHECK((s.loan_slots[0].due >> 16U) == 3U);  // year 1 + 2 years
    CHECK(s.cash == cash + 1);                  // discount loan: amount minus interest (0 here)
    CHECK(v.ctx.at(47, 328) == kGreyBox);       // the first row: due date box
    CHECK(v.ctx.at(40 + 95, 335) == kGreyBox);
    // SUMME: '1' and the units cell '0' at the right edge (last cell at x 304, y 425).
    CHECK(v.ctx.at(304, 428) == ui::kNumberBoxForeground);
    CHECK(v.ctx.at(296, 428) == ui::kNumberBoxForeground);
}

TEST_CASE("bank: refusals of the banker (amount 0, over the limit) keep the window open", "[app][windows][bank]") {
    Visit v(10);
    REQUIRE(v.open());
    v.press(kOk);  // amount 0 -> text 0x59, size class 0 (loans + amount below 5 digits)
    CHECK(v.ctx.messages == std::vector<std::string>{"28/89"});
    CHECK(v.wm.size() == 1);
    v.ctx.messages.clear();
    for (int i = 0; i < 8; ++i) {
        v.press(kLeft);
    }
    v.press(kUp);  // 100,000,000 units: far above the limit of this tiny company, 9 digits -> size class 2
    v.press(kOk);
    CHECK(v.ctx.messages == std::vector<std::string>{"30/88"});
    CHECK(v.ctx.session()->state().loans == 0);
    CHECK(v.wm.size() == 1);
}

TEST_CASE("bank: in widescreen windows 83 and 84 move with the centred bottom bar, the buttons too",
          "[app][windows][bank][layout]") {
    const render::Point o{160, 60};  // ui::bottom_bar_origin at 960 x 540
    BankContext ctx(make_game(10), {960, 540}, o);
    app::WindowManager wm;
    REQUIRE(wm.open(ctx, *app::find_window("bank")));
    CHECK(ctx.at(o.x + 32, o.y + 272) == ui::colour::black);
    CHECK(ctx.at(o.x + 320, o.y + 272) == ui::colour::black);
    CHECK(ctx.at(o.x + 40, o.y + 330) == kInterior);
    CHECK(ctx.at(40, 330) == 0x33);
    CHECK(2 * o.x + 640 == 960);  // the original's screen is centred
    // The buttons at their moved places: the term highlight and the digit cursor follow them.
    ctx.click({kTerm2.x + o.x, kTerm2.y + o.y});
    wm.update(ctx);
    CHECK(ctx.at(o.x + 466, o.y + 306) == kGreen);
    ctx.click({kUp.x + o.x, kUp.y + o.y});
    wm.update(ctx);
    CHECK(ctx.at(o.x + 481, o.y + 354) == kYellow);
    ctx.click({0, 0}, ui::Button::right);
    wm.update(ctx);
    CHECK(wm.empty());
}
