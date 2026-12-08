// Text input, window 19: the on-screen keyboard of the name buttons (ui.md 8.3). The records draw the frame, the EDIT
// label and the three buttons (OK 1000, BS 1001, DEL 1002); the character grid (ids 0x100 + cell), the text field and
// its cursor are drawn by code. The grid layout (13 x 5 cells of 13 x 18 at (10, 40)) is a hypothesis: the spec gives
// only the ids; there is no capture of the window yet.
#include "oa4/app/windows/text_input.hpp"

#include <algorithm>
#include <array>
#include <optional>

#include "factories.hpp"
#include "oa4/core/log.hpp"
#include "system_widgets.hpp"

namespace oa4::app {
namespace {

constexpr std::uint32_t kEditWindow = 19;
constexpr std::uint16_t kOk = 1000;
constexpr std::uint16_t kBackspace = 1001;
constexpr std::uint16_t kDelete = 1002;
constexpr std::uint16_t kField = 1003;  // click in the text field: moves the cursor
constexpr std::uint16_t kCellFirst = 0x100;
constexpr int kColumns = 13;
constexpr int kRows = 5;
constexpr std::int32_t kGridX = 10;
constexpr std::int32_t kGridY = 40;
constexpr std::int32_t kCellW = 13;
constexpr std::int32_t kCellH = 18;
constexpr std::int32_t kFieldX = 62;
constexpr std::int32_t kFieldY = 10;
constexpr std::int32_t kFieldW = 168;
constexpr std::int32_t kFieldH = 20;
constexpr std::size_t kHardMax = 20;

std::optional<TextInputRequest>& pending() {
    static std::optional<TextInputRequest> request;
    return request;
}

// The 65 cells; punctuation in code order, then the umlaut letters.
const std::array<char, kTextInputCells>& cell_table() {
    static const std::array<char, kTextInputCells> table = [] {
        std::array<char, kTextInputCells> t{};
        int i = 0;
        for (char c = 'A'; c <= 'Z'; ++c) {
            t[static_cast<std::size_t>(i++)] = c;
        }
        t[static_cast<std::size_t>(i++)] = ' ';
        for (char c = '0'; c <= '9'; ++c) {
            t[static_cast<std::size_t>(i++)] = c;
        }
        for (char c = 0x21; c <= 0x2F; ++c) {
            t[static_cast<std::size_t>(i++)] = c;
        }
        for (char c = 0x3A; c <= 0x40; ++c) {
            t[static_cast<std::size_t>(i++)] = c;
        }
        for (const char c : {'f', 'g', 'h'}) {  // Ae, Oe, Ue
            t[static_cast<std::size_t>(i++)] = c;
        }
        return t;
    }();
    return table;
}

ui::HitEntry character_grid() {
    ui::HitEntry g;
    g.kind = ui::kHitGridMin;
    g.columns = kColumns;
    g.cell_w = kCellW;
    g.gap_x = 0;
    g.rows = kRows;
    g.cell_h = kCellH;
    g.gap_y = 0;
    g.x0 = kGridX;
    g.y0 = kGridY;
    g.flags = ui::kFlagHoverGrey;
    return g;
}

class TextInputWindow final : public GameWindow {
public:
    explicit TextInputWindow(TextInputRequest request)
        : request_(std::move(request)), text_(request_.text), cursor_(text_.size()) {
        request_.max_length = std::min(request_.max_length, kHardMax);
        if (text_.size() > request_.max_length) {
            text_.resize(request_.max_length);
            cursor_ = text_.size();
        }
    }

