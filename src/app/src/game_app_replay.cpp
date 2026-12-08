// GameApp: the replay viewer and the recording of games (issue #266, docs/spec/ui.md 21). Modern only: Classic never
// records and has no entry. The viewer plays a recorded game (app/replay.hpp) on the ordinary map screen: the
// simulation is locked against input, so the camera, the windows for looking and the lists work, but nothing the player
// clicks changes the game.
#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <limits>
#include <string>

#include "oa4/app/game_app.hpp"
#include "oa4/app/pacing.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/fmt_window.hpp"

namespace oa4::app {
namespace {

constexpr std::int32_t kReplayListId = 2020;
constexpr std::int32_t kListClose = 1100;  // ids below 1000 are keys for the window host
constexpr std::int32_t kListFirstRow = 1000;
constexpr std::size_t kListRows = 8;
constexpr std::uint32_t kMaxTicksPerFrame = 2000;

// The viewer's speed steps: the game's speed value (main-loop.md "Game speed") and the time multiplier of the turbo.
struct ReplayLevel {
    int speed;
    int tenths;
};
constexpr std::array<ReplayLevel, 8> kReplayLevels{
    {{20, 10}, {40, 10}, {60, 10}, {70, 10}, {80, 10}, {80, 20}, {80, 30}, {80, 50}}};

// "<name>-<yyyymmddhhmmss>": letters and digits only, so the folder name is valid everywhere.
std::string replay_folder_name(std::string_view map, std::string_view stamp) {
    std::string out;
    for (const char c : map) {
        out += (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ? c : '_';
    }
    out += '-';
    for (const char c : stamp) {
        if (c >= '0' && c <= '9') {
            out += c;
        }
    }
    return out;
}

}  // namespace

bool GameApp::record_replay() {
    if (settings_.extras.classic_canvas || !settings_.record_replays || !session_ || replay_ ||
        screen_ != Screen::map || session_->ticks() == 0) {
        return false;
    }
    if (replay_name_.empty()) {
        replay_name_ = replay_folder_name(session_->name(), utc_timestamp());
    }
    try {
        write_replay(capture_replay(*session_), config_.dirs.replays_folder() / replay_name_);
        return true;
    } catch (const std::exception& e) {
        OA4_LOG_WARN("app", "the replay of this game was not written: {}", e.what());
        return false;
    }
}

bool GameApp::open_replay(const std::filesystem::path& folder) {
    if (settings_.extras.classic_canvas || !desk_) {
        OA4_LOG_INFO("app", "replay {} not opened: {}", folder.string(),
                     desk_ ? "Classic has no replay viewer" : "no screen yet");
        return false;
    }
    try {
        ReplayFile file = read_replay(folder);
        if (flow_.active()) {
            flow_.close(*desk_);
        }
        replay_.reset();
        session_.reset();
        auto factory = [this](const ReplayFile& f) {
            return start_replay_session(f, res_.tables, config_.mods.get(), stock_bases());
        };
        replay_ = std::make_unique<ReplayPlayer>(std::move(file), factory, session_);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("app", "replay {} cannot be opened: {}", folder.string(), e.what());
        replay_.reset();
        session_.reset();
        notify(Text::load_failed);
        return false;
    }
    // Events (messages, news) of the replayed game run through the ordinary handlers, so what they write into the
    // message buffer is as in the recorded game, but nothing is shown: the viewer has no message boxes.
    replay_->set_event_sink([this](const sim::Events& events) {
        handle_events(events);
        notices_.clear();
        log_kind_.reset();
        pending_site_.reset();
    });
    replay_paused_ = false;
    replay_level_ = 1;
    replay_hud_drawn_.clear();
    replay_name_.clear();
    pacer_.reset();
    intro_due_ = false;
    enter_map_screen();
    saved_ticks_ = session_->ticks();
    OA4_LOG_INFO("app", "replay {} opened: {} ticks", folder.string(), replay_->total_ticks());
    return true;
}

void GameApp::end_replay_view() {
    OA4_LOG_INFO("app", "replay closed at tick {}", replay_ ? replay_->tick() : 0);
    notices_.clear();
    mod_dialogs_.clear();
    return_to_title_ = true;  // update_map_screen drops the session; enter_title_screen drops the player
}

bool GameApp::replay_seek_date(std::uint16_t year, std::uint16_t month, std::uint16_t day) {
    if (!replay_) {
        return false;
    }
    const bool reached = replay_->seek_date(year, month, day);
    pacer_.reset();
    map_dirty_ = true;
    saved_ticks_ = session_->ticks();
    return reached;
}

// A key's jump runs over several frames (a few years take a while), so the window keeps answering meanwhile.
void GameApp::replay_jump(std::uint16_t year, std::uint16_t month, std::uint16_t day) {
    OA4_LOG_INFO("app", "replay: jump to {:03}-{:02}-{:02}", year, month, day);
    replay_goto_ = ReplayGoto{.by_date = true, .year = year, .month = month, .day = day, .tick = 0};
}

void GameApp::step_replay_goto() {
    const ReplayGoto go = *replay_goto_;
    const auto date = [this] {
        const sim::GameState& s = session_->state();
        return std::tuple{s.year, s.month, s.day};
    };
    const auto reached = [&] {
        return replay_->finished() ||
               (go.by_date ? date() >= std::tuple{go.year, go.month, go.day} : replay_->tick() >= go.tick);
    };
    if (go.by_date ? date() > std::tuple{go.year, go.month, go.day} : replay_->tick() > go.tick) {
        replay_->restart();  // behind us: simulate from the start again
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(40);
    while (!reached()) {
        static_cast<void>(replay_->advance(go.by_date ? 64 : std::min<std::uint64_t>(64, go.tick - replay_->tick())));
        if (std::chrono::steady_clock::now() >= deadline) {
            break;
        }
    }
    map_dirty_ = true;
    saved_ticks_ = session_->ticks();
    if (reached()) {
        replay_goto_.reset();
        pacer_.reset();
    }
}

void GameApp::run_replay_ticks(std::int64_t elapsed_us) {
    if (replay_goto_) {
        step_replay_goto();
        return;
    }
    if (replay_paused_ || replay_->finished()) {
        return;
    }
    const ReplayLevel level = kReplayLevels[static_cast<std::size_t>(std::clamp<int>(replay_level_, 0, 7))];
    const std::uint32_t due = pacer_.advance(elapsed_us, level.speed, kMaxTicksPerFrame, level.tenths);
    const auto deadline = std::chrono::steady_clock::now() + tick_time_budget_;
    const std::int64_t deadline_ns =
        std::chrono::duration_cast<std::chrono::nanoseconds>(deadline.time_since_epoch()).count();
    static_cast<void>(run_ticks_capped(
        due, deadline_ns,
        [] {
            return std::chrono::duration_cast<std::chrono::nanoseconds>(
                       std::chrono::steady_clock::now().time_since_epoch())
                .count();
        },
        [this] {
            static_cast<void>(replay_->advance(1));
            audio_->on_tick(session_->state());
            return !replay_->finished();
        }));
    saved_ticks_ = session_->ticks();  // a replay is never "unsaved"
}

bool GameApp::replay_key(const ui::KeyInput& key) {
    if (!replay_ || key.ctrl || key.alt) {
        return false;
    }
    const sim::GameState& s = session_->state();
    const auto step_level = [this](int delta) {
        replay_level_ = std::clamp(replay_level_ + delta, 0, static_cast<int>(kReplayLevels.size()) - 1);
        pacer_.reset();
        OA4_LOG_DEBUG("app", "replay speed step {}", replay_level_);
    };
    // Months and years: the first day of the month / year at or after the current date, or the previous one before it.
    const auto months = [&s](int delta) {
        const int index = static_cast<int>(s.year) * 12 + static_cast<int>(s.month) - 1;
        // Back from the middle of a month: this month's first day; from its first day: the month before.
        const int base = delta < 0 && s.day > 1 ? index : index + delta;
        const int target = std::max(base, 0);
        return std::tuple{static_cast<std::uint16_t>(target / 12), static_cast<std::uint16_t>(target % 12 + 1),
                          static_cast<std::uint16_t>(1)};
    };
    switch (key.key) {
        case ui::Key::escape:
            replay_goto_.reset();
            end_replay_view();
            return true;
        case ui::Key::home:
            replay_goto_.reset();
            replay_->restart();
            pacer_.reset();
            map_dirty_ = true;
            return true;
        case ui::Key::end:
            replay_goto_ =
                ReplayGoto{.by_date = false, .year = 0, .month = 0, .day = 0, .tick = replay_->total_ticks()};
            return true;
        case ui::Key::page_up:
        case ui::Key::page_down: {
            const int years = key.key == ui::Key::page_up ? -1 : 1;
            const int target = std::max(1, static_cast<int>(s.year) + years);
            replay_jump(static_cast<std::uint16_t>(target), s.month, 1);
            return true;
        }
        case ui::Key::character:
            break;
        default:
            return false;
    }
    switch (key.ch) {
        case ' ':
            replay_paused_ = !replay_paused_;
            return true;
        case '+':
        case '=':
            step_level(1);
            return true;
        case '-':
            step_level(-1);
            return true;
        case '.':
            replay_goto_.reset();
            replay_paused_ = true;
            replay_->advance_one_day();
            map_dirty_ = true;
            saved_ticks_ = session_->ticks();
            return true;
        case ']': {
            const auto [y, m, d] = months(1);
            replay_jump(y, m, d);
            return true;
        }
        case '[': {
            const auto [y, m, d] = months(-1);
            replay_jump(y, m, d);
            return true;
        }
        default:
            return false;
    }
}

std::vector<std::pair<std::string, bool>> GameApp::replay_hud_lines() const {
    std::vector<std::pair<std::string, bool>> lines;  // text, warning
    const sim::GameState& s = session_->state();
    const std::string month = s.month >= 1 && s.month <= 12 ? res_.clock_names.month[s.month - 1U] : "???";
    const std::uint64_t total = replay_->total_ticks();
    const int percent = total == 0 ? 100 : static_cast<int>(replay_->tick() * 100 / total);
    std::string head = std::format("{} Y {:03} {} {:02} {:02}:00  {}/{}  {}%", t(Text::replay_hud), s.year, month,
                                   s.day, s.hour, replay_level_ + 1, kReplayLevels.size(), percent);
    if (replay_paused_) {
        head += "  " + t(Text::pause);
    }
    if (replay_goto_) {
        head += "  ...";
    }
    lines.emplace_back(std::move(head), false);
    if (const auto last = replay_->last_command()) {
        lines.emplace_back(std::format("{}/{} T {}: {}", last->index, replay_->command_count(), last->tick, last->text),
                           false);
    }
    if (const auto& d = replay_->desync()) {
        lines.emplace_back(t(Text::replay_desync), true);
        lines.emplace_back(std::format("T {} {} <> {}", d->tick, d->expected.substr(0, 16), d->actual.substr(0, 16)),
                           true);
    } else if (replay_->finished()) {
        lines.emplace_back(t(Text::replay_end), false);
    }
    lines.emplace_back(t(Text::replay_keys), false);
    return lines;
}

void GameApp::draw_replay_hud(render::Rect clip) {
    if (!replay_ || !session_ || !desk_ || screen_ != Screen::map) {
        return;
    }
    const formats::BitmapFont* font = desk_->resources().fonts.asc08s;
    if (font == nullptr) {
        return;
    }
    const auto lines = replay_hud_lines();
    const render::Rect view = layout_.map_view;
    const std::size_t columns = static_cast<std::size_t>(std::max(10, (view.w - 16) / 6));
    constexpr std::int32_t kLine = 11;
    const std::int32_t height = static_cast<std::int32_t>(lines.size()) * kLine + 6;
    const render::Rect box{view.x + 6, view.y + 6, view.w - 12, height};
    if (render::intersect(box, clip).empty()) {
        return;
    }
    ui::Canvas& canvas = desk_->canvas();
    canvas.box(box.x, box.y, box.x + box.w - 1, box.y + box.h - 1, ui::colour::black);
    std::int32_t y = box.y + 4;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        std::string line = to_small_text(lines[i].first);
        if (line.size() > columns) {
            line.resize(columns);
        }
        ui::draw_text8(canvas, *font, line, box.x + 5, y,
                       lines[i].second ? ui::colour::hover_yellow : ui::colour::white);
        y += kLine;
    }
}

// --- the list of recorded games ---------------------------------------------------------------------------------

std::string replay_row_label(const ReplayInfo& r, std::string_view month_name) {
    return std::format("{}  Y {:03} {} {:02}", to_game_text(r.map_name), r.end_year, month_name, r.end_day);
}

void GameApp::open_replay_list() {
    if (!desk_ || settings_.extras.classic_canvas) {
        return;
    }
    replay_list_ = list_replays(config_.dirs.replays_folder());
    if (replay_list_.size() > kListRows) {
        replay_list_.resize(kListRows);
    }
    open_window(replay_list_window());
}

ModalWindow GameApp::replay_list_window() {
    const std::int32_t rows = static_cast<std::int32_t>(std::max<std::size_t>(replay_list_.size(), 1));
    const render::Size size{464, 78 + 26 * rows};
    ModalWindow w;
    w.name = "replays";
    w.save_id = kReplayListId;
    const render::Point at = window_position(size);
    w.rect = {at.x, at.y, size.w, size.h};
    w.caption = t(Text::replay_view);
    for (std::size_t i = 0; i < replay_list_.size(); ++i) {
        const ReplayInfo& r = replay_list_[i];
        const std::string month =
            r.end_month >= 1 && r.end_month <= 12 ? res_.clock_names.month[r.end_month - 1U] : "???";
        const std::string label = replay_row_label(r, month);
        w.buttons.push_back({.id = kListFirstRow + static_cast<std::int32_t>(i),
                             .rect = {16, 36 + 26 * static_cast<std::int32_t>(i), size.w - 32, 22},
                             .label = label});
    }
    w.buttons.push_back({.id = kListClose, .rect = {size.w / 2 - 52, size.h - 34, 104, 22}, .label = t(Text::close)});
    const bool none = replay_list_.empty();
    w.paint = [this, none](ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
        if (none) {
            draw_label(c, f, {o.x + 16, o.y + 40}, t(Text::replay_none));
        }
    };
    w.on_click = [this](std::int32_t id) {
        if (id >= kListFirstRow && static_cast<std::size_t>(id - kListFirstRow) < replay_list_.size()) {
            pending_replay_ = replay_list_[static_cast<std::size_t>(id - kListFirstRow)].folder;
            menu_return_ = false;  // the viewer replaces the title screen: the System menu does not come back
        }
        return WindowAction::close;
    };
    return w;
}

}  // namespace oa4::app
