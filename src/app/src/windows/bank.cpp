// Bank in A4.FMT form: windows 83 (FÄLLIGE KREDITE) and 84 (DIESER KREDIT), docs/spec/ui.md 15.2, economy.md 9.
// Package G9. The hooks 58ff:031c / 58ff:0522 draw the dynamic content; positions below are measured on the
// capture of the original (bottombar/06_bank) where it exists, see the notes at each constant.
#include "oa4/sim/bank.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <optional>
#include <string>

#include "factories.hpp"
#include "oa4/app/news_notices.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/number_print.hpp"

namespace oa4::app::factory {
namespace {

constexpr render::Point kClassic83{32, 272};  // 640x480; moved with the bottom bar
constexpr render::Point kClassic84{320, 272};
constexpr render::Point kHitOrigin{32, 192};  // ui.md 15.2: the event call's offset

// Hit ids of window 84's boxes (economy.md 9.2): terms, digit cursor, digit up / down, OK.
constexpr std::uint16_t kTerm1 = 1000;
constexpr std::uint16_t kLeft = 1003;
constexpr std::uint16_t kRight = 1004;
constexpr std::uint16_t kUp = 1005;
constexpr std::uint16_t kDown = 1006;
constexpr std::uint16_t kOk = 1007;

constexpr int kBankerPortrait = 0x1C;  // economy.md 9.1 (refusals carry 0x1C + size class themselves, 9.3)
constexpr int kRichText = 0x5A;        // no loans for rich companies (economy.md 9.2)
constexpr int kDigits = 9;
constexpr std::int32_t kMaxShown = 999'999'999;
constexpr std::uint8_t kTermSelected = 0xCB;  // green of the chosen term button (capture)
constexpr std::uint8_t kRateBox = 0x0C;       // grey box behind the rate and the due date (capture)
constexpr std::uint8_t kCursor = 0xB7;        // yellow digit cursor (capture)
constexpr std::int32_t kMaxCells = 13;        // nine digits, the units cell and three separators

// DS:0x1B58 "the last amount is kept when the window closes" (economy.md 9.2): per game, outside the window object.
// Keyed on GameSession::id(), not the address: a new session can reuse a destroyed one's address.
struct Remembered {
    std::uint64_t session = 0;  // GameSession::id()
    std::int32_t amount = 0;
};
Remembered g_remembered;

std::int32_t pow10(int n) {
    std::int32_t p = 1;
    for (int i = 0; i < n; ++i) {
        p *= 10;
    }
    return p;
}

// The status clock's month names of the German EXE (JANFEBMARAPRMAI...) and in English, in the language of the bank
// windows (WindowContext::window_language, #169).
std::string month_name(Language language, unsigned month) {
    static constexpr std::array<const char*, 12> de{"JAN", "FEB", "MAR", "APR", "MAI", "JUN",
                                                    "JUL", "AUG", "SEP", "OKT", "NOV", "DEZ"};
    static constexpr std::array<const char*, 12> en{"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                                    "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    if (month < 1 || month > 12) {
        return "???";
    }
    return (language == Language::de ? de : en)[month - 1];
}

class BankWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        GameSession* session = ctx.session();
        if (session == nullptr) {
            return Step::close;
        }
        // The opening check fixes the visit's interest rate (ui.md 8.4, economy.md 9.1).
        const sim::cmd::Result opening = ctx.issue(sim::cmd::BankOpen{});
        if (!opening.ok()) {
            OA4_LOG_INFO("app", "bank refused: {} message ({:#x}, {:#x})", sim::cmd::reason_name(opening.reason),
                         opening.message_a, opening.message_b);
            if (opening.message_a == 0) {
                // Bank closed by a news event: the original's message 0x404 is not in the spec yet; its text goes
                // through the message buffer (58ff:004a, #160).
                ctx.message_buffer(kBankClosedText);
                ctx.own_message(text(Text::bank_closed, ctx.language()));
            } else {
                ctx.message(opening.message_a, opening.message_b);
            }
            return Step::close;
        }
        if (g_remembered.session == session->id()) {
            amount_ = g_remembered.amount;
        } else {
            g_remembered = {session->id(), 0};
            amount_ = 0;
        }
        OA4_LOG_INFO("app", "bank open: rate {} %, limit {} units, loans {} units", opening.code,
                     sim::bank::loan_limit(session->state(), session->rules()), session->state().loans);
        ctx.play_sound("ENTRBANK.VOC");  // 58ff:0060; the sound board is package G12
        const render::Point o = ctx.bottom_bar_origin();
        at83_ = {kClassic83.x + o.x, kClassic83.y + o.y};
        at84_ = {kClassic84.x + o.x, kClassic84.y + o.y};
        set_hit_offset({kHitOrigin.x + o.x, kHitOrigin.y + o.y});
        draw(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        GameSession* session = ctx.session();
        if (session == nullptr || code < kTerm1 || code > kOk) {
            return Step::keep;
        }
        const sim::GameState& s = session->state();
        if (s.cash > session->rules().params.bank_rich_cash) {
            ctx.message(kBankerPortrait, kRichText);
            return Step::keep;
        }
        const std::int32_t place = pow10(kDigits - 1 - cursor_);
        const std::int32_t digit = (amount_ / place) % 10;
        switch (code) {
            case kTerm1:
            case kTerm1 + 1:
            case kTerm1 + 2:
                term_ = static_cast<unsigned>(code - kTerm1 + 1);
                break;
            case kLeft:
                cursor_ = std::max(0, cursor_ - 1);
                break;
            case kRight:
                cursor_ = std::min(kDigits - 1, cursor_ + 1);
                break;
            case kUp:  // wraps 9 -> 0 without a carry
                amount_ += digit == 9 ? -9 * place : place;
                break;
            case kDown:
                amount_ += digit == 0 ? 9 * place : -place;
                break;
            default:
                take_loan(ctx);
                break;
        }
        g_remembered = {session->id(), amount_};
        redraw(ctx);
        return Step::keep;
    }

private:
    void draw(WindowContext& ctx) {
        // The software pointer stays hidden for the whole redraw: draw_list / draw_loan paint straight onto the canvas,
        // and a pointer shown meanwhile would save its under-image before the green term button and restore the old
        // grey button as an imprint later (issue #50).
        const ui::CursorPause pause(ctx.desktop());
        draw_fmt(ctx, 83, at83_);
        draw_fmt(ctx, 84, at84_);
        draw_list(ctx);
        draw_loan(ctx);
    }

    // A redraw in place: the saved backgrounds go back first (ui.md 2.5), then both windows are drawn again.
    void redraw(WindowContext& ctx) {
        const ui::CursorPause pause(ctx.desktop());  // see draw(): one hidden span from restore to the last paint
        close_fmt_windows(ctx);
        draw(ctx);
    }

    // OK button, loan_take 58ff:0788 (economy.md 9.3).
    void take_loan(WindowContext& ctx) {
        const sim::GameState& s = ctx.session()->state();  // read-only: the loan goes through LoanTake
        const sim::cmd::Result out = ctx.issue(sim::cmd::LoanTake{.amount = amount_, .term = static_cast<int>(term_)});
        OA4_LOG_INFO("app", "loan of {} units for {} year(s) at {} %: {}, slot {}, interest {}", amount_, term_,
                     s.bank_rate, sim::cmd::reason_name(out.reason), out.index, out.amount);
        switch (out.reason) {
            case sim::cmd::Reason::none:
                if (out.news) {
                    OA4_LOG_INFO("app", "big-loan news 0x32 (the news picture show is not implemented yet)");
                }
                break;
            case sim::cmd::Reason::no_loan_slot:
                if (out.message_a != 0) {  // English floppy: the banker's dialogue line (#274)
                    ctx.message(out.message_a, out.message_b);
                    break;
                }
                ctx.message_buffer(kLoanSlotsText);                         // 58ff:0850 (#160)
                ctx.own_message(text(Text::no_loan_slot, ctx.language()));  // original message 0x404, not in the spec
                break;
            default:
                if (out.message_a != 0) {
                    ctx.message(out.message_a, out.message_b);
                } else {
                    OA4_LOG_WARN("app", "loan refused without a banker text: {}", sim::cmd::reason_name(out.reason));
                }
                break;
        }
    }

    // 58ff:031c: title number, the loan rows (empty slots skipped, the original compacts them) and SUMME.
    void draw_list(WindowContext& ctx) const {
        const GameSession& session = *ctx.session();
        const sim::GameState& s = session.state();
        ui::Canvas& canvas = ctx.desktop().canvas();
        const ui::FmtFonts& fonts = ctx.desktop().resources().fonts;
        const formats::BitmapFont& font = *fonts.asc16l;
        const std::int32_t x = at83_.x;
        const std::int32_t y = at83_.y;
        number(canvas, font, s.cash, x + 264, y + 12, ui::number_format::grey);  // capture: the title bar's number
        std::int32_t row = 0;
        for (const sim::Loan& loan : s.loan_slots) {
            if (loan.empty()) {
                continue;
            }
            // No capture of a filled list: the columns follow the header boxes (due date, rate, total), each row
            // sits on its rule like SUMME.
            const std::int32_t ty = y + 54 + 18 * row;
            const unsigned month = (loan.due >> 8U) & 0xFFU;
            draw_due(canvas, font, loan.due, month, ctx.window_language(83), x + 8, ty);
            draw_rate(canvas, fonts, loan.rate, x + 137 + 20, ty);
            number(canvas, font, loan.amount, x + 272, ty, ui::number_format::grey);
            ++row;
        }
        number(canvas, font, sim::bank::loans_total(s), x + 272, y + 153, ui::number_format::grey);
    }

    // 58ff:0522: rate, term button, limit, the amount with its cursor, interest and due date.
    void draw_loan(WindowContext& ctx) const {
        const GameSession& session = *ctx.session();
        const sim::GameState& s = session.state();
        const sim::RuleOptions& rules = session.rules();
        ui::Canvas& canvas = ctx.desktop().canvas();
        const ui::FmtFonts& fonts = ctx.desktop().resources().fonts;
        const formats::BitmapFont& font = *fonts.asc16l;
        const std::int32_t x = at84_.x;
        const std::int32_t y = at84_.y;

        draw_rate(canvas, fonts, s.bank_rate, x + 240, y + 13);

        // The chosen term: its button (the three `C` boxes of window 84 at y 33) in green with white text.
        draw_term(ctx, canvas, font, x, y);

        // MAX.: the limit as the window shows it, 0 when cash is above the rich limit (economy.md 9.2).
        std::int32_t limit = std::clamp(sim::bank::loan_limit(s, rules), 0, kMaxShown);
        if (s.cash > rules.params.bank_rich_cash) {
            limit = 0;
        }
        number(canvas, font, limit, x + 168, y + 59, ui::number_format::grey);

        // KREDIT with the digit cursor, ZINSEN, FÄLLIG.
        const std::int32_t last_cell = x + 168;
        const std::int32_t amount_y = y + 84;
        number(canvas, font, amount_, last_cell, amount_y, ui::number_format::box);
        draw_cursor(canvas, font, last_cell, amount_y);
        const std::int32_t interest = sim::bank::loan_interest(s, amount_, s.bank_rate, term_, rules.params);
        number(canvas, font, interest, last_cell, y + 103, ui::number_format::box);
        // Due date: today's day and month, the year of the term (economy.md 9.3 step 5).
        const unsigned due_year = static_cast<unsigned>(s.year) + term_;
        const std::uint32_t due = sim::pack_date(due_year, s.month, s.day);
        draw_due(canvas, font, due, s.month, ctx.window_language(84), x + 80, y + 122);
    }

    // The amount's cursor cell: yellow behind the digit being edited (capture: beside the units cell at 0).
    void draw_cursor(ui::Canvas& canvas, const formats::BitmapFont& font, std::int32_t last_cell,
                     std::int32_t y) const {
        const std::int32_t from_right = kDigits - 1 - cursor_ + 1;  // cell index, the units cell is 0
        const std::int32_t cell_x = last_cell - 8 * (from_right + from_right / 3);
        canvas.box(cell_x, y - 3, cell_x + 6, y + 14, kCursor);
        const std::string cells = ui::number_cells(amount_, kMaxCells, ui::number_format::box);
        const std::size_t index = static_cast<std::size_t>(from_right);
        if (index < cells.size()) {
            canvas.glyph_transparent(font, static_cast<std::uint8_t>(cells[cells.size() - 1 - index]), cell_x, y,
                                     ui::kNumberBoxForeground, 14);
        }
    }

    // A money field: only the cells of the number are drawn (the cursor and the labels stay untouched), so the field
    // width given to the shared printer is the number's own cell count (no blank cells to the left).
    static void number(ui::Canvas& canvas, const formats::BitmapFont& font, std::int64_t value, std::int32_t x,
                       std::int32_t y, ui::NumberFormat format) {
        const auto width = static_cast<std::int32_t>(ui::number_cells(value, kMaxCells, format).size());
        ui::draw_number(canvas, font, value, x, y, width, format);
    }

    // "01 APR J 002" in the grey box (capture: 96 x 14 at the FÄLLIG field).
    static void draw_due(ui::Canvas& canvas, const formats::BitmapFont& font, std::uint32_t due, unsigned month,
                         Language language, std::int32_t x, std::int32_t y) {
        // The German build's order; an English window uses the English builds' "Y 002 APR 01" (date_draw, #169, #280).
        const std::string text_due =
            language == Language::de
                ? std::format("{:02} {} J {:03}", due & 0xFFU, month_name(language, month), due >> 16U)
                : std::format("Y {:03} {} {:02}", due >> 16U, month_name(language, month), due & 0xFFU);
        canvas.box(x, y, x + 8 * static_cast<std::int32_t>(text_due.size()) - 1, y + 13, kRateBox);
        std::int32_t pen = x;
        for (const char c : text_due) {
            canvas.glyph_inverse(font, static_cast<std::uint8_t>(c), pen, y, kRateBox, 14, 0);
            pen += 8;
        }
    }

    // "9%": the number in the 16-pixel font in a grey box (capture: 24 x 14); the percent sign is the next cell, the
    // ASC16L glyph of code 'e' (the font's small per-cent sign, glyph rows 6..12; capture of the Bank window).
    static void draw_rate(ui::Canvas& canvas, const ui::FmtFonts& fonts, std::int32_t rate, std::int32_t digit_x,
                          std::int32_t y) {
        const std::string digits = std::to_string(rate);
        const std::int32_t left = digit_x - 8 * (static_cast<std::int32_t>(digits.size()) - 1);
        canvas.box(std::min(left, digit_x - 8), y, digit_x + 15, y + 13, kRateBox);
        std::int32_t pen = left;
        for (const char c : digits) {
            canvas.glyph_inverse(*fonts.asc16l, static_cast<std::uint8_t>(c), pen, y, kRateBox, 14, 0);
            pen += 8;
        }
        canvas.glyph_inverse(*fonts.asc16l, static_cast<std::uint8_t>('e'), digit_x + 8, y, kRateBox, 14, 0);
    }

    void draw_term(WindowContext& ctx, ui::Canvas& canvas, const formats::BitmapFont& font, std::int32_t x,
                   std::int32_t y) const {
        const formats::A4Fmt* fmt = ctx.desktop().resources().fmt;
        if (fmt == nullptr) {
            return;
        }
        unsigned index = 0;
        for (const formats::FmtRecord& r : fmt->window(84).records) {
            if (r.type != 'C' || r.numbers.size() < 4 || r.numbers[1] != 33 || ++index != term_) {
                continue;
            }
            const std::int32_t bx = x + r.numbers[0];
            const std::int32_t by = y + r.numbers[1];
            canvas.box(bx, by, bx + r.numbers[2] - 1, by + r.numbers[3] - 1, kTermSelected);
            const std::int32_t offset = ui::FmtRenderer::centred_text_offset(r.numbers[2], r.text.size());
            ui::draw_text16(canvas, font, r.text, bx + offset + 1, by + 1 + 3, ui::colour::white);
            return;
        }
    }

    render::Point at83_ = kClassic83;  // windows 83 and 84 on the canvas
    render::Point at84_ = kClassic84;
    int cursor_ = kDigits - 1;
    unsigned term_ = 1;
    std::int32_t amount_ = 0;
};

}  // namespace

void reset_bank_memory() noexcept {
    g_remembered = Remembered{};
}

std::unique_ptr<GameWindow> bank(const WindowEntry& /*entry*/) {
    return std::make_unique<BankWindow>();
}

}  // namespace oa4::app::factory
