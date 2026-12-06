#pragma once
// The HD map picture kept from frame to frame (D6 (b), docs/design/hd-art.md section 5.2). The 8-bit map is drawn in
// full every frame as before; its HD writes are only recorded (MapRenderer::record_hd). The HD picture is split into
// tiles of kTile x kTile logical pixels; a tile is drawn again (MapRenderer::replay_hd) only when the list of
// operations touching it changed since the last frame. When the view scrolled, the old picture is first moved along
// (HdCanvas::shift) and compared with the old operations moved the same way, so a scroll redraws only the uncovered
// edge and what really changed. The result is exactly the picture a full draw with MapRenderer::set_hd gives.
//
//   HdMap hd;
//   HdMapRecording& rec = hd.begin({.area = view_rect, .scale = 2, .sprites = &set, .generation = g}, viewport);
//   renderer.record_hd(&rec);
//   renderer.draw(fb, map, viewport);
//   renderer.record_hd(nullptr);
//   hd.finish(renderer);           // hd.canvas() is up to date; hd.changes_since(v) says what changed
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

#include "oa4/render/geometry.hpp"
#include "oa4/render/hd_canvas.hpp"
#include "oa4/render/map_view.hpp"

namespace oa4::render {

// What the HD picture is of; a change starts a new picture.
struct HdMapKey {
    Rect area{};                           // logical rectangle of the framebuffer the picture covers
    std::int32_t scale = 1;                // art scale
    const HdSpriteSet* sprites = nullptr;  // HD sprites at `scale` (may be null: originals as blocks)
    std::uint64_t generation = 0;          // art generation: sprites replaced in place draw differently
    friend bool operator==(const HdMapKey&, const HdMapKey&) = default;
};

// How the picture changed between two versions: first moved by `shift`, then `rects` drawn again (HD pixels).
// NOLINTBEGIN(readability-redundant-member-init): Clang/GCC missing-field-initializers need them for designated init
struct HdMapChanges {
    bool all = false;  // anything may have changed: take the whole picture
    Point shift{};
    std::vector<Rect> rects{};
};
// NOLINTEND(readability-redundant-member-init)

class HdMap {
public:
    static constexpr std::int32_t kTile = 32;  // logical pixels per tile side

    // Starts a recorded draw of `view` into the framebuffer part `key.area`. A new key starts a new picture (filled
    // with index 0). Throws std::invalid_argument like HdCanvas::reset.
    [[nodiscard]] HdMapRecording& begin(const HdMapKey& key, const MapViewport& view);
    // The renderer drew the view with the recording of begin(): the tiles whose operations changed are drawn again.
    void finish(const MapRenderer& renderer);
    // The draw between begin() and finish() failed: the next draw starts a new picture.
    void abort() noexcept;

    // A new empty picture for `key` that the caller draws itself (a painter without recording); every pixel counts
    // as changed.
    void reset(const HdMapKey& key);
    // The caller drew logical rectangle `rect` into canvas() itself (a partial repaint with set_hd): the next
    // finish() draws its tiles again, and the change is logged.
    void drawn_directly(Rect rect);

    [[nodiscard]] HdCanvas& canvas() noexcept { return canvas_; }
    [[nodiscard]] const HdCanvas& canvas() const noexcept { return canvas_; }
    [[nodiscard]] const HdMapKey& key() const noexcept { return key_; }
    // Bumped by every finish(), reset() and drawn_directly().
    [[nodiscard]] std::uint64_t version() const noexcept { return version_; }
    // The changes from version `from` to version(); `all` when they are not known any more (kept for the last
    // kHistory versions).
    [[nodiscard]] HdMapChanges changes_since(std::uint64_t from) const;
    // Tiles drawn again by the last finish() (tests, logs) and the tile count.
    [[nodiscard]] std::size_t tiles_drawn() const noexcept { return tiles_drawn_; }
    [[nodiscard]] std::size_t tile_count() const noexcept { return sig_.size(); }

private:
    static constexpr std::size_t kHistory = 8;
    struct Change {
        std::uint64_t version = 0;
        bool all = false;
        Point shift{};              // HD pixels
        std::vector<Rect> rects{};  // NOLINT(readability-redundant-member-init): designated init
    };

    void start(const HdMapKey& key);
    // Tile signatures of `rec` with every operation moved by `by` (logical pixels); with `lists` also the operations
    // of each tile in draw order.
    void sign(const HdMapRecording& rec, Point by, std::vector<std::uint64_t>& sig,
              std::vector<std::vector<std::uint32_t>>* lists) const;
    [[nodiscard]] Rect tile_rect(std::size_t t) const noexcept;  // area-relative, clipped to the area
    void log_change(Change change);

    HdMapKey key_{};
    HdCanvas canvas_;
    std::int32_t cols_ = 0;
    std::int32_t rows_ = 0;
    bool started_ = false;    // begin() was called and finish() not yet
    bool have_prev_ = false;  // prev_ is the recording the canvas shows
    MapViewport view_{};
    MapViewport prev_view_{};
    HdMapRecording rec_;
    HdMapRecording prev_;
    std::vector<std::uint64_t> sig_;      // tile signatures of prev_ (unmoved)
    std::vector<std::uint64_t> sig_new_;  // scratch
    std::vector<std::uint64_t> sig_old_;  // scratch: prev_ moved
    std::vector<std::vector<std::uint32_t>> lists_;
    std::vector<Rect> unknown_;  // area-relative logical rectangles drawn directly since the last finish()
    std::uint64_t version_ = 0;
    std::deque<Change> history_;
    std::size_t tiles_drawn_ = 0;
};

}  // namespace oa4::render
