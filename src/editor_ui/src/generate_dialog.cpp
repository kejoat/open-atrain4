#include "oa4/editor_ui/generate_dialog.hpp"

#include <imgui.h>
#include <imgui_internal.h>  // RegisterUserTexture (ImGui 1.92+, still internal)

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <exception>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/editor_ui/tool_texts.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/preview.hpp"

namespace oa4::editor_ui {

namespace {

namespace g = tt::generate;

const char* tx(const UiText& t, Lang lang) {
    return pick_text(t, lang);
}

void to_buf(char* dst, std::size_t size, const std::string& s) {
    const std::size_t n = std::min(s.size(), size - 1);
    std::copy_n(s.data(), n, dst);
    dst[n] = '\0';
}

// A combo over a table of UiText; `index` stays inside the table.
template <std::size_t N>
void combo(const char* label, int& index, const std::array<UiText, N>& names, Lang lang) {
    index = std::clamp(index, 0, static_cast<int>(N) - 1);
    if (ImGui::BeginCombo(label, tx(names[static_cast<std::size_t>(index)], lang))) {
        for (std::size_t i = 0; i < N; ++i) {
            if (ImGui::Selectable(tx(names[i], lang), static_cast<int>(i) == index)) {
                index = static_cast<int>(i);
            }
        }
        ImGui::EndCombo();
    }
}

// A turning arc as the busy indicator.
void spinner(float time) {
    const float r = ImGui::GetFontSize() * 0.6F;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 c(p.x + r, p.y + r);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float a0 = time * 6.0F;
    dl->PathArcTo(c, r, a0, a0 + 4.5F, 24);
    dl->PathStroke(ImGui::GetColorU32(ImGuiCol_PlotLinesHovered), 0, 3.0F);
    ImGui::Dummy(ImVec2(2.0F * r, 2.0F * r));
}

}  // namespace

GenerateDialog::GenerateDialog(const editor::Tables& tables) : tables_(tables) {
    fill(mapgen::Params{});
}

GenerateDialog::~GenerateDialog() {
    if (future_.valid()) {
        future_.wait();  // the worker reads tables_, which the shell owns
    }
    if (texture_ != nullptr) {
        if (ImGui::GetCurrentContext() == nullptr || texture_->TexID == ImTextureID_Invalid) {
            if (ImGui::GetCurrentContext() != nullptr) {
                ImGui::UnregisterUserTexture(texture_);
            }
            delete texture_;  // NOLINT(cppcoreguidelines-owning-memory)
        } else {
            texture_->WantDestroyNextFrame = true;  // the backend frees it; the context owns the rest
        }
        texture_ = nullptr;
    }
    if (ImGui::GetCurrentContext() == nullptr) {
        for (ImTextureData* t : retired_) {
            delete t;  // NOLINT(cppcoreguidelines-owning-memory)
        }
    }
}

void GenerateDialog::fill(const mapgen::Params& p) {
    region_ = static_cast<int>(p.region);
    hills_ = static_cast<int>(p.hills);
    town_size_ = static_cast<int>(p.town_size);
    city_size_ = static_cast<int>(p.city_size);
    difficulty_ = static_cast<int>(p.difficulty);
    extent_ = static_cast<int>(p.extent);
    water_ = static_cast<int>(p.water_share);
    rivers_ = static_cast<int>(p.rivers);
    forest_ = static_cast<int>(p.forest_share);
    towns_ = static_cast<int>(p.towns);
    slot_ = static_cast<int>(p.slot);
    opt_towns_ = p.opt_towns;
    opt_vegetation_ = p.opt_vegetation;
    opt_network_ = p.opt_network;
    empty_map_ = !p.opt_towns && !p.opt_vegetation && !p.opt_network;
    to_buf(seed_.data(), seed_.size(), p.seed ? std::to_string(*p.seed) : std::to_string(mapgen::random_seed()));
    to_buf(name_.data(), name_.size(), p.name);
}

void GenerateDialog::open(const mapgen::Params& preset) {
    OA4_LOG_SCOPE("GenerateDialog::open", "seed={}", preset.seed ? std::to_string(*preset.seed) : std::string{"-"});
    fill(preset);
    result_.reset();
    preview_.clear();
    result_key_.clear();
    error_.clear();
    want_open_ = true;
}

void GenerateDialog::open() {
    open(mapgen::Params{});
}

std::optional<mapgen::Params> GenerateDialog::params(std::string* error) const {
    mapgen::Params p;
    std::uint64_t seed = 0;
    const char* first = seed_.data();
    const char* last = first + std::strlen(first);
    const auto [end, ec] = std::from_chars(first, last, seed);
    if (first == last || ec != std::errc{} || end != last) {
        if (error != nullptr) {
            *error = "seed: not a number";
        }
        return std::nullopt;
    }
    p.seed = seed;
    p.region = static_cast<mapgen::Region>(std::clamp(region_, 0, 4));
    p.hills = static_cast<mapgen::Hills>(std::clamp(hills_, 0, 3));
    p.town_size = static_cast<mapgen::TownSize>(std::clamp(town_size_, 0, 2));
    p.city_size = static_cast<mapgen::CitySize>(std::clamp(city_size_, 0, 2));
    p.difficulty = static_cast<mapgen::Difficulty>(std::clamp(difficulty_, 0, 2));
    p.extent = static_cast<unsigned>(extent_);
    p.water_share = static_cast<unsigned>(water_);
    p.rivers = static_cast<unsigned>(rivers_);
    p.forest_share = static_cast<unsigned>(forest_);
    p.towns = static_cast<unsigned>(towns_);
    p.slot = static_cast<unsigned>(slot_);
    p.opt_towns = !empty_map_ && opt_towns_;
    p.opt_vegetation = !empty_map_ && opt_vegetation_;
    p.opt_network = !empty_map_ && opt_network_;
    p.name = name_.data();
    return p;
}

std::string GenerateDialog::key() const {
    const auto p = params();
    return p ? mapgen::to_json(*p).dump(false) : std::string{};
}

bool GenerateDialog::start() {
    OA4_LOG_SCOPE("GenerateDialog::start", "busy={}", busy());
    if (busy()) {
        return false;
    }
    std::string why;
    const auto p = params(&why);
    if (!p) {
        OA4_LOG_WARN("editor.ui", "generate: {}", why);
        return false;
    }
    if (const auto errors = mapgen::validate(*p); !errors.empty()) {
        OA4_LOG_WARN("editor.ui", "generate: {}", errors.front());
        error_ = errors.front();
        return false;
    }
    result_.reset();
    preview_.clear();
    error_.clear();
    busy_time_ = 0.0F;
    result_key_ = mapgen::to_json(*p).dump(false);
    OA4_LOG_INFO("editor.ui", "generating a map on a worker thread: seed {}", *p->seed);
    future_ = std::async(std::launch::async, [params = *p, tables = &tables_]() {
        Outcome out;
        try {
            out.doc = mapgen::generate(params, *tables);
            out.preview = mapgen::render_preview(*out.doc);
            out.doc->clear_history();  // the player's own editing starts with an empty history
        } catch (const std::exception& e) {
            out.doc.reset();
            out.error = e.what();
        }
        return out;
    });
    return true;
}

void GenerateDialog::poll() {
    if (!future_.valid() || future_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return;
    }
    Outcome out = future_.get();
    if (!out.doc) {
        error_ = out.error;
        result_key_.clear();
        OA4_LOG_ERROR("editor.ui", "generating the map failed: {}", out.error);
        return;
    }
    result_ = std::move(out.doc);
    preview_ = std::move(out.preview);
    OA4_LOG_INFO("editor.ui", "map '{}' generated, hash {}", result_->display_name(), result_->state_hash());
    set_preview_texture();
}

void GenerateDialog::wait() {
    if (future_.valid()) {
        future_.wait();
    }
    poll();
}

std::unique_ptr<editor::Document> GenerateDialog::take() {
    if (!result_ || key() != result_key_) {
        return nullptr;
    }
    drop_texture();
    preview_.clear();
    dismiss_ = open_;  // accepted by a script: the popup closes in the next frame
    return std::move(result_);
}

void GenerateDialog::drop_texture() {
    if (texture_ != nullptr && ImGui::GetCurrentContext() != nullptr) {
        texture_->WantDestroyNextFrame = true;
        retired_.push_back(texture_);
    } else {
        delete texture_;  // NOLINT(cppcoreguidelines-owning-memory)
    }
    texture_ = nullptr;
}

void GenerateDialog::set_preview_texture() {
    drop_texture();
    if (ImGui::GetCurrentContext() == nullptr) {
        return;
    }
    const int size = static_cast<int>(mapgen::kPreviewSize);
    if (preview_.size() != static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4U) {
        OA4_LOG_WARN("editor.ui", "preview has {} bytes, expected {}x{}x4", preview_.size(), size, size);
        return;
    }
    texture_ = new ImTextureData();  // NOLINT(cppcoreguidelines-owning-memory): handed to ImGui
    texture_->Create(ImTextureFormat_RGBA32, size, size);
    std::memcpy(texture_->GetPixels(), preview_.data(), preview_.size());
    ImGui::RegisterUserTexture(texture_);
}

std::unique_ptr<editor::Document> GenerateDialog::ui(Lang lang) {
    // Textures retired earlier are freed once the backend has destroyed them.
    std::erase_if(retired_, [](ImTextureData* t) {
        if (t->Status != ImTextureStatus_Destroyed) {
            return false;
        }
        ImGui::UnregisterUserTexture(t);
        delete t;  // NOLINT(cppcoreguidelines-owning-memory)
        return true;
    });
    poll();
    if (want_open_) {
        want_open_ = false;
        open_ = true;
        ImGui::OpenPopup("###generate");
    }
    if (!open_) {
        return nullptr;
    }
    const ImGuiStyle& style = ImGui::GetStyle();
    const char* title = tx(g::kTitle, lang);
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(ImGui::CalcTextSize(title).x + 2.0F * style.WindowPadding.x + 2.0F * style.FramePadding.x, 0.0F),
        ImVec2(FLT_MAX, FLT_MAX));
    const std::string window_title = std::string{title} + "###generate";
    if (!ImGui::BeginPopupModal(window_title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        open_ = false;
        return nullptr;
    }
    if (dismiss_) {
        dismiss_ = false;
        open_ = false;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return nullptr;
    }
    std::unique_ptr<editor::Document> accepted;
    const float em = ImGui::GetFontSize();
    // The form and the preview side by side in a child that scrolls when the window is small (the footer stays below).
    const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
    const float line = ImGui::GetFrameHeightWithSpacing();
    const float footer =
        4.0F * line + 2.0F * style.WindowPadding.y + ImGui::GetFrameHeight() + 2.0F * style.ItemSpacing.y;
    const float child_h = std::clamp(0.95F * work.y - footer, 3.0F * line, 21.0F * line);
    const float child_w = std::min(64.0F * em, 0.95F * work.x - 2.0F * style.WindowPadding.x);
    ImGui::BeginChild("###genform", ImVec2(child_w, child_h), ImGuiChildFlags_None,
                      ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::BeginGroup();
    ImGui::BeginDisabled(busy());
    ImGui::SetNextItemWidth(18.0F * em);
    combo(tx(g::kRegion, lang), region_, g::kRegions, lang);
    // Seed with the random button.
    ImGui::SetNextItemWidth(12.0F * em);
    ImGui::InputText(tx(g::kSeed, lang), seed_.data(), seed_.size(), ImGuiInputTextFlags_CharsDecimal);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tx(g::kSeedTip, lang));
    }
    ImGui::SameLine();
    if (ImGui::Button(tx(g::kRandom, lang))) {
        to_buf(seed_.data(), seed_.size(), std::to_string(mapgen::random_seed()));
    }
    ImGui::SetNextItemWidth(14.0F * em);
    ImGui::SliderInt(tx(g::kExtent, lang), &extent_, 50, 100);
    ImGui::SetNextItemWidth(14.0F * em);
    ImGui::SliderInt(tx(g::kWater, lang), &water_, 0, 70);
    ImGui::SetNextItemWidth(18.0F * em);
    combo(tx(g::kHills, lang), hills_, g::kHillNames, lang);
    ImGui::SetNextItemWidth(14.0F * em);
    ImGui::SliderInt(tx(g::kRivers, lang), &rivers_, 0, 6);
    ImGui::SetNextItemWidth(14.0F * em);
    ImGui::SliderInt(tx(g::kForest, lang), &forest_, 0, 40);
    ImGui::SetNextItemWidth(14.0F * em);
    ImGui::SliderInt(tx(g::kTowns, lang), &towns_, 2, 16);
    ImGui::SetNextItemWidth(18.0F * em);
    combo(tx(g::kTownSize, lang), town_size_, g::kTownSizes, lang);
    ImGui::SetNextItemWidth(18.0F * em);
    combo(tx(g::kCitySize, lang), city_size_, g::kCitySizes, lang);

