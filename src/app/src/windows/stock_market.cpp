// Börse: the stock market (docs/spec/ui.md 15.1, 8.4; city-and-market.md 4). Package G8.
//
// stock_window 518d:0278: the opening check (command stock_open), STOCK.VOC, the whole screen saved and STOCK.256
// drawn on palette PLTJ.COL bank 2, window 81 (company list) at (32, 100) and window 82 (INFO / trade) at (304, 100)
// with the hit origin (32, 176), the scroll bar of the list, then the button loop. Closing restores the screen and the
// map palette and runs the news rule of 518d:0784 (command stock_close). Every position and colour below comes from
// the routines named at the functions (Ghidra on the German CD's _.EXE): 518d:088c (list), 518d:0b5e (INFO),
// 518d:0cd6 / 0dc0 (buy / sell part), 1822:300e..336c (digit field), 1822:1362 (button mark), 337a:02fa (scroll bar).
#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "factories.hpp"
#include "month_chart.hpp"
#include "oa4/app/news_notices.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/ui/number_print.hpp"

namespace oa4::app::factory {
namespace {

constexpr render::Point kList{32, 100};       // window 81
constexpr render::Point kInfo{304, 100};      // window 82
constexpr render::Point kHitOrigin{32, 176};  // the event call's offset (ui.md 15.1)
constexpr std::int32_t kScreenSave = 0x1800;  // background slot of the whole screen (winbg_save in 518d:0278)
constexpr std::int32_t kInfoHitBase = 9;      // window 82's boxes continue window 81's numbering

// Hit ids (ui.md 15.1).
constexpr std::uint16_t kUp = 1000;
constexpr std::uint16_t kDown = 1002;
constexpr std::uint16_t kFirstRow = 1003;
constexpr std::uint16_t kBuy = 1009;
constexpr std::uint16_t kSell = 1010;
constexpr std::uint16_t kCursorLeft = 1011;
constexpr std::uint16_t kCursorRight = 1012;
constexpr std::uint16_t kDigitUp = 1013;
constexpr std::uint16_t kDigitDown = 1014;
constexpr std::uint16_t kOk = 1015;
constexpr std::uint16_t kTrendKey = 0x40;  // '@': market trend state 8 (city-and-market.md 4.4)

constexpr std::int32_t kRows = 6;
constexpr auto kCompanies = static_cast<std::int32_t>(sim::kCompanyCount);
constexpr std::int32_t kRowPitch = 19;
constexpr std::int32_t kTrackSeries = 11;  // ui.md 2.11: the list's scroll-bar track
constexpr std::int32_t kWeekSeries = 12;   // the 13-week chart

// Palette indices.
constexpr std::uint8_t kGrey = 0x0B;
constexpr std::uint8_t kInterior = 0x0F;
constexpr std::uint8_t kInk = 0xBB;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kGreen = 0xCB;
constexpr std::uint8_t kYellow = 0xB7;
constexpr std::uint8_t kDark = 0x90;
constexpr std::uint8_t kDigitInk = 0;  // 2965:42cf writes 0 for every set glyph pixel, whatever the style says
constexpr std::uint32_t kCellRows = 14;

// Messages of the original (show_message speaker, text).
constexpr int kBroker = 0x1F;
constexpr int kBrokerVoice = 0x407;  // own text, speaker 0x1F variant 0
constexpr int kTextZero = 0x59;
constexpr int kTextVolumeZero = 0x0D;
constexpr int kTextNoHolding = 0x0B;
constexpr int kTextOverHeld = 0x5B;
constexpr int kCashSpeaker = 0x21;
constexpr int kTextCash = 0x0C;

// Own texts of the EXE (German CD, DS:0x58BB and DS:0x5922, game encoding: h = Ü, g = Ö) and their English form.
std::string offer_text(Language language, std::string_view company) {
    return language == Language::de
               ? std::format("EINMALIGE GELEGENHEIT FhR EIN gFFENTLICHES KAUFANGEBOT DER {} -AKTIEN !", company)
               : std::format("A UNIQUE CHANCE FOR A PUBLIC TAKEOVER BID FOR {} SHARES !", company);
}
std::string volume_text(Language language, std::int32_t shown) {
    return language == Language::de ? std::format("ACHTUNG : UNS WERDEN NUR {} AKTIEN ANGEBOTEN", shown)
                                    : std::format("NOTE : ONLY {} SHARES ARE OFFERED TO US", shown);
}

// The window's globals that outlive a visit (DS:0x16BA..0x16CA, 0xAE44): per game, like the original's data segment.
struct Remembered {
    std::uint64_t session = 0;  // GameSession::id()
    std::int32_t top = 0;       // DS:0x16C0, first list row
    std::int32_t row = 0;       // DS:0x16BA, chosen row 0..5
    std::int32_t mode = 0;      // DS:0x16BC, 0 buy, 1 sell
    std::int32_t company = 0;   // DS:0x16BE
    std::int64_t quantity = 0;  // DS:0xAE44, the field being edited
    std::int64_t buy_qty = 0;   // DS:0x16C6 / 0xAE4C
    std::int64_t sell_qty = 0;  // DS:0x16CA / 0xAE48
};
Remembered g_remembered;

// 2965:3918: every pixel `from` in the rectangle becomes `to`.
void replace_colour(ui::Canvas& canvas, std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                    std::uint8_t from, std::uint8_t to) {
    render::Framebuffer8& fb = canvas.framebuffer();
    for (std::int32_t y = std::max(y1, 0); y <= std::min(y2, fb.height() - 1); ++y) {
        const std::span<std::uint8_t> line = fb.row(y);
        for (std::int32_t x = std::max(x1, 0); x <= std::min(x2, fb.width() - 1); ++x) {
            auto& p = line[static_cast<std::size_t>(x)];
            if (p == from) {
                p = to;
            }
        }
    }
}

// One cell of the number font (28ad:000a -> 2965:42cf): `code` is the character, 14 rows opaque on `ground`. Code
// 'j' (cell 0x4A) is the one cell drawn upside down: the falling-price triangle.
void cell(ui::Canvas& canvas, const formats::BitmapFont& font, char code, std::int32_t x, std::int32_t y,
          std::uint8_t ground) {
    if (code != 'j') {
        canvas.glyph_inverse(font, static_cast<std::uint8_t>(code), x, y, ground, kCellRows, kDigitInk);
        return;
    }
    const std::size_t index = static_cast<std::size_t>(code) - formats::BitmapFont::kFirstCode;
    if (index >= font.glyph_count() || font.cell_height() < 16) {
        return;
    }
    const std::span<const std::uint8_t> bits = font.glyph(index);
    for (std::uint32_t r = 0; r < kCellRows; ++r) {
        const std::uint8_t row_bits = bits[15 - r];
        for (std::int32_t c = 0; c < 8; ++c) {
            const bool set = (row_bits & (0x80U >> static_cast<unsigned>(c))) != 0;
            canvas.pixel(x + c, y + static_cast<std::int32_t>(r), set ? kDigitInk : ground);
        }
    }
}

// number_print 28ad:0150: the field right-aligned with its last cell at x, padded with blank cells to `width`.
void number(ui::Canvas& canvas, const formats::BitmapFont& font, std::int64_t value, std::int32_t x, std::int32_t y,
            std::int32_t width, ui::NumberFormat format) {
    const std::string cells = ui::number_cells(value, width, format);
    const std::uint8_t ground = format.white_box ? ui::kNumberBoxBackground : ui::kNumberGreyBackground;
    const auto total = std::max<std::size_t>(cells.size(), static_cast<std::size_t>(width));
    std::int32_t pen = x;
    for (std::size_t i = 0; i < total; ++i) {
        cell(canvas, font, i < cells.size() ? cells[cells.size() - 1 - i] : ' ', pen, y, ground);
        pen -= ui::kNumberCellPitch;
    }
}

constexpr ui::NumberFormat kPrice{.units_cell = false, .separators = false, .sign = true};
constexpr ui::NumberFormat kChange{.units_cell = false, .separators = false};

class StockWindow final : public GameWindow {
public:
    StockWindow() { set_wheel_codes(kUp, kDown); }

