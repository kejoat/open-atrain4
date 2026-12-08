// The remake's yes/no question window (#133, question.hpp): built in memory like the remake's tool windows (A4.FMT
// record types: '0' text lines on the grey body, 'C' buttons), centred in the dialog area.
#include "oa4/app/windows/question.hpp"

#include <algorithm>
#include <optional>
#include <utility>

#include "factories.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/core/log.hpp"

namespace oa4::app {
namespace {

constexpr std::int32_t kWidth = 304;
constexpr std::int32_t kMargin = 10;
constexpr std::int32_t kLineH = 18;
constexpr std::int32_t kButtonW = 112;
constexpr std::int32_t kButtonH = 18;
constexpr std::int32_t kGap = 8;
constexpr std::size_t kMaxLines = 3;
constexpr std::uint16_t kYes = 1000;  // hit ids: 1000 + index of the hit-bearing record
constexpr std::uint16_t kNo = 1001;

std::optional<QuestionRequest>& pending() {
    static std::optional<QuestionRequest> request;
    return request;
}

formats::FmtRecord record(char type, std::vector<std::int32_t> numbers, std::string text = {}) {
    formats::FmtRecord r;
    r.type = type;
    r.kind = formats::fmt_kind_of(type);
    r.numbers = std::move(numbers);
    r.text = std::move(text);
    return r;
}

class QuestionWindow final : public GameWindow {
public:
    explicit QuestionWindow(QuestionRequest request) : request_(std::move(request)) {
        if (request_.lines.size() > kMaxLines) {
            request_.lines.resize(kMaxLines);
        }
    }

    Step open(WindowContext& ctx) override {
        const auto n = static_cast<std::int32_t>(request_.lines.size());
        const std::int32_t buttons_y = kMargin + n * kLineH + kGap;
        const std::int32_t height = buttons_y + kButtonH + kMargin;
        formats::FmtWindow window{.id = static_cast<std::uint32_t>(kQuestionWindowId),
                                  .width = static_cast<std::uint32_t>(kWidth),
                                  .height = static_cast<std::uint32_t>(height),
                                  .offset = 0,
                                  .records = {}};
        const Language lang = ctx.language();
        // Buttons first: their file order gives the hit ids 1000 / 1001.
        window.records.push_back(
            record('C', {kWidth / 2 - kGap - kButtonW, buttons_y, kButtonW, kButtonH}, text(Text::answer_yes, lang)));
        window.records.push_back(
            record('C', {kWidth / 2 + kGap, buttons_y, kButtonW, kButtonH}, text(Text::answer_no, lang)));
        for (std::int32_t i = 0; i < n; ++i) {
            const std::string& line = request_.lines[static_cast<std::size_t>(i)];
            const std::int32_t x = std::max(kMargin, (kWidth - 8 * static_cast<std::int32_t>(line.size())) / 2);
            window.records.push_back(record('0', {x, kMargin + i * kLineH - 2}, line));
        }
        const render::Point origin = ctx.dialog_origin();
        const render::Point at{origin.x + (640 - kWidth) / 2, origin.y + (480 - height) / 2};
        set_hit_offset(at);
        draw_fmt(ctx, window, at);
        OA4_LOG_INFO("app", "question shown at ({}, {}): '{}'", at.x, at.y,
                     request_.lines.empty() ? std::string{} : request_.lines.front());
        return Step::keep;
    }

    Step on_event(WindowContext& /*ctx*/, std::uint16_t code) override {
        std::optional<bool> answer;
        if (code == kYes || code == 'J' || code == 'j' || code == 'Y' || code == 'y') {
            answer = true;
        } else if (code == kNo || code == 'N' || code == 'n') {
            answer = false;
        }
        if (!answer) {
            return Step::keep;
        }
        OA4_LOG_INFO("app", "question answered: {}", *answer ? "yes" : "no");
        if (request_.on_answer) {
            request_.on_answer(*answer);
        }
        return Step::close;
    }

    [[nodiscard]] std::uint16_t enter_confirm_code() const noexcept override { return kYes; }

private:
    QuestionRequest request_;
};

}  // namespace

void request_question(QuestionRequest request) {
    pending() = std::move(request);
}

namespace factory {

std::unique_ptr<GameWindow> question(const WindowEntry& entry) {
    std::optional<QuestionRequest>& p = pending();
    if (!p) {
        OA4_LOG_WARN("app", "window '{}' opened without a request_question(); nothing to ask", entry.name);
        return make_silent_window(entry);
    }
    QuestionRequest request = std::move(*p);
    p.reset();
    return std::make_unique<QuestionWindow>(std::move(request));
}

}  // namespace factory

}  // namespace oa4::app