    ImGui::SeparatorText(tx(g::kOptions, lang));
    if (ImGui::Checkbox(tx(g::kEmpty, lang), &empty_map_) && !empty_map_) {
        opt_towns_ = opt_vegetation_ = true;  // leaving "empty" brings back the usual content
    }
    ImGui::BeginDisabled(empty_map_);
    ImGui::Checkbox(tx(g::kOptTowns, lang), &opt_towns_);
    ImGui::Checkbox(tx(g::kOptVegetation, lang), &opt_vegetation_);
    ImGui::Checkbox(tx(g::kOptNetwork, lang), &opt_network_);
    ImGui::EndDisabled();

    ImGui::SeparatorText(tx(g::kScenario, lang));
    ImGui::SetNextItemWidth(14.0F * em);
    ImGui::InputText(tx(g::kName, lang), name_.data(), name_.size());
    ImGui::SetNextItemWidth(18.0F * em);
    combo(tx(g::kDifficulty, lang), difficulty_, g::kDifficulties, lang);
    ImGui::SetNextItemWidth(14.0F * em);
    ImGui::SliderInt(tx(g::kSlot, lang), &slot_, 1, 10, "MAP%02d");
    ImGui::EndDisabled();
    ImGui::EndGroup();
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 16.0F * em);

    // The preview, the busy indicator or the reason for a refusal.
    std::string why;
    const std::optional<mapgen::Params> now = params(&why);
    std::vector<std::string> problems;
    if (!now) {
        problems.emplace_back(tx(g::kSeedBad, lang));
    } else {
        problems = mapgen::validate(*now);
    }
    const bool current = result_ && key() == result_key_;
    if (busy()) {
        busy_time_ += ImGui::GetIO().DeltaTime;
        spinner(busy_time_);
        ImGui::SameLine();
        ImGui::TextUnformatted(tx(g::kBusy, lang));
    } else if (texture_ != nullptr && result_) {
        const float side = 16.0F * em;  // 256 px at the default font
        ImGui::Image(texture_->GetTexRef(), ImVec2(side, side));
        ImGui::TextDisabled("%s", tx(g::kPreview, lang));
        if (!current) {
            ImGui::TextColored(ImVec4(0.95F, 0.75F, 0.2F, 1.0F), "%s", tx(g::kStale, lang));
        }
    } else if (!error_.empty()) {
        ImGui::TextColored(ImVec4(1.0F, 0.4F, 0.4F, 1.0F), "%s: %s", tx(g::kFailed, lang), error_.c_str());
    }
    for (const std::string& p : problems) {
        ImGui::TextColored(ImVec4(1.0F, 0.4F, 0.4F, 1.0F), "%s", p.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    ImGui::EndChild();
    {
        const float wrap = 40.0F * em;
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
        ImGui::TextDisabled("%s", tx(g::kHint, lang));
        ImGui::PopTextWrapPos();
    }

    const bool can_start = !busy() && problems.empty();
    ImGui::BeginDisabled(!can_start);
    if (ImGui::Button(tx(result_ ? g::kAgain : g::kGenerate, lang))) {
        start();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!current || busy());
    if (ImGui::Button(tx(g::kUse, lang))) {
        accepted = take();
        ImGui::CloseCurrentPopup();
        open_ = false;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr(Str::cancel, lang))) {
        ImGui::CloseCurrentPopup();
        open_ = false;
        result_.reset();
        drop_texture();
        preview_.clear();
    }
    ImGui::EndPopup();
    return accepted;
}

}  // namespace oa4::editor_ui