    Step open(WindowContext& ctx) override {
        GameSession* session = ctx.session();
        if (session == nullptr) {
            return Step::close;
        }
        held_at_open_ = session->state().shares_total;  // DS:0x1ABE before the list recomputes it
        const sim::cmd::Result opening = ctx.issue(sim::cmd::StockOpen{});
        if (!opening.ok()) {
            OA4_LOG_INFO("app", "stock exchange closed: {} message ({:#x}, {:#x})",
                         sim::cmd::reason_name(opening.reason), opening.message_a, opening.message_b);
            if (opening.message_a != 0) {
                ctx.message(opening.message_a, opening.message_b);
            }
            return Step::close;
        }
        load_names(ctx);
        ctx.play_sound("STOCK.VOC");  // 518d:02c2, before the screen is saved
        ui::Desktop& desk = ctx.desktop();
        // The 640x480 screen sits in the centred dialog area (widescreen; (0, 0) in Classic), every position below is
        // the original's plus that origin.
        o_ = ctx.dialog_origin();
        picture_drawn_ = desk.draw_picture("STOCK.256", o_.x, o_.y, kScreenSave);
        ctx.set_palette(PaletteChoice{.file = "PLTJ.COL", .bank = 2});
        offer_messages(ctx);
        if (g_remembered.session != session->id()) {
            g_remembered = Remembered{.session = session->id()};
        }
        mem_ = g_remembered;
        cursor_ = 0;
        set_hit_offset(at(kHitOrigin));
        draw_fmt(ctx, 81, at(kList));
        draw_list(ctx);  // window 81's hook 518d:079e
        draw_fmt(ctx, 82, at(kInfo), kInfoHitBase);
        draw_info(ctx);  // window 82's hook 518d:0b5e
        draw_scroll_bar(ctx);
        opened_ = true;
        OA4_LOG_INFO("app", "stock exchange open: top {}, company {}, mode {}, shares held {}, value {}", mem_.top,
                     mem_.company, mem_.mode, session->state().shares_total, opening.code);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        GameSession* session = ctx.session();
        if (session == nullptr) {
            return Step::close;
        }
        const ui::CursorPause pause(ctx.desktop());
        const bool hovered = ctx.desktop().hover().suspend(ctx.desktop().canvas());
        handle(ctx, code);
        ctx.desktop().hover().resume(ctx.desktop().canvas(), hovered);
        g_remembered = mem_;
        return Step::keep;
    }

