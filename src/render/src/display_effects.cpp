#include "oa4/render/display_effects.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace oa4::render {

namespace {

struct Preset {
    std::string_view name;
    float scanlines;
    float mask;
    float curvature;
    float vignette;
    float glow;
    float soft_edge;
    bool cheap;
};

// Own settings (not copied from any shader set); the numbers were tuned by eye at 2x..4x on a 640x480 canvas.
constexpr std::array<Preset, 9> kPresets{{
    {"off", 0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F, false},
    {"scanlines-light", 0.25F, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F, true},
    {"scanlines", 0.5F, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F, true},
    {"glow-cheap", 0.0F, 0.0F, 0.0F, 0.0F, 0.4F, 0.0F, true},
    {"glow", 0.0F, 0.0F, 0.0F, 0.0F, 0.5F, 0.0F, false},
    {"soft-edge", 0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 0.6F, true},
    {"crt-cheap", 0.5F, 0.0F, 0.0F, 0.25F, 0.0F, 0.0F, true},
    {"crt", 0.5F, 0.5F, 0.0F, 0.25F, 0.0F, 0.0F, false},
    {"crt-curved", 0.5F, 0.5F, 0.5F, 0.3F, 0.35F, 0.0F, false},
}};

const Preset* find_preset(std::string_view name) noexcept {
    for (const Preset& p : kPresets) {
        if (p.name == name) {
            return &p;
        }
    }
    return nullptr;
}

bool in_percent(const std::optional<int>& v) noexcept {
    return !v.has_value() || (*v >= 0 && *v <= 100);
}

}  // namespace

bool EffectSpec::requests_effect() const noexcept {
    const auto on = [](const std::optional<int>& v) { return v.has_value() && *v > 0; };
    return preset != "off" || on(scanlines) || on(mask) || on(curvature) || on(vignette) || on(glow) || on(soft_edge);
}

const std::vector<std::string_view>& preset_names() {
    static const std::vector<std::string_view> names = [] {
        std::vector<std::string_view> n;
        for (const Preset& p : kPresets) {
            n.push_back(p.name);
        }
        return n;
    }();
    return names;
}

bool is_preset(std::string_view name) noexcept {
    return find_preset(name) != nullptr;
}

std::optional<DisplayEffect> resolve_effect(const EffectSpec& spec, std::string* error) {
    const auto fail = [&](std::string message) -> std::optional<DisplayEffect> {
        if (error != nullptr) {
            *error = std::move(message);
        }
        return std::nullopt;
    };
    const Preset* p = find_preset(spec.preset);
    if (p == nullptr) {
        std::string list;
        for (const std::string_view n : preset_names()) {
            list += (list.empty() ? "" : ", ");
            list += n;
        }
        return fail(std::format("unknown display effect preset '{}' (known: {})", spec.preset, list));
    }
    if (spec.strength < 0 || spec.strength > 100 || !in_percent(spec.scanlines) || !in_percent(spec.mask) ||
        !in_percent(spec.curvature) || !in_percent(spec.vignette) || !in_percent(spec.glow) ||
        !in_percent(spec.soft_edge)) {
        return fail("display effect strengths must be 0..100 percent");
    }
    if (spec.budget_ms.has_value() && (*spec.budget_ms < 0 || *spec.budget_ms > 1000)) {
        return fail("display effect budget must be 0..1000 ms");
    }
    const float master = static_cast<float>(spec.strength) / 100.0F;
    const auto part = [&](float preset_value, const std::optional<int>& override_pct) {
        return override_pct.has_value() ? static_cast<float>(*override_pct) / 100.0F : preset_value * master;
    };
    DisplayEffect e;
    e.scanlines = part(p->scanlines, spec.scanlines);
    e.mask = part(p->mask, spec.mask);
    e.curvature = part(p->curvature, spec.curvature);
    e.vignette = part(p->vignette, spec.vignette);
    e.glow = part(p->glow, spec.glow);
    e.soft_edge = part(p->soft_edge, spec.soft_edge);
    // An explicit mask or curvature wins over a cheap preset: the player asked for the second pass.
    e.cheap = p->cheap && !(spec.mask.value_or(0) > 0) && !(spec.curvature.value_or(0) > 0);
    if (spec.budget_ms.has_value()) {
        e.budget_ms = static_cast<float>(*spec.budget_ms);
    }
    return e;
}

