#include "oa4/editor_ui/ui_scale.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace oa4::editor_ui {

int clamp_ui_scale(int setting) noexcept {
    if (setting == kUiScaleAuto) {
        return kUiScaleAuto;
    }
    return std::clamp(setting, kUiScaleMin, kUiScaleMax);
}

int auto_ui_scale_percent(float content_scale) noexcept {
    if (!(content_scale > 0.0F) || !std::isfinite(content_scale)) {
        return 100;
    }
    const int percent = static_cast<int>(std::lround(content_scale * 20.0F)) * 5;  // nearest 5 %
    return std::clamp(percent, kUiScaleMin, kUiScaleMax);
}

int height_ui_scale_percent(int display_height_px) noexcept {
    if (display_height_px <= 0) {
        return 0;
    }
    const double wanted = static_cast<double>(display_height_px) * 100.0 / 864.0;
    int best = kUiScalePresets.front();
    for (const int p : kUiScalePresets) {
        if (std::abs(p - wanted) < std::abs(best - wanted)) {
            best = p;
        }
    }
    return best;
}

int auto_ui_scale_percent(float content_scale, int display_height_px) noexcept {
    return std::max(auto_ui_scale_percent(content_scale), height_ui_scale_percent(display_height_px));
}

int resolve_ui_scale(int setting, float content_scale, int display_height_px) noexcept {
    return setting == kUiScaleAuto ? auto_ui_scale_percent(content_scale, display_height_px) : clamp_ui_scale(setting);
}

int step_ui_scale(int current_percent, int direction) noexcept {
    if (direction > 0) {
        for (const int p : kUiScalePresets) {
            if (p > current_percent) {
                return p;
            }
        }
        return std::max(current_percent, kUiScalePresets.back());
    }
    if (direction < 0) {
        for (auto it = kUiScalePresets.rbegin(); it != kUiScalePresets.rend(); ++it) {
            if (*it < current_percent) {
                return *it;
            }
        }
        return std::min(current_percent, kUiScalePresets.front());
    }
    return current_percent;
}

std::optional<int> parse_ui_scale(std::string_view text) noexcept {
    if (text == "auto") {
        return kUiScaleAuto;
    }
    if (!text.empty() && text.back() == '%') {
        text.remove_suffix(1);
    }
    int value = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end != text.data() + text.size() || value <= 0) {
        return std::nullopt;
    }
    return clamp_ui_scale(value);
}

DockFractions dock_fractions_px(float work_width, float work_height, const DockMinimum& min) noexcept {
    if (!(work_width > 1.0F) || !(work_height > 1.0F)) {
        return {.left = 0.16F, .right = 0.24F, .bottom = 0.22F};  // no usable area yet
    }
    float left = min.left / work_width;
    float right = min.right / work_width;
    constexpr float kSides = 0.6F;  // the map keeps 40 % of the width
    if (left + right > kSides) {
        const float f = kSides / (left + right);
        left *= f;
        right *= f;
    }
    const float bottom = std::min(min.bottom / work_height, 0.5F);
    // DockBuilderSplitNode takes the share of the node being split: the right split runs after the left one.
    return {.left = left, .right = right / (1.0F - left), .bottom = bottom};
}

DockFractions dock_fractions(float work_width, float work_height, int scale_percent) noexcept {
    const float k = static_cast<float>(clamp_ui_scale(scale_percent == kUiScaleAuto ? 100 : scale_percent)) / 100.0F;
    return dock_fractions_px(
        work_width, work_height,
        {.left = kDockLeftPoints * k, .right = kDockRightPoints * k, .bottom = kDockBottomPoints * k});
}

bool dock_size_changed(float old_w, float old_h, float new_w, float new_h) noexcept {
    return std::abs(old_w - new_w) >= 2.0F || std::abs(old_h - new_h) >= 2.0F;
}

}  // namespace oa4::editor_ui