    void close(WindowContext& ctx) override {
        if (!opened_) {
            return;  // refused at opening: nothing was drawn
        }
        // 518d:0278 on Esc: the edited quantity goes back to its mode's slot.
        (mem_.mode == 0 ? mem_.buy_qty : mem_.sell_qty) = mem_.quantity;
        g_remembered = mem_;
        close_fmt_windows(ctx);
        if (picture_drawn_) {
            ctx.desktop().close_window(kScreenSave, o_.x, o_.y);
        }
        ctx.set_palette(std::nullopt);
        const sim::cmd::Result r =
            ctx.issue(sim::cmd::StockClose{.held_at_open = held_at_open_, .trend_key = trend_key_ ? 1 : 0});
        OA4_LOG_INFO("app", "stock exchange closed: shares held {} (at opening {}), news 0x26 {}", r.code,
                     held_at_open_, r.news ? "raised (the news picture show is not implemented yet)" : "no");
    }

    [[nodiscard]] bool shrinks_map_view() const noexcept override { return true; }  // DS:0x16B8 (3df6:1ef0)

    [[nodiscard]] bool wheel_can_scroll(WindowContext& /*ctx*/, int dir) override {
        return dir < 0 ? mem_.top > 0 : mem_.top < kCompanies - kRows;
    }
    // Issue 82: the same as a click on the neighbouring row.
    bool wheel_select(WindowContext& ctx, int dir) override {
        const std::int32_t row = mem_.row + dir;
        if (row < 0 || row >= kRows) {
            return false;
        }
        on_event(ctx, static_cast<std::uint16_t>(kFirstRow + row));
        return true;
    }

private:
    void handle(WindowContext& ctx, std::uint16_t code) {
        const sim::GameState& s = ctx.session()->state();
        if (code == kTrendKey) {
            trend_key_ = true;  // 518d:06c6: only an unshifted '@' gives 0x40 (Shift / AltGr make it 0x2xx / 0x8xx)
            return;
        }
        if (code == kUp || code == kDown) {
            const std::int32_t top = code == kUp ? mem_.top - 1 : mem_.top + 1;
            if (top < 0 || top > kCompanies - kRows) {
                return;  // 337a:02b8 / 02d6 report no change
            }
            mem_.top = top;
            draw_scroll_bar(ctx);
            redraw_rows(ctx);  // 518d:07b0
            choose(ctx, mem_.row);
            return;
        }
        if (code >= kFirstRow && code < kFirstRow + kRows) {
            if (code - kFirstRow != mem_.row) {
                choose(ctx, code - kFirstRow);
                mark(ctx, kFirstRow + mem_.row, kFirstRow, kFirstRow + kRows - 1);
            }
            return;
        }
        if (code == kBuy || code == kSell) {
            const std::int32_t mode = code == kBuy ? 0 : 1;
            if (mode != mem_.mode) {
                if (mode == 0) {
                    buy_part(ctx);
                } else {
                    sell_part(ctx, false);
                }
                mem_.mode = mode;
                mark(ctx, kBuy + mem_.mode, kBuy, kSell);
            }
            return;
        }
        if (code >= kCursorLeft && code <= kDigitDown) {
            if (mem_.mode == 1 && s.shares_held.at(static_cast<std::size_t>(mem_.company)) == 0) {
                ctx.message(kBroker, kTextNoHolding);
                return;
            }
            edit_quantity(ctx, code);
            return;
        }
        if (code == kOk) {
            if (mem_.mode == 0) {
                buy(ctx);
            } else {
                sell(ctx);
            }
        }
    }

