#include "oa4/editor_ui/picture_list.hpp"

#include <imgui.h>
#include <imgui_internal.h>  // RegisterUserTexture (ImGui 1.92+, still internal)

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>

#include "oa4/core/log.hpp"
#include "oa4/editor_ui/view.hpp"

namespace oa4::editor_ui {

namespace {

// The scratch picture: big enough for a station (8 rows of 5 cells) around kThumbCell with the camera at (0, 0).
constexpr render::Size kCanvas{768, 576};
constexpr render::Rect kRedraw{32, 16, 704, 544};

render::Framebuffer8 draw(render::MapRenderer& renderer, const world::MapData& map) {
    render::Framebuffer8 fb(kCanvas, 0);
    render::MapViewport vp;
    vp.cell_x = 0;
    vp.cell_y = 0;
    vp.redraw = kRedraw;
    draw_map_picture(renderer, fb, map, vp, {});
    return fb;
}

std::string key_of(std::span<const editor::Command> build) {
    std::string key;
    for (const editor::Command& c : build) {
        key += editor::to_string(c);
        key += '\n';
    }
    return key;
}

constexpr std::int32_t kTextureScale = 2;

}  // namespace

namespace {

// Textures of destroyed caches that the backend still has to free: ImGui destroys them on its next frame
// (WantDestroyNextFrame), or the backend's shutdown does; they are unregistered and deleted once destroyed.
std::vector<ImTextureData*>& retired() {
    static std::vector<ImTextureData*> list;
    return list;
}

void sweep_retired() {
    if (ImGui::GetCurrentContext() == nullptr) {
        return;
    }
    std::erase_if(retired(), [](ImTextureData* tex) {
        if (tex->Status != ImTextureStatus_Destroyed) {
            return false;
        }
        ImGui::UnregisterUserTexture(tex);
        delete tex;  // NOLINT(cppcoreguidelines-owning-memory)
        return true;
    });
}

}  // namespace

ThumbnailCache::ThumbnailCache(const editor::Tables& tables, render::MapRenderer* renderer,
                               const formats::Palette& palette)
    : tables_(tables), renderer_(renderer), palette_(palette) {
    sweep_retired();
}

ThumbnailCache::~ThumbnailCache() {
    if (ImGui::GetCurrentContext() == nullptr) {
        // The context is gone before the cache (e.g. a test's scope): user textures were never owned by ImGui, and no
        // backend can hold them any more, so they are freed here.
        for (auto& [pic, tex] : textures_) {
            delete tex;  // NOLINT(cppcoreguidelines-owning-memory)
        }
        return;
    }
    for (auto& [pic, tex] : textures_) {
        if (tex->TexID == ImTextureID_Invalid) {
            ImGui::UnregisterUserTexture(tex);  // never reached the backend
            delete tex;                         // NOLINT(cppcoreguidelines-owning-memory)
        } else {
            tex->WantDestroyNextFrame = true;
            retired().push_back(tex);
        }
    }
    sweep_retired();
}

Thumbnail ThumbnailCache::make(std::span<const editor::Command> build) {
    Thumbnail out;
    if (renderer_ == nullptr || build.empty()) {
        return out;
    }
    try {
        if (!scratch_) {
            scratch_ = editor::Document::create_blank(tables_, 1, "THUMBS");
        }
        if (!before_) {
            before_ = draw(*renderer_, map_data(*scratch_));
        }
        scratch_->begin("thumbnail");
        bool ok = true;
        for (const editor::Command& c : build) {
            if (const editor::Result r = scratch_->execute(c); !r.ok()) {
                OA4_LOG_DEBUG("editor.ui", "thumbnail: {} refused on the blank map ({})", editor::to_string(c),
                              r.message);
                ok = false;
                break;
            }
        }
        const bool terrain_raised = std::ranges::any_of(build, [](const editor::Command& c) {
            const auto* t = std::get_if<editor::TerrainEdit>(&c);
            return t != nullptr && t->tool == "set";
        });
        std::optional<render::Framebuffer8> after;
        if (ok) {
            after = draw(*renderer_, map_data(*scratch_));
        }
        scratch_->rollback();
        if (!after) {
            return out;
        }
        // The pixels that differ from the empty map, cropped to their box.
        std::int32_t x0 = std::numeric_limits<std::int32_t>::max();
        std::int32_t y0 = x0;
        std::int32_t x1 = -1;
        std::int32_t y1 = -1;
        for (std::int32_t y = 0; y < kCanvas.h; ++y) {
            for (std::int32_t x = 0; x < kCanvas.w; ++x) {
                if (after->at({x, y}) != before_->at({x, y})) {
                    x0 = std::min(x0, x);
                    y0 = std::min(y0, y);
                    x1 = std::max(x1, x);
                    y1 = std::max(y1, y);
                }
            }
        }
        if (x1 < 0) {
            return out;
        }
        out.w = x1 - x0 + 1;
        out.h = y1 - y0 + 1;
        out.pixels.assign(static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h), -1);
        for (std::int32_t y = 0; y < out.h; ++y) {
            for (std::int32_t x = 0; x < out.w; ++x) {
                const render::Point p{x0 + x, y0 + y};
                if (after->at(p) == before_->at(p)) {
                    continue;
                }
                // #340/#351: raised ground (ski slope) leaves its black cliff base as a solid diamond. It is shown as
                // the blank map's ground, so the slope stands on ground like the other pictures.
                const bool cliff_base = terrain_raised && after->at(p) == 0;
                out.pixels[static_cast<std::size_t>(y * out.w + x)] = cliff_base ? before_->at(p) : after->at(p);
            }
        }
    } catch (const std::exception& e) {
        OA4_LOG_WARN("editor.ui", "thumbnail not made: {}", e.what());
        if (scratch_) {
            (void)scratch_->rollback();  // false when no transaction is open
        }
        out = {};
    }
    return out;
}