    Step open(WindowContext& ctx) override {
        set_hit_offset(request_.at);
        draw_fmt(ctx, kEditWindow, request_.at);
        add_hit_table(
            {character_grid(),
             ui::make_box(ui::kHitOffset, kField, kFieldX, kFieldY, kFieldX + kFieldW - 1, kFieldY + kFieldH - 1),
             ui::HitEntry{}});
        draw_content(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (code == kOk) {
            OA4_LOG_INFO("app", "text input accepted: '{}'", text_);
            if (request_.on_accept) {
                request_.on_accept(text_);
            }
            return Step::close;
        }
        if (code == kBackspace || code == 8) {
            if (cursor_ > 0) {
                text_.erase(--cursor_, 1);
            }
        } else if (code == kDelete) {
            if (cursor_ < text_.size()) {
                text_.erase(cursor_, 1);
            }
        } else if (code == kField) {
            const std::int32_t rel = ctx.desktop().input().position().x - request_.at.x - (kFieldX + 4);
            cursor_ =
                static_cast<std::size_t>(std::clamp<std::int32_t>((rel + 4) / 8, 0, static_cast<int>(text_.size())));
        } else if (code >= kCellFirst && code < kCellFirst + kTextInputCells) {
            insert(text_input_char(code - kCellFirst));
        } else if (code >= 0x20 && code <= 0x7A) {  // typed letters (either case), digits and punctuation
            insert(code >= 'a' && code <= 'z' ? static_cast<char>(code - 32) : static_cast<char>(code));
        } else {
            return Step::keep;
        }
        redraw(ctx);
        return Step::keep;
    }

    [[nodiscard]] std::uint16_t enter_confirm_code() const noexcept override { return kOk; }

private:
    void insert(char c) {
        if (c == 0 || text_input_cell(c) < 0 || text_.size() >= request_.max_length) {
            return;
        }
        text_.insert(cursor_++, 1, c);
    }

    void redraw(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        desk.fmt().draw(desk.canvas(), kEditWindow, request_.at.x, request_.at.y, sysui::window_options(ctx));
        draw_content(ctx);
    }

    void draw_content(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        ui::Canvas& c = desk.canvas();
        const ui::FmtFonts& fonts = desk.resources().fonts;
        if (fonts.asc16l == nullptr) {
            return;
        }
        const render::Point at = request_.at;
        for (int cell = 0; cell < kTextInputCells; ++cell) {
            const char ch = text_input_char(cell);
            const std::int32_t x = at.x + kGridX + kCellW * (cell % kColumns);
            const std::int32_t y = at.y + kGridY + kCellH * (cell / kColumns);
            c.box(x, y, x + kCellW - 2, y + kCellH - 2, ui::colour::grey);
            if (ch != 0 && ch != ' ') {
                const char shown[2] = {ch, 0};
                ui::draw_text16(c, *fonts.asc16l, shown, x + 2, y + 1, ui::colour::black);
            }
        }
        const std::int32_t fx = at.x + kFieldX;
        const std::int32_t fy = at.y + kFieldY;
        c.box(fx, fy, fx + kFieldW - 1, fy + kFieldH - 1, ui::colour::white);
        c.outline(fx, fy, fx + kFieldW - 1, fy + kFieldH - 1, ui::colour::grey);
        ui::draw_text16(c, *fonts.asc16l, text_, fx + 4, fy + 2, ui::colour::black);
        const std::int32_t cx = fx + 4 + 8 * static_cast<std::int32_t>(cursor_);
        c.box(cx, fy + 3, cx, fy + kFieldH - 4, ui::colour::black);
        ui::draw_text16(c, *fonts.asc16l, "OK", at.x + 188 + 11, at.y + 40 + 3, ui::colour::black);
    }

    TextInputRequest request_;
    std::string text_;
    std::size_t cursor_ = 0;
};

}  // namespace

void request_text_input(TextInputRequest request) {
    pending() = std::move(request);
}

char text_input_char(int cell) noexcept {
    return cell >= 0 && cell < kTextInputCells ? cell_table()[static_cast<std::size_t>(cell)] : char{0};
}

int text_input_cell(char c) noexcept {
    const auto& t = cell_table();
    const auto it = std::find(t.begin(), t.end(), c);
    return c != 0 && it != t.end() ? static_cast<int>(it - t.begin()) : -1;
}

namespace factory {

void reset_text_input_request() noexcept {
    pending().reset();
}

std::unique_ptr<GameWindow> text_input(const WindowEntry& entry) {
    if (!pending()) {
        OA4_LOG_WARN("app", "window '{}' opened without a request_text_input(); nothing to edit", entry.name);
        return make_silent_window(entry);
    }
    TextInputRequest request = std::move(*pending());
    pending().reset();
    return std::make_unique<TextInputWindow>(std::move(request));
}

}  // namespace factory
}  // namespace oa4::app
