#pragma once
// The vehicle list, the station list and the history graph (issue #264, Modern only): one centred window in the look of
// the remake's own windows (help_window.hpp), opened from the System menu rows or the keys V / T / G (keymap.hpp;
// rebindable). The data comes from the simulation state read-only (insights.hpp); the window shows a snapshot taken
// when it opens, the game stands still meanwhile (GameApp runs nothing else), and closing it restores the pixels.
//
//   - Vehicle list: every train and bus with number, type, age, profit this and last fiscal year, load factor and
//     status. A click on a header sorts by that column (again: the other way round), the keys 1..7 do the same; a click
//     on a row closes the list and asks the app to jump to the vehicle.
//   - Station list: stations and bus stops with passengers, freight, revenue and the demand under them; sortable and
//     clickable in the same way.
//   - History: cash, profit, population and share price over the game, one monthly sample each, as a line graph with a
//     time range of 1 year, 5 years or everything; the buttons or the keys 1..4 / 5..7 choose series and range.
// Wheel, arrow keys, Page Up / Down, Home / End and the scroll column scroll a long list. Esc, Delete, a right click,
// OK or the opening key close it.
#include "oa4/sim/currency.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "oa4/app/insights.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::app {

enum class InsightKind : std::uint8_t { vehicles, stations, history };

// Where a click on a row wants the map to go.
struct InsightJump {
    enum class Target : std::uint8_t { vehicle, station, bus_stop };
    Target target = Target::vehicle;
    std::size_t index = 0;  // vehicle slot, AS record or SB record
    int x = 0;
    int y = 0;
    int level = 0;
};

// The key that opens (and closes) a window of `kind`.
[[nodiscard]] KeyAction insight_key_action(InsightKind kind) noexcept;

// The two hint lines under the window (small-font text); the money word follows the edition (#385).
[[nodiscard]] std::vector<std::string> insight_hint_lines(InsightKind kind, Language language,
                                                          sim::Currency currency = sim::Currency::dm);

class InsightWindow {
public:
    static constexpr std::int32_t kSaveId = 2264;  // background id (the remake's windows use 2000..)
    static constexpr std::int32_t kWidth = 616;
    // Hit ids (window-relative boxes).
    static constexpr std::uint16_t kScrollUp = 1100;
    static constexpr std::uint16_t kScrollDown = 1101;
    static constexpr std::uint16_t kOk = 1102;
    static constexpr std::uint16_t kHeaderFirst = 3000;  // + column
    static constexpr std::uint16_t kRowFirst = 3100;     // + visible row
    static constexpr std::uint16_t kSeriesFirst = 3300;  // + HistorySeries
    static constexpr std::uint16_t kRangeFirst = 3310;   // + HistoryRange

    // Opens centred on the canvas, as tall as needed, at most the canvas less 32 rows. `net` may be null (no transport
    // model: the lists are empty). False (logged) when the background stack is full.
    bool open(ui::Desktop& desk, Language language, InsightKind kind, const sim::GameState& state,
              const sim::transport::Network* net, const Insights& insights,
              sim::Currency currency = sim::Currency::dm);
    void close(ui::Desktop& desk);
    // Forgets the window without drawing (the canvas was rebuilt, its saved background is gone).
    void drop() noexcept { open_ = false; }
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    // One frame while open: the queued keys, then the mouse. A click on a row closes the window and returns the jump.
    [[nodiscard]] std::optional<InsightJump> update(ui::Desktop& desk);
    // A hit id as the poll reports it (also for tests and --press style drivers).
    [[nodiscard]] std::optional<InsightJump> activate(ui::Desktop& desk, std::uint16_t id);
    // `notches` > 0 = up: one line per notch.
    void wheel(ui::Desktop& desk, int notches);

    [[nodiscard]] InsightKind kind() const noexcept { return kind_; }
    [[nodiscard]] render::Rect rect() const noexcept { return rect_; }
    [[nodiscard]] std::size_t top() const noexcept { return top_; }
    [[nodiscard]] std::size_t visible() const noexcept { return visible_; }
    [[nodiscard]] std::size_t row_count() const noexcept;
    [[nodiscard]] bool scrolls() const noexcept { return row_count() > visible_; }
    [[nodiscard]] const std::vector<VehicleRow>& vehicles() const noexcept { return vehicles_; }
    [[nodiscard]] const std::vector<StationRow>& stations() const noexcept { return stations_; }
    [[nodiscard]] std::size_t sort_column() const noexcept { return sort_column_; }
    [[nodiscard]] bool sort_descending() const noexcept { return descending_; }
    [[nodiscard]] HistorySeries series() const noexcept { return series_; }
    [[nodiscard]] HistoryRange range() const noexcept { return range_; }

private:
    void draw(ui::Desktop& desk);
    void draw_table(ui::Desktop& desk);
    void draw_graph(ui::Desktop& desk);
    void scroll(ui::Desktop& desk, std::ptrdiff_t lines);
    void sort_by(std::size_t column);
    [[nodiscard]] std::size_t column_count() const noexcept;
    [[nodiscard]] std::size_t max_top() const noexcept { return row_count() > visible_ ? row_count() - visible_ : 0; }

    bool open_ = false;
    Language language_ = Language::de;
    sim::Currency currency_ = sim::Currency::dm;  // the edition: the money word of the hints (#385)
    InsightKind kind_ = InsightKind::vehicles;
    std::vector<VehicleRow> vehicles_;
    std::vector<StationRow> stations_;
    std::vector<HistorySample> samples_;
    std::int32_t now_months_ = 0;  // year * 12 + month when the window opened (the graph's time labels)
    std::size_t sort_column_ = 0;
    bool descending_ = false;
    HistorySeries series_ = HistorySeries::cash;
    HistoryRange range_ = HistoryRange::all;
    render::Rect rect_{};
    std::size_t top_ = 0;
    std::size_t visible_ = 0;
    ui::HitTable hits_;
    ui::ScrollColumn column_{};  // the scroll column as last drawn (#345)
    ui::ScrollTrackDrag drag_;   // the mouse on its track
};

}  // namespace oa4::app