const Thumbnail* ThumbnailCache::get(std::span<const editor::Command> build) {
    std::string key = key_of(build);
    if (const auto it = cache_.find(key); it != cache_.end()) {
        return &it->second;
    }
    if (budget_ <= 0) {
        return nullptr;
    }
    --budget_;
    return &cache_.emplace(std::move(key), make(build)).first->second;
}

ImTextureData* ThumbnailCache::texture(const Thumbnail& t) {
    if (t.empty() || ImGui::GetCurrentContext() == nullptr) {
        return nullptr;
    }
    if (const auto it = textures_.find(&t); it != textures_.end()) {
        return it->second;
    }
    auto* tex = new ImTextureData();  // NOLINT(cppcoreguidelines-owning-memory): handed to ImGui, see the destructor
    tex->Create(ImTextureFormat_RGBA32, t.w * kTextureScale, t.h * kTextureScale);
    auto* px = static_cast<unsigned char*>(tex->GetPixels());
    for (std::int32_t y = 0; y < tex->Height; ++y) {
        for (std::int32_t x = 0; x < tex->Width; ++x) {
            const std::int16_t v = t.pixels[static_cast<std::size_t>((y / kTextureScale) * t.w + x / kTextureScale)];
            unsigned char* p = px + 4 * (static_cast<std::size_t>(y) * static_cast<std::size_t>(tex->Width) +
                                         static_cast<std::size_t>(x));
            if (v < 0) {
                p[0] = p[1] = p[2] = p[3] = 0;
            } else {
                const formats::Rgb c = palette_.colors[static_cast<std::size_t>(v)];
                p[0] = c.r;
                p[1] = c.g;
                p[2] = c.b;
                p[3] = 255;
            }
        }
    }
    ImGui::RegisterUserTexture(tex);
    textures_.emplace(&t, tex);
    return tex;
}

void draw_thumbnail(ThumbnailCache& cache, const Thumbnail& t, float x0, float y0, float x1, float y1,
                    float max_scale) {
    ImTextureData* tex = cache.texture(t);
    if (tex == nullptr) {
        return;
    }
    const float s = std::min({(x1 - x0) / static_cast<float>(t.w), (y1 - y0) / static_cast<float>(t.h), max_scale});
    const float ox = x0 + ((x1 - x0) - s * static_cast<float>(t.w)) / 2.0F;
    const float oy = y0 + ((y1 - y0) - s * static_cast<float>(t.h)) / 2.0F;
    ImGui::GetWindowDrawList()->AddImage(tex->GetTexRef(), ImVec2(ox, oy),
                                         ImVec2(ox + s * static_cast<float>(t.w), oy + s * static_cast<float>(t.h)));
}

namespace {

// A game direction (direction_vector) as an arrow centred on `centre`; `size` = half its length.
void draw_arrow(ImDrawList* dl, ImVec2 centre, float size, std::int32_t direction, ImU32 colour) {
    const auto [vx, vy] = direction_vector(direction);
    const float len = std::sqrt(vx * vx + vy * vy);
    if (len == 0.0F) {
        return;
    }
    const ImVec2 dir(vx / len, vy / len);
    const ImVec2 side(-dir.y, dir.x);
    const ImVec2 tip(centre.x + dir.x * size, centre.y + dir.y * size);
    const ImVec2 tail(centre.x - dir.x * size, centre.y - dir.y * size);
    const float head = size * 0.55F;
    const ImVec2 base(tip.x - dir.x * head, tip.y - dir.y * head);
    dl->AddLine(tail, base, colour, std::max(2.0F, size * 0.18F));
    dl->AddTriangleFilled(tip, ImVec2(base.x + side.x * head * 0.6F, base.y + side.y * head * 0.6F),
                          ImVec2(base.x - side.x * head * 0.6F, base.y - side.y * head * 0.6F), colour);
}

}  // namespace

