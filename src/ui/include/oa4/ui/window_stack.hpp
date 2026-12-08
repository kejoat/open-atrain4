#pragma once
// The original's background save stack (docs/spec/ui.md 2.5): 20 slots, each keeps the screen rectangle under a
// window, keyed by a window id, so windows can be closed again in any order the caller chooses.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "oa4/ui/canvas.hpp"

namespace oa4::ui {

class BackgroundStack {
public:
    static constexpr std::size_t kSlots = 20;

    // Saves the screen rectangle (x, y, w, h) under `id` in the first free slot. Returns false (and logs) when all
    // slots are in use: the original then saves nothing and the window cannot be closed again.
    bool save(const Canvas& canvas, std::int32_t id, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h);
    // Restores the first slot with this id at (x, y) and frees it. Returns false when no slot has the id.
    bool restore(Canvas& canvas, std::int32_t id, std::int32_t x, std::int32_t y);
    // Frees the slot without drawing (a window redrawn in place).
    bool discard(std::int32_t id) noexcept;
    // Restores and frees every slot, the most recently saved first (new game).
    void restore_all(Canvas& canvas);

    [[nodiscard]] std::size_t used() const noexcept;
    [[nodiscard]] bool has(std::int32_t id) const noexcept;
    // The sequence number the next save gets, and the union of the rectangles saved at or after `sequence` that are
    // still held (the windows opened since then; larger text, #286). Empty when there are none.
    [[nodiscard]] std::uint64_t next_sequence() const noexcept { return next_sequence_; }
    [[nodiscard]] render::Rect footprint_since(std::uint64_t sequence) const noexcept;

private:
    struct Slot {
        bool used = false;
        std::int32_t id = 0;
        std::int32_t w = 0;
        std::int32_t h = 0;
        std::uint64_t sequence = 0;
        std::vector<std::uint8_t> pixels;
        std::vector<std::uint16_t> tags;  // HD art: the layer tags under the window (empty without a plane)
    };
    [[nodiscard]] Slot* find(std::int32_t id) noexcept;
    static void paint(Canvas& canvas, const Slot& slot, std::int32_t x, std::int32_t y);

    std::array<Slot, kSlots> slots_{};
    std::array<std::int32_t, kSlots> origin_x_{};
    std::array<std::int32_t, kSlots> origin_y_{};
    std::uint64_t next_sequence_ = 1;
};

}  // namespace oa4::ui