    // A company row was chosen (or the list scrolled): quantities reset, INFO drawn again.
    void choose(WindowContext& ctx, std::int32_t row) {
        mem_.row = row;
        mem_.company = mem_.top + row;
        mem_.quantity = 0;
        mem_.buy_qty = 0;
        mem_.sell_qty = 0;
        draw_info(ctx);
    }

    void load_names(WindowContext& ctx) {
        std::vector<std::uint8_t> brand;
        if (ui::PictureSource* src = ctx.desktop().resources().pictures; src != nullptr) {
            brand = src->data_file("BRAND.DAT");
        }
        for (std::size_t i = 0; i < names_.size(); ++i) {
            names_[i].clear();
            for (std::size_t k = i * 9; k < i * 9 + 8 && k < brand.size() && brand[k] != 0; ++k) {
                names_[i].push_back(static_cast<char>(brand[k]));
            }
        }
        if (brand.size() < 9 * names_.size()) {
            OA4_LOG_WARN("app", "BRAND.DAT has {} bytes (36 names of 9 expected); company names missing", brand.size());
        }
    }

    // 518d:01c0: for every company 1..35 whose free volume would give the majority, the broker's offer.
    void offer_messages(WindowContext& ctx) const {
        const sim::city::City* city = ctx.session()->simulation().city();
        if (city == nullptr) {
            return;
        }
        const sim::GameState& s = ctx.session()->state();
        for (unsigned i = 1; i < sim::kCompanyCount; ++i) {
            const unsigned volume = city->state.market.volume.at(i);
            const unsigned half = city->tables.outstanding(i) / 2U;
            const unsigned held = s.shares_held.at(i);
            if (volume != 0 && held < half + 1 && half < ((volume + held) & 0xFFFFU)) {
                // 69 bytes + the name: always past the buffer (#160).
                ctx.message_buffer(kStockOfferText, names_.at(i));
                ctx.own_message(offer_text(ctx.language(), names_.at(i)));
            }
        }
    }

    // --- window 81 ----------------------------------------------------------------------------------------------

