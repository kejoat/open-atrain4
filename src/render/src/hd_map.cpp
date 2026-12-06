#include "oa4/render/hd_map.hpp"

#include <algorithm>
#include <cstdlib>

#include "oa4/core/log.hpp"

namespace oa4::render {
namespace {

// splitmix64's finaliser: every input bit reaches every output bit.
std::uint64_t mix(std::uint64_t x) noexcept {
    x ^= x >> 30U;
    x *= 0xBF58476D1CE4E5B9ULL;
    x ^= x >> 27U;
    x *= 0x94D049BB133111EBULL;
    x ^= x >> 31U;
    return x;
}

std::uint64_t pack(std::int32_t a, std::int32_t b, std::int32_t c, std::int32_t d) noexcept {
    const auto u = [](std::int32_t v) { return static_cast<std::uint64_t>(static_cast<std::uint16_t>(v)); };
    return u(a) | (u(b) << 16U) | (u(c) << 32U) | (u(d) << 48U);
}

// Everything of an operation that decides its pixels, except where it is.
std::uint64_t content(const HdMapOp& op) noexcept {
    const std::uint64_t a = static_cast<std::uint64_t>(op.kind) | (std::uint64_t{op.mirrored} << 8U) |
                            (std::uint64_t{op.car} << 9U) | (std::uint64_t{op.surface} << 10U) |
                            (std::uint64_t{op.model} << 16U) | (std::uint64_t{op.id} << 24U) |
                            (std::uint64_t{op.columns} << 40U);
    const std::uint64_t b = static_cast<std::uint64_t>(static_cast<std::uint32_t>(op.rows)) |
                            (static_cast<std::uint64_t>(static_cast<std::uint16_t>(op.wall)) << 32U) |
                            (std::uint64_t{op.mask_one} << 48U) | (std::uint64_t{op.mask_two} << 56U);
    return mix(a ^ mix(b ^ (std::uint64_t{op.wall_index} << 1U)));
}

Rect moved(Rect r, Point by) noexcept {
    return {r.x + by.x, r.y + by.y, r.w, r.h};
}

bool inside(Rect inner, Rect outer) noexcept {
    return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.w <= outer.x + outer.w &&
           inner.y + inner.h <= outer.y + outer.h;
}

Rect scaled(Rect r, std::int32_t k) noexcept {
    return {r.x * k, r.y * k, r.w * k, r.h * k};
}

}  // namespace

void HdMap::start(const HdMapKey& key) {
    if (!(key == key_) || canvas_.size() != Size{key.area.w * key.scale, key.area.h * key.scale}) {
        canvas_.reset(key.area, key.scale);
        key_ = key;
        cols_ = (key.area.w + kTile - 1) / kTile;
        rows_ = (key.area.h + kTile - 1) / kTile;
        sig_.assign(static_cast<std::size_t>(cols_) * static_cast<std::size_t>(rows_), 0);
        have_prev_ = false;
        unknown_.clear();
    }
}

HdMapRecording& HdMap::begin(const HdMapKey& key, const MapViewport& view) {
    start(key);
    view_ = view;
    started_ = true;
    rec_.ops.clear();
    return rec_;
}

void HdMap::abort() noexcept {
    started_ = false;
    have_prev_ = false;
}

void HdMap::reset(const HdMapKey& key) {
    start(key);
    canvas_.reset(key.area, key.scale);
    have_prev_ = false;
    started_ = false;
    unknown_.clear();
    log_change({.all = true});
}

void HdMap::drawn_directly(Rect rect) {
    const Rect r = intersect(moved(rect, {-key_.area.x, -key_.area.y}), {0, 0, key_.area.w, key_.area.h});
    if (r.empty()) {
        return;
    }
    unknown_.push_back(r);
    log_change({.rects = {scaled(r, key_.scale)}});
}

Rect HdMap::tile_rect(std::size_t t) const noexcept {
    const auto cx = static_cast<std::int32_t>(t % static_cast<std::size_t>(cols_));
    const auto cy = static_cast<std::int32_t>(t / static_cast<std::size_t>(cols_));
    return intersect({cx * kTile, cy * kTile, kTile, kTile}, {0, 0, key_.area.w, key_.area.h});
}

void HdMap::sign(const HdMapRecording& rec, Point by, std::vector<std::uint64_t>& sig,
                 std::vector<std::vector<std::uint32_t>>* lists) const {
    sig.assign(static_cast<std::size_t>(cols_) * static_cast<std::size_t>(rows_), 0x6A09E667F3BCC908ULL);
    if (lists != nullptr) {
        lists->resize(sig.size());
        for (std::vector<std::uint32_t>& l : *lists) {
            l.clear();
        }
    }
    const Rect local{0, 0, key_.area.w, key_.area.h};
    const Point to_local{by.x - key_.area.x, by.y - key_.area.y};
    for (std::size_t i = 0; i < rec.ops.size(); ++i) {
        const HdMapOp& op = rec.ops[i];
        const Rect box = intersect(moved(op.box, to_local), local);
        if (box.empty()) {
            continue;
        }
        const std::uint64_t c = content(op);
        const Point at{op.at.x + to_local.x, op.at.y + to_local.y};
        const std::int32_t tx0 = box.x / kTile;
        const std::int32_t ty0 = box.y / kTile;
        const std::int32_t tx1 = (box.x + box.w - 1) / kTile;
        const std::int32_t ty1 = (box.y + box.h - 1) / kTile;
        for (std::int32_t ty = ty0; ty <= ty1; ++ty) {
            for (std::int32_t tx = tx0; tx <= tx1; ++tx) {
                const std::size_t t =
                    static_cast<std::size_t>(ty) * static_cast<std::size_t>(cols_) + static_cast<std::size_t>(tx);
                const Point o{tx * kTile, ty * kTile};
                const Rect part = intersect(box, {o.x, o.y, kTile, kTile});
                std::uint64_t s = mix(sig[t] ^ c);
                s = mix(s ^ pack(at.x - o.x, at.y - o.y, 0, 0));
                sig[t] = mix(s ^ pack(part.x - o.x, part.y - o.y, part.w, part.h));
                if (lists != nullptr) {
                    (*lists)[t].push_back(static_cast<std::uint32_t>(i));
                }
            }
        }
    }
}

void HdMap::finish(const MapRenderer& renderer) {
    if (!started_) {
        OA4_LOG_WARN("render", "HD map: finish() without begin(); ignored");
        return;
    }
    started_ = false;
    const std::size_t count = static_cast<std::size_t>(cols_) * static_cast<std::size_t>(rows_);
    sign(rec_, {}, sig_new_, &lists_);

    // Can the old picture be kept (moved along)? Only for the same kind of view.
    bool keep = have_prev_ && view_.zoom == 1 && prev_view_.zoom == 1 && view_.rotated == prev_view_.rotated;
    Point by{};
    if (keep) {
        const Point a = cell_screen_position(prev_view_, 64, 64);
        const Point b = cell_screen_position(view_, 64, 64);
        by = {b.x - a.x, b.y - a.y};
        keep = std::abs(by.x) < key_.area.w && std::abs(by.y) < key_.area.h;
    }
    std::vector<bool> dirty(count, !keep);
    if (keep) {
        const std::vector<std::uint64_t>* old = &sig_;
        if (by != Point{}) {
            sign(prev_, by, sig_old_, nullptr);
            old = &sig_old_;
        }
        const Rect from_old = intersect(moved({0, 0, key_.area.w, key_.area.h}, by), {0, 0, key_.area.w, key_.area.h});
        for (std::size_t t = 0; t < count; ++t) {
            const Rect tile = tile_rect(t);
            bool d = sig_new_[t] != (*old)[t] || !inside(tile, from_old);
            for (const Rect& u : unknown_) {
                d = d || !intersect(tile, moved(u, by)).empty();
            }
            dirty[t] = d;
        }
        if (by != Point{}) {
            canvas_.shift({by.x * key_.scale, by.y * key_.scale});
        }
    }

    // Draw the dirty tiles again, and log them as runs per tile row.
    Change change{.shift = keep ? Point{by.x * key_.scale, by.y * key_.scale} : Point{}};
    change.all = !keep;
    tiles_drawn_ = 0;
    const Point origin{key_.area.x, key_.area.y};
    for (std::int32_t ty = 0; ty < rows_; ++ty) {
        Rect run{};
        for (std::int32_t tx = 0; tx <= cols_; ++tx) {
            const std::size_t t =
                static_cast<std::size_t>(ty) * static_cast<std::size_t>(cols_) + static_cast<std::size_t>(tx);
            if (tx < cols_ && dirty[t]) {
                const Rect tile = tile_rect(t);
                const Rect abs = moved(tile, origin);
                canvas_.fill(abs, 0);
                renderer.replay_hd(canvas_, key_.sprites, rec_, lists_[t], abs);
                ++tiles_drawn_;
                run = run.empty() ? tile : Rect{run.x, run.y, tile.x + tile.w - run.x, run.h};
            } else if (!run.empty()) {
                change.rects.push_back(scaled(run, key_.scale));
                run = {};
            }
        }
    }
    if (change.all) {
        change.rects.clear();
    }
    OA4_LOG_TRACE("render", "HD map: {} of {} tiles drawn, moved by ({}, {})", tiles_drawn_, count, by.x, by.y);
    std::swap(prev_, rec_);
    std::swap(sig_, sig_new_);
    prev_view_ = view_;
    have_prev_ = true;
    unknown_.clear();
    log_change(std::move(change));
}

void HdMap::log_change(Change change) {
    change.version = ++version_;
    history_.push_back(std::move(change));
    while (history_.size() > kHistory) {
        history_.pop_front();
    }
}

HdMapChanges HdMap::changes_since(std::uint64_t from) const {
    HdMapChanges out;
    if (from == version_) {
        return out;
    }
    if (from > version_ || history_.empty() || history_.front().version > from + 1) {
        out.all = true;
        return out;
    }
    for (const Change& c : history_) {
        if (c.version <= from) {
            continue;
        }
        if (c.all) {
            out.all = true;
            out.rects.clear();
            return out;
        }
        // Earlier rectangles move with the later shifts.
        if (c.shift != Point{}) {
            for (Rect& r : out.rects) {
                r = moved(r, c.shift);
            }
            out.shift = {out.shift.x + c.shift.x, out.shift.y + c.shift.y};
        }
        out.rects.insert(out.rects.end(), c.rects.begin(), c.rects.end());
    }
    return out;
}

}  // namespace oa4::render