DisplayEffect effect_for_density(const DisplayEffect& effect, float density) noexcept {
    DisplayEffect e = effect;
    if (density < 3.0F) {
        e.mask = 0.0F;
    }
    if (scanlines_too_dense(density)) {
        e.scanlines = 0.0F;
    }
    // Within a hundredth of 2 the grid is a whole number of rows: the classic one-dark-row look.
    e.scan_profile = std::abs(density - 2.0F) < 0.01F ? ScanProfile::row : ScanProfile::smooth;
    return e;
}

bool scanlines_too_dense(float density) noexcept {
    return density < 1.99F;
}

float mouse_curvature(const DisplayEffect& requested, bool usable, bool degraded) noexcept {
    return (usable && !degraded && requested.enabled()) ? requested.curvature : 0.0F;
}

EffectPasses effect_passes(const DisplayEffect& effect) noexcept {
    EffectPasses p;
    p.scan = effect.scanlines > 0.0F || effect.curvature > 0.0F || effect.vignette > 0.0F || effect.soft_edge > 0.0F;
    p.mask = effect.mask > 0.0F && !effect.cheap;
    p.glow = effect.glow > 0.0F;
    // A mask or glow without anything for the first pass still needs it: it copies the canvas into the intermediate
    // target they read.
    p.scan = p.scan || p.mask || p.glow;
    return p;
}

GlowGeometry glow_geometry(int window_height, bool cheap) noexcept {
    // 1080p -> 8, 2160p -> 16: even, so the taps (2 window pixels each) tile the cell exactly.
    int d = std::clamp((std::max(window_height, 1) + 67) / 135, 4, 32) & ~1;
    int taps = d / 2;
    if (cheap) {
        d = std::min(d * 2, 64);
        taps = std::min(taps, 2);
    }
    return {d, taps};
}

Vec2 warp_forward(Vec2 c, float amount) noexcept {
    const float k = std::clamp(amount, 0.0F, 1.0F) * kMaxBarrel;
    return {c.x * (1.0F + k * c.y * c.y), c.y * (1.0F + k * c.x * c.x)};
}

Vec2 warp_inverse(Vec2 s, float amount) noexcept {
    const float k = std::clamp(amount, 0.0F, 1.0F) * kMaxBarrel;
    Vec2 c = s;
    for (int i = 0; i < 12; ++i) {
        c = {s.x / (1.0F + k * c.y * c.y), s.y / (1.0F + k * c.x * c.x)};
    }
    return c;
}

EffectWatchdog::EffectWatchdog(float budget_ms, int window, int warmup) noexcept
    : budget_(budget_ms), window_(std::max(window, 1)), warmup_(std::max(warmup, 0)) {}

void EffectWatchdog::reset(bool cheap) noexcept {
    seen_ = 0;
    counted_ = 0;
    sum_ = 0.0;
    cheap_ = cheap;
}

EffectWatchdog::Action EffectWatchdog::feed(float frame_ms) noexcept {
    if (budget_ <= 0.0F || frame_ms > 250.0F || frame_ms < 0.0F) {
        return Action::none;
    }
    if (seen_ < warmup_) {
        ++seen_;
        return Action::none;
    }
    sum_ += static_cast<double>(frame_ms);
    if (++counted_ < window_) {
        return Action::none;
    }
    last_mean_ = static_cast<float>(sum_ / counted_);
    counted_ = 0;
    sum_ = 0.0;
    if (last_mean_ <= budget_) {
        return Action::none;
    }
    return cheap_ ? Action::switch_off : Action::go_cheap;
}

}  // namespace oa4::render