    // 518d:07b0: the name boxes back to grey, then the list.
    void redraw_rows(WindowContext& ctx) {
        ui::Canvas& canvas = ctx.desktop().canvas();
        for (std::int32_t r = 0; r < kRows; ++r) {
            const std::int32_t y = at(kList).y + 32 + (kRowPitch * r);
            canvas.box(at(kList).x + 24, y, at(kList).x + 103, y + 17, kGrey);
        }
        draw_list(ctx);
    }

    // 518d:088c: names, prices, weekly change, holdings, the two totals (recomputed by stock_open and every trade)
    // and the mark of the chosen row.
    void draw_list(WindowContext& ctx) {
        const sim::GameState& s = ctx.session()->state();
        ui::Canvas& canvas = ctx.desktop().canvas();
        const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
        if (font == nullptr) {
            return;
        }
        const render::Point list = at(kList);
        const std::int32_t x = list.x;
        for (std::int32_t r = 0; r < kRows; ++r) {
            const auto c = static_cast<std::size_t>(mem_.top + r);
            const std::int32_t y = list.y + 35 + (kRowPitch * r);
            ui::draw_text16(canvas, *font, names_.at(c), x + 32, y, kInk);
            const std::int32_t price = s.share_price.at(c);
            const std::int32_t change = price - static_cast<std::int32_t>(s.share_price2.at(c));
            number(canvas, *font, price, x + 144, y, 5, kPrice);
            // 28ad:0a76: a blank cell, the triangle (rising / falling) left of the field, then |change|.
            cell(canvas, *font, 'e', x + 200, y, kInterior);
            if (change != 0) {
                cell(canvas, *font, change < 0 ? 'j' : 'k', x + 168, y - 2, kInterior);
            }
            number(canvas, *font, change, x + 200, y, 4, kChange);
            const std::int32_t held = s.shares_held.at(c);
            if (held < 101) {
                number(canvas, *font, held, x + 256, y, 6, ui::number_format::grey_signed);
            } else {  // hundreds of shares, the units cell replaced by "K"
                number(canvas, *font, held / 100, x + 256, y, 6, ui::number_format::grey_signed);
                canvas.box(x + 256, y - 2, x + 263, y + 13, kInterior);
                ui::draw_text16(canvas, *font, "K", x + 256, y, kInk);
            }
        }
        number(canvas, *font, s.shares_total, x + 256, list.y + 152, 12, ui::number_format::grey_signed);
        number(canvas, *font, s.shares, x + 256, list.y + 171, 14, ui::number_format::grey_signed);
        mark(ctx, kFirstRow + mem_.row, kFirstRow, kFirstRow + kRows - 1);
    }

    // 337a:02fa: the track (P 81, series 11) at (40, 152) with the white thumb; 6 of 36 rows visible.
    void draw_scroll_bar(WindowContext& ctx) const {
        ui::Canvas& canvas = ctx.desktop().canvas();
        const std::int32_t x1 = o_.x + 40;
        const std::int32_t y1 = o_.y + 153;
        const std::int32_t x2 = x1 + (4 * 3);  // series 11: 3 columns, 18 rows of 4 px
        const std::int32_t y2 = y1 + (4 * 18) - 2;
        const std::int32_t thumb = (y2 - y1) * kRows / kCompanies;
        canvas.box(x1, y1 - 1, x2, y2, kInterior);
        chart::draw_grid(canvas, x1, y1 - 1, kTrackSeries);
        canvas.line(x1, y1 - 1, x2, y1 - 1, kGrey);
        canvas.line(x1, y2 + 1, x2, y2 + 1, kGrey);
        const std::int32_t t = kCompanies - mem_.top == kRows ? y2 - thumb : ((y2 - y1) * mem_.top / kCompanies) + y1;
        canvas.box(x1, t, x2, t + thumb, kWhite);
        canvas.outline(x1, t, x2, t + thumb, kDark);
    }

    // --- window 82 ----------------------------------------------------------------------------------------------

