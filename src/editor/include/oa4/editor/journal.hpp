#pragma once
// The command journal (docs/design/map-editor.md 6): every editor operation in order, as JSON lines. Replaying it on
// the document it started from reproduces the state exactly (tests, bug reports in the support bundle, the last
// entries in the crash report). Refused commands are journaled too: they change nothing, also on replay.
//
//   {"format":"openA4-editor-journal","version":1,"base":"<sha256 of the 13 files at the start>"}
//   {"op":"begin","label":"raise terrain"}
//   {"op":"cmd","cmd":"set_height","x":3,"y":4,"height":16}
//   {"op":"commit"}
//   {"op":"undo"}

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/editor/commands.hpp"

namespace oa4::editor {

class Document;

inline constexpr std::string_view kJournalFormat = "openA4-editor-journal";
inline constexpr std::int64_t kJournalVersion = 1;
inline constexpr std::string_view kJournalFileName = "JOURNAL.JSONL";

enum class JournalOp : std::uint8_t { begin, command, commit, rollback, undo, redo };

struct JournalEntry {
    JournalOp op = JournalOp::command;
    std::string label{};  // begin only
    Command command{};    // command only
};

class Journal {
public:
    void set_base(std::string state_hash) { base_ = std::move(state_hash); }
    [[nodiscard]] const std::string& base() const noexcept { return base_; }
    void append(JournalEntry entry) { entries_.push_back(std::move(entry)); }
    void clear() noexcept { entries_.clear(); }
    [[nodiscard]] const std::vector<JournalEntry>& entries() const noexcept { return entries_; }

    // Header line + one line per entry, each ending with '\n'.
    [[nodiscard]] std::string to_jsonl() const;
    // Throws formats::FormatError naming the line and the problem.
    [[nodiscard]] static Journal from_jsonl(std::string_view text);
    // The last `n` entries as text lines (crash report, support bundle).
    [[nodiscard]] std::vector<std::string> tail(std::size_t n) const;

private:
    std::string base_;
    std::vector<JournalEntry> entries_;
};

[[nodiscard]] std::string to_string(const JournalEntry& e);

// Runs `entries` on `doc` (which should be in the journal's base state). Stops at the first entry that cannot be
// applied in the current state (commit without begin, ...) and returns false with `error` naming the entry.
bool replay(Document& doc, std::span<const JournalEntry> entries, std::string* error = nullptr);

}  // namespace oa4::editor
