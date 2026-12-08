#pragma once
// The message log (issue #262, Modern only): the messages and news items of the current game with their date, speaker
// and text, for the log window (log_window.hpp). It belongs to the app, not to the simulation: filling it never touches
// the game state, the random generator or the original's message buffer. The last kMessageLogCapacity entries are kept
// in the save's sidecar (OPENA4.JSON "message_log", saves.md 14e); a save without the key loads with an empty log.
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "oa4/save/json.hpp"
#include "oa4/sim/commands/command.hpp"

namespace oa4::app {

inline constexpr std::size_t kMessageLogCapacity = 500;
inline constexpr std::size_t kMessageLogTextMax = 240;  // bytes per entry text (a message box holds 4 x 32)

// What an entry is about; the window filters by it.
enum class LogKind : std::uint8_t { news, advisor, bank, stock, construction };
inline constexpr std::size_t kLogKindCount = 5;
[[nodiscard]] std::string_view log_kind_id(LogKind kind) noexcept;  // "news", ... (the sidecar's text)

// A map cell and the level the event happened on (jump target).
struct LogSite {
    int x = 0;
    int y = 0;
    int level = 0;
    friend bool operator==(const LogSite&, const LogSite&) = default;
};

struct LogEntry {
    std::uint16_t year = 0;
    std::uint8_t month = 0;
    std::uint8_t day = 0;
    std::uint8_t hour = 0;
    LogKind kind = LogKind::advisor;
    std::string speaker;  // the box's title in the game encoding ("SEKRETAER:"), or the entry's type text
    std::string text;     // the lines of the box joined by one space, game encoding
    std::optional<LogSite> site;
    std::uint8_t news = 0;  // the news event id behind a news entry (detail; 0 = none), sidecar key "news" (#313)
    friend bool operator==(const LogEntry&, const LogEntry&) = default;
};

// One bit per LogKind: the window's filter.
using LogFilter = std::uint8_t;
inline constexpr LogFilter kLogAll = (1U << kLogKindCount) - 1U;
[[nodiscard]] constexpr LogFilter log_bit(LogKind kind) noexcept {
    return static_cast<LogFilter>(1U << static_cast<unsigned>(kind));
}

class MessageLog {
public:
    // Appends an entry (the oldest goes when kMessageLogCapacity is passed); the text is cut at kMessageLogTextMax.
    void add(LogEntry entry);
    void clear() noexcept { entries_.clear(); }
    [[nodiscard]] bool empty() const noexcept { return entries_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }
    [[nodiscard]] const std::deque<LogEntry>& entries() const noexcept { return entries_; }
    // The entries whose kind is in `filter`, newest first (indexes into entries()).
    [[nodiscard]] std::vector<std::size_t> filtered(LogFilter filter) const;

    // The sidecar's "message_log" array, or a null Json when the log is empty.
    [[nodiscard]] save::Json to_json() const;
    // Replaces the log by an array read from a sidecar; an entry that is not valid is skipped with a warning.
    // Returns the number of entries taken.
    std::size_t from_json(const save::Json& json);

private:
    std::deque<LogEntry> entries_;
};

// The map place a construction command acts on (its x / y or screen cell with the view level); nullopt for a command
// without one. The cell is a map cell: a screen cell (x, ys) at level L is (x, ys + 2 L).
[[nodiscard]] std::optional<LogSite> command_site(const sim::cmd::Command& command);

}  // namespace oa4::app