    // 518d:0b5e: company name, cash, the buy or sell part, the mode mark and the 13-week chart.
    void draw_info(WindowContext& ctx) {
        const sim::GameState& s = ctx.session()->state();
        ui::Canvas& canvas = ctx.desktop().canvas();
        const ui::FmtFonts& fonts = ctx.desktop().resources().fonts;
        if (fonts.asc16l == nullptr) {
            return;
        }
        const auto c = static_cast<std::size_t>(mem_.company);
        const render::Point info = at(kInfo);
        canvas.box(info.x + 80, info.y + 11, info.x + 160, info.y + 26, kWhite);
        ui::draw_text16(canvas, *fonts.asc16l, names_.at(c), info.x + 88, info.y + 13, kInk);
        draw_cash(ctx);
        if (mem_.mode == 0) {
            buy_part(ctx);
        } else {
            sell_part(ctx, mem_.sell_qty == 0);
        }
        mark(ctx, kBuy + mem_.mode, kBuy, kSell);
        std::array<std::int32_t, 13> weeks{};
        weeks[0] = s.share_price.at(c);
        weeks[1] = s.share_price2.at(c);
        for (std::size_t k = 0; k < 11; ++k) {
            weeks.at(k + 2) = s.share_history.at(c).at(k);
        }
        chart::redraw_chart(canvas, fonts.asc08s, info.x + 12, info.y + 34, kWeekSeries, weeks);
    }

    void draw_cash(WindowContext& ctx) const {
        const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
        if (font != nullptr) {
            number(ctx.desktop().canvas(), *font, ctx.session()->state().cash, o_.x + 568, o_.y + 138, 14,
                   ui::number_format::box_signed);
        }
    }

    // 518d:0cd6: buy mode; the quantity starts at the whole volume on offer (at most 9,999: 4 digits).
    void buy_part(WindowContext& ctx) {
        if (mem_.mode == 1) {
            mem_.sell_qty = mem_.quantity;
            mem_.quantity = mem_.buy_qty;
        }
        mem_.quantity = volume(ctx);
        field_max_ = 9999;
        field_width_ = 7;
        draw_trade_part(ctx);
    }

    // 518d:0dc0: sell mode; the quantity is kept, or the whole holding when it is 0 or `reset`.
    void sell_part(WindowContext& ctx, bool reset) {
        if (mem_.mode == 0) {
            mem_.buy_qty = mem_.quantity;
            mem_.quantity = mem_.sell_qty;
        }
        const std::int32_t held = ctx.session()->state().shares_held.at(static_cast<std::size_t>(mem_.company));
        if (mem_.quantity == 0 || reset) {
            mem_.quantity = held;
        }
        field_max_ = held;
        field_width_ = 8;
        draw_trade_part(ctx);
    }

    void draw_trade_part(WindowContext& ctx) {
        erase_cursor(ctx);
        cursor_ = 0;
        // 1822:300e: the highest digit the cursor may reach (digits of the maximum - 1, at most 8).
        field_digits_ = 0;
        for (std::int64_t m = field_max_ / 10; m != 0 && field_digits_ < 8; m /= 10) {
            ++field_digits_;
        }
        draw_quantity(ctx);
        draw_value(ctx);
    }

    // The quantity (shown x 10 like money: 350 = 35 shares) with the yellow digit cursor.
    void draw_quantity(WindowContext& ctx) const {
        const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
        if (font == nullptr) {
            return;
        }
        number(ctx.desktop().canvas(), *font, static_cast<std::int32_t>(mem_.quantity), field_x(), field_y(),
               field_width_, ui::number_format::box_signed);
        cursor_colour(ctx, ui::kNumberBoxBackground, kYellow);
    }

    // 518d:0ec2: WERT = price x quantity, GEBÜHR = 1 % of it.
    void draw_value(WindowContext& ctx) const {
        const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
        if (font == nullptr) {
            return;
        }
        const std::uint32_t price = ctx.session()->state().share_price.at(static_cast<std::size_t>(mem_.company));
        const auto value = static_cast<std::int32_t>(price * static_cast<std::uint32_t>(mem_.quantity));
        number(ctx.desktop().canvas(), *font, value, field_x(), o_.y + 185, 12, ui::number_format::box_signed);
        number(ctx.desktop().canvas(), *font, value / 100, field_x(), o_.y + 204, 12, ui::number_format::box_signed);
    }

