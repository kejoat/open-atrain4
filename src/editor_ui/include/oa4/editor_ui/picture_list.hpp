#pragma once
// Picture lists of the editor's tool panels (#67): a grid of tiles, each with a thumbnail, the choice's name and its
// raw number as a small hint. The thumbnails come from the game's own map renderer: the choice's commands run on a
// blank scratch map (one transaction, rolled back), and the pixels that differ from the empty map are the picture -
// the same "after minus before" idea as the ghost preview. Without game graphics (preview set) a thumbnail can be
// empty; the tile then shows a placeholder with the name.
//
// One shared widget for every tool (proposal #71 item 3): the pictures go to Dear ImGui as user textures
// (ImTextureData, uploaded by the renderer backend), two-times enlarged with nearest neighbour so the backend's linear
// filter keeps the pixel art sharp.
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "oa4/editor/document.hpp"
#include "oa4/editor_ui/choices.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/map_view.hpp"

struct ImTextureData;

namespace oa4::editor_ui {

// A cropped picture: palette indices, -1 = transparent.
struct Thumbnail {
    std::int32_t w = 0;
    std::int32_t h = 0;
    std::vector<std::int16_t> pixels{};
    [[nodiscard]] bool empty() const noexcept { return w == 0 || h == 0; }
};

class ThumbnailCache {
public:
    // `renderer` (the shell's, may be null: no pictures) must outlive the cache.
    ThumbnailCache(const editor::Tables& tables, render::MapRenderer* renderer, const formats::Palette& palette);
    ThumbnailCache(const ThumbnailCache&) = delete;
    ThumbnailCache& operator=(const ThumbnailCache&) = delete;
    ThumbnailCache(ThumbnailCache&&) = delete;
    ThumbnailCache& operator=(ThumbnailCache&&) = delete;
    ~ThumbnailCache();

    // The picture of `build` (nullptr while it is not made yet). At most a few new pictures per frame (new_frame()).
    const Thumbnail* get(std::span<const editor::Command> build);
    void new_frame() noexcept { budget_ = kPerFrame; }
    [[nodiscard]] const formats::Palette& palette() const noexcept { return palette_; }
    // Makes the picture now, without the frame budget (tests).
    [[nodiscard]] Thumbnail make(std::span<const editor::Command> build);
    // The ImGui texture of a picture of this cache (made on first use; null without an ImGui context or for an empty
    // picture).
    [[nodiscard]] ImTextureData* texture(const Thumbnail& t);

private:
    static constexpr int kPerFrame = 3;
    const editor::Tables& tables_;
    render::MapRenderer* renderer_;
    formats::Palette palette_;
    std::unique_ptr<editor::Document> scratch_;
    std::optional<render::Framebuffer8> before_;
    std::map<std::string, Thumbnail> cache_;
    std::map<const Thumbnail*, ImTextureData*> textures_;
    int budget_ = kPerFrame;
};

// Draws `t` scaled to fit the box (at most `max_scale`) and centred in it.
void draw_thumbnail(ThumbnailCache& cache, const Thumbnail& t, float x0, float y0, float x1, float y1,
                    float max_scale = 2.0F);

// The tile grid (a choice with an arrow gets its direction arrow drawn on the tile); returns the index of the clicked
// choice or -1. `selected` is highlighted. Tiles wrap to the panel width. `thumbs` may be null (names only).
int picture_list(const char* id, std::span<const Choice> choices, int selected, ThumbnailCache* thumbs);

}  // namespace oa4::editor_ui