int picture_list(const char* id, std::span<const Choice> choices, int selected, ThumbnailCache* thumbs) {
    int clicked = -1;
    ImGui::PushID(id);
    const float unit = ImGui::GetFontSize();
    // #339: three text lines (two for the name) under the picture, so a long name wraps and keeps its variant number
    // "(2)".
    const ImVec2 tile(unit * 6.5F, unit * 7.0F);
    const float picture_h = tile.y - unit * 3.0F;
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    for (std::size_t i = 0; i < choices.size(); ++i) {
        const Choice& c = choices[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginDisabled(!c.enabled);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (ImGui::Selectable("##tile", static_cast<int>(i) == selected, ImGuiSelectableFlags_None, tile)) {
            clicked = static_cast<int>(i);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            std::string tip = c.name;
            for (const std::string* more : {&c.tip, &c.hint}) {
                if (!more->empty()) {
                    tip += "\n" + *more;
                }
            }
            ImGui::SetTooltip("%s", tip.c_str());
        }
        const Thumbnail* t = thumbs != nullptr && !c.build.empty() ? thumbs->get(c.build) : nullptr;
        if (t != nullptr && !t->empty()) {
            draw_thumbnail(*thumbs, *t, at.x + 2.0F, at.y + unit, at.x + tile.x - 2.0F, at.y + picture_h);
        } else {
            // Placeholder (no game graphics, or the picture is still being made).
            ImGui::GetWindowDrawList()->AddRect(ImVec2(at.x + 4.0F, at.y + unit),
                                                ImVec2(at.x + tile.x - 4.0F, at.y + picture_h - 2.0F),
                                                ImGui::GetColorU32(ImGuiCol_Border), 3.0F);
        }
        if (c.arrow >= 0) {
            // A direction arrow: big in the middle of a picture-less tile, small in the corner over a picture.
            const bool alone = t == nullptr || t->empty();
            const float size = alone ? unit * 1.6F : unit * 0.9F;
            const ImVec2 centre = alone ? ImVec2(at.x + tile.x / 2.0F, at.y + (unit + picture_h) / 2.0F)
                                        : ImVec2(at.x + tile.x - size - 2.0F, at.y + unit + size * 0.6F);
            draw_arrow(ImGui::GetWindowDrawList(), centre, size, c.arrow, ImGui::GetColorU32(ImGuiCol_PlotHistogram));
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
        const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        const ImVec4 clip(at.x + 2.0F, at.y, at.x + tile.x - 2.0F, at.y + tile.y);
        const float text_y = at.y + picture_h;
        // #339: a long name wraps in two lines; its variant number "(n)" always gets the line below.
        std::string base = c.name;
        std::string suffix;
        if (const auto cut = base.rfind(" ("); cut != std::string::npos && base.back() == ')') {
            suffix = base.substr(cut + 1);
            base.resize(cut);
        }
        const ImVec4 name_clip(at.x + 2.0F, at.y, at.x + tile.x - 2.0F, text_y + 2.0F * unit);
        dl->AddText(ImGui::GetFont(), unit, ImVec2(at.x + 3.0F, text_y), ink, base.c_str(), nullptr, tile.x - 6.0F,
                    &name_clip);
        if (!suffix.empty()) {
            const float lines = std::min(
                2.0F, std::ceil(ImGui::CalcTextSize(base.c_str(), nullptr, false, tile.x - 6.0F).y / unit - 0.01F));
            dl->AddText(ImGui::GetFont(), unit, ImVec2(at.x + 3.0F, text_y + lines * unit), ink, suffix.c_str(),
                        nullptr, 0.0F, &clip);
        }
        dl->AddText(ImGui::GetFont(), unit * 0.8F, ImVec2(at.x + 3.0F, at.y + 1.0F), dim, c.hint.c_str(), nullptr, 0.0F,
                    &clip);
        ImGui::EndDisabled();
        ImGui::PopID();
        // Next tile on the same row while it fits.
        const ImVec2 next = ImGui::GetItemRectMax();
        if (i + 1 < choices.size() && next.x + ImGui::GetStyle().ItemSpacing.x + tile.x <= right) {
            ImGui::SameLine();
        }
    }
    ImGui::PopID();
    return clicked;
}

}  // namespace oa4::editor_ui