    // 1822:32f6 / 336c: the cursor cell of digit `cursor_` (separators skipped) from 3 px above to 1 px below.
    void cursor_colour(WindowContext& ctx, std::uint8_t from, std::uint8_t to) const {
        const std::int32_t cx = field_x() + (8 * (-((cursor_ + 1) / 3) - cursor_ - 1));
        replace_colour(ctx.desktop().canvas(), cx, field_y() - 3, cx + 6, field_y() + 14, from, to);
    }
    void erase_cursor(WindowContext& ctx) const { cursor_colour(ctx, kYellow, ui::kNumberBoxBackground); }

    // 1822:30d2 / 3084 move the cursor; 310e / 3202 turn the digit (9 -> 0 and 0 -> 9 without a carry).
    void edit_quantity(WindowContext& ctx, std::uint16_t code) {
        if (code == kCursorLeft || code == kCursorRight) {
            const std::int32_t to = code == kCursorLeft ? cursor_ + 1 : cursor_ - 1;
            if ((code == kCursorLeft && cursor_ == field_digits_) || (code == kCursorRight && cursor_ == 0)) {
                return;
            }
            erase_cursor(ctx);
            cursor_ = to;
            cursor_colour(ctx, ui::kNumberBoxBackground, kYellow);
            return;
        }
        std::int64_t place = 1;
        for (std::int32_t i = 0; i < cursor_; ++i) {
            place *= 10;
        }
        const std::int64_t digit = (mem_.quantity % (place * 10)) / place;
        const std::int64_t next = code == kDigitUp ? (digit == 9 ? 0 : digit + 1) : (digit == 0 ? 9 : digit - 1);
        mem_.quantity += (next - digit) * place;
        erase_cursor(ctx);
        draw_quantity(ctx);
        draw_value(ctx);
    }

    [[nodiscard]] std::int32_t volume(WindowContext& ctx) const {
        const sim::city::City* city = ctx.session()->simulation().city();
        return city == nullptr ? 0 : city->state.market.volume.at(static_cast<std::size_t>(mem_.company));
    }

    // 518d:1372: the broker portrait's size class by the share value after the deal.
    [[nodiscard]] static int broker_size(const sim::GameState& s, std::int64_t amount) {
        return amount + s.shares < 10'000 ? 0 : 1;
    }

    // 518d:0f24.
    void buy(WindowContext& ctx) {
        const sim::GameState& s = ctx.session()->state();
        if (mem_.quantity == 0) {
            ctx.message(kBroker + broker_size(s, 0), kTextZero);
            return;
        }
        const sim::cmd::Result r = ctx.issue(
            sim::cmd::SharesBuy{.company = mem_.company, .quantity = static_cast<std::int32_t>(mem_.quantity)});
        OA4_LOG_INFO("app", "buy {} shares of company {}: {}, cost {}", mem_.quantity, mem_.company,
                     sim::cmd::reason_name(r.reason), r.amount);
        switch (r.reason) {
            case sim::cmd::Reason::none:
                if (r.news) {
                    OA4_LOG_INFO("app", "majority news 8 (the news picture show is not implemented yet)");
                }
                draw_list(ctx);
                draw_cash(ctx);
                if (ctx.boerse_refresh()) {
                    buy_part(ctx);  // the volume still on offer and WERT / GEBUEHR of it (518d:0cd6)
                }
                break;
            case sim::cmd::Reason::over_volume: {
                const std::int32_t shown = volume(ctx) * 10;
                if ((shown & 0xFFFF) == 0) {
                    ctx.message(kBroker, kTextVolumeZero);
                } else {
                    ctx.message_buffer(kStockVolumeText, std::to_string(shown));
                    ctx.own_message(volume_text(ctx.language(), shown));
                    OA4_LOG_DEBUG("app", "broker message {:#x} as an own text", kBrokerVoice);
                }
                break;
            }
            case sim::cmd::Reason::no_cash:
                ctx.message(kCashSpeaker, kTextCash);
                break;
            default:
                OA4_LOG_WARN("app", "buy refused without a message of the original: {}",
                             sim::cmd::reason_name(r.reason));
                break;
        }
    }

