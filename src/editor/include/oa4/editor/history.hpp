#pragma once
// Undo/redo by state diff (docs/design/map-editor.md 6, owner decision E2 (b)). The editable state is the 13 files of
// a map folder (~124 KB); a step stores only the changed byte runs of each file (offset, old bytes, new bytes). Undo
// writes the old runs, redo the new ones, so every side effect of the shared setters (catalogue reuse, DC counts,
// AP/PB shifts, subsidiary sorting) is undone exactly without a hand-written inverse per command.

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/save/save_set.hpp"

namespace oa4::editor {

// The 13 map files in the original's order (save::SaveFile mb .. av), then the remake-only catalogue extension of the
// unlimited catalogue (MapLayers::extension_bytes; empty for a map in the original's format, M9.16) and the piece layer
// of freely placed buildings (MapLayers::piece_bytes; empty without such buildings, #195) and the buses 21..30 of
// tweak.more_buses (the sidecar's "extra_buses" object as compact JSON; empty without them, #382).
inline constexpr std::size_t kCatalogueImageSlot = save::kMapFileCount;
inline constexpr std::size_t kPieceImageSlot = save::kMapFileCount + 1;
inline constexpr std::size_t kExtraBusesImageSlot = save::kMapFileCount + 2;
using FileImage = std::array<std::vector<std::uint8_t>, save::kMapFileCount + 3>;
// "MB.DAT" .. "AV.DAT", "catalogue extension", "piece layer" and "extra buses" for the last three slots.
[[nodiscard]] std::string_view image_file_name(std::size_t slot) noexcept;

struct Run {
    std::uint32_t offset = 0;
    std::vector<std::uint8_t> before{};
    std::vector<std::uint8_t> after{};
    bool operator==(const Run&) const = default;
};

struct FileDiff {
    save::SaveFile file = save::SaveFile::mb;
    std::vector<Run> runs{};
    bool operator==(const FileDiff&) const = default;
};

// Changed runs of every file from `a` to `b`; runs closer than `merge_gap` bytes are joined (fewer, larger runs).
// Files of different sizes become one whole-file run (a programming error, except for the catalogue extension, whose
// size follows the number of DB rows).
[[nodiscard]] std::vector<FileDiff> diff(const FileImage& a, const FileImage& b, std::size_t merge_gap = 8);
// Writes the `after` bytes (forward) or the `before` bytes (backward) of every run into `image`. Returns false (and
// leaves the image unchanged) when a run does not fit the file.
bool apply(FileImage& image, const std::vector<FileDiff>& diffs, bool forward);

// One undo step: a committed transaction.
struct Step {
    std::string label{};                  // transaction label ("raise terrain", or the single command's name)
    std::vector<std::string> commands{};  // the executed commands (to_string), for the History panel
    std::vector<FileDiff> diffs{};
    [[nodiscard]] std::size_t bytes() const noexcept;  // memory held by the step (approximate)
};

struct HistoryLimits {
    std::size_t max_bytes = std::size_t{256} * 1024 * 1024;  // design 6: bounded by memory, default 256 MB ...
    std::size_t min_steps = 200;                             // ... but at least 200 steps are kept
};

// Linear undo stack with a redo tail; a new step drops the redo tail.
class History {
public:
    explicit History(HistoryLimits limits = {}) : limits_(limits) {}

    void push(Step step);
    // The step to undo (moves the cursor back) / to redo (moves it forward); nullptr when there is none.
    [[nodiscard]] const Step* undo();
    [[nodiscard]] const Step* redo();
    [[nodiscard]] bool can_undo() const noexcept { return cursor_ > 0; }
    [[nodiscard]] bool can_redo() const noexcept { return cursor_ < steps_.size(); }
    void clear() noexcept;

    [[nodiscard]] const std::deque<Step>& steps() const noexcept { return steps_; }
    [[nodiscard]] std::size_t cursor() const noexcept { return cursor_; }  // number of steps that are applied
    [[nodiscard]] std::size_t bytes() const noexcept { return bytes_; }
    // Steps dropped from the bottom because of the memory limit (for the History panel).
    [[nodiscard]] std::size_t dropped() const noexcept { return dropped_; }

private:
    HistoryLimits limits_;
    std::deque<Step> steps_;
    std::size_t cursor_ = 0;
    std::size_t bytes_ = 0;
    std::size_t dropped_ = 0;
};

}  // namespace oa4::editor