    // 518d:11ee.
    void sell(WindowContext& ctx) {
        const sim::GameState& s = ctx.session()->state();
        const auto company = static_cast<std::size_t>(mem_.company);
        if (mem_.quantity == 0) {
            ctx.message(kBroker + broker_size(s, 0), kTextZero);
            return;
        }
        // The original compares only the low 16 bits of a quantity above 65,535 (unreachable for holdings below
        // 10,000); the remake refuses it like any quantity above the holding.
        if (mem_.quantity > s.shares_held.at(company)) {
            ctx.message(kBroker, kTextOverHeld);
            return;
        }
        const sim::cmd::Result r = ctx.issue(
            sim::cmd::SharesSell{.company = mem_.company, .quantity = static_cast<std::int32_t>(mem_.quantity)});
        OA4_LOG_INFO("app", "sell {} shares of company {}: {}, proceeds {}", mem_.quantity, mem_.company,
                     sim::cmd::reason_name(r.reason), -r.amount);
        if (r.reason == sim::cmd::Reason::over_held) {
            ctx.message(kBroker, kTextOverHeld);
            return;
        }
        if (!r.ok()) {
            OA4_LOG_WARN("app", "sale refused without a message of the original: {}", sim::cmd::reason_name(r.reason));
            return;
        }
        mem_.quantity = s.shares_held.at(company);
        draw_list(ctx);
        draw_cash(ctx);
        sell_part(ctx, false);
    }

    // 1822:1362: within the boxes `first`..`last` the chosen one turns green with white text, the others back to grey
    // with black text.
    void mark(WindowContext& ctx, std::int32_t chosen, std::int32_t first, std::int32_t last) const {
        ui::Canvas& canvas = ctx.desktop().canvas();
        const render::Point o = hit_offset();
        for (const ui::HitTable& table : hit_tables()) {
            for (const ui::HitEntry& e : table) {
                if (e.kind != ui::kHitOffset || e.id < first || e.id > last) {
                    continue;
                }
                const bool on = e.id == chosen;
                const std::int32_t x1 = e.x1 + o.x;
                const std::int32_t y1 = e.y1 + o.y;
                const std::int32_t x2 = e.x2 + o.x;
                const std::int32_t y2 = e.y2 + o.y;
                replace_colour(canvas, x1, y1, x2, y2, on ? kGrey : kGreen, on ? kGreen : kGrey);
                if (e.flags != 0x2001) {
                    replace_colour(canvas, x1, y1, x2, y2, on ? kInk : kWhite, on ? kWhite : kInk);
                }
            }
        }
    }

    static constexpr std::int32_t kFieldX = 528;  // last cell of ANZ. AKTIEN, WERT, GEBÜHR
    static constexpr std::int32_t kFieldY = 166;

    // A position of the original's screen on the canvas.
    [[nodiscard]] render::Point at(render::Point p) const noexcept { return {o_.x + p.x, o_.y + p.y}; }
    [[nodiscard]] std::int32_t field_x() const noexcept { return o_.x + kFieldX; }
    [[nodiscard]] std::int32_t field_y() const noexcept { return o_.y + kFieldY; }

    render::Point o_{};  // dialog_origin() at opening
    std::array<std::string, sim::kCompanyCount> names_{};
    Remembered mem_{};
    std::int32_t held_at_open_ = 0;
    std::int32_t cursor_ = 0;        // DS:0xAE43, digit under the cursor (0 = the units of the share count)
    std::int32_t field_digits_ = 0;  // DS:0xA5C4
    std::int64_t field_max_ = 0;
    std::int32_t field_width_ = 7;  // DS:0xA5C6
    bool picture_drawn_ = false;
    bool opened_ = false;
    bool trend_key_ = false;  // event 0x40 came during this visit
};

}  // namespace

void reset_stock_memory() noexcept {
    g_remembered = Remembered{};
}

std::unique_ptr<GameWindow> stock_market(const WindowEntry& /*entry*/) {
    return std::make_unique<StockWindow>();
}

}  // namespace oa4::app::factory
