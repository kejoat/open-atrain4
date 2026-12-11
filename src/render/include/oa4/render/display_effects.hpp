#pragma once
// Optional display effects of Modern (#406, docs/design/gpu-presentation-and-shaders.md): the model behind the
// post-effect chain of the GPU renderer. Pure C++ (no SDL): preset names, parameter validation, the density rules, the
// curvature warp used by the shader *and* by the mouse mapping, and the frame-time watchdog. Everything here is
// display-only: no effect touches rules, saves or the CPU picture (screenshots, golden tests).
//
// Effects are off by default and are chosen only by start parameters and openA4.json keys, never in the options menu.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/render/geometry.hpp"

namespace oa4::render {

// How the scanlines are drawn (set by effect_for_density, not by the player).
enum class ScanProfile : std::uint8_t {
    smooth,  // sine beam per source row, filtered over the pixel footprint (any density from 2x up)
    row,     // exactly 2x: one dark window row per source row
};

// What the shaders draw. All strengths 0..1; 0 = that part is off.
struct DisplayEffect {
    float scanlines = 0.0F;  // dark gaps between the rows of the source grid
    ScanProfile scan_profile = ScanProfile::smooth;
    float mask = 0.0F;       // aperture-grille colour stripes in window pixels (second pass)
    float curvature = 0.0F;  // barrel distortion of the picture (mouse mapping follows, warp_forward)
    float vignette = 0.0F;   // darker edges
    float glow = 0.0F;       // phosphor bloom: a blurred copy of the bright parts added back (extra pass, small target)
    float soft_edge = 0.0F;  // fades the picture into the bars at its edges (part of the first pass)
    // Cheap preset: no mask and no curvature, and the glow runs on a coarser target with fewer taps; the watchdog falls
    // back to it before it switches off.
    bool cheap = false;
    // Frame-time budget in ms for the watchdog (mean interval over a window of frames); 0 = no watchdog.
    float budget_ms = 40.0F;

    [[nodiscard]] bool enabled() const noexcept {
        return scanlines > 0.0F || mask > 0.0F || curvature > 0.0F || vignette > 0.0F || glow > 0.0F ||
               soft_edge > 0.0F;
    }
    friend bool operator==(const DisplayEffect&, const DisplayEffect&) = default;
};

// How a run asks for an effect: a preset, a master strength and optional per-part overrides, all in percent. The
// same struct comes from the command line and from openA4.json.
struct EffectSpec {
    std::string preset = "off";    // see preset_names()
    bool strength_given = false;   // set by --effect-strength: wins over a mod preset's own strength (#441)
    int strength = 100;            // master value 0..100 that scales every part of the preset
    std::optional<int> scanlines;  // override of a part (0..100), applied after the master strength
    std::optional<int> mask;
    std::optional<int> curvature;
    std::optional<int> vignette;
    std::optional<int> glow;
    std::optional<int> soft_edge;
    std::optional<int> budget_ms;  // watchdog budget; 0 = off

    // True when this spec can switch an effect on (a preset other than off, or an override above 0).
    [[nodiscard]] bool requests_effect() const noexcept;
    friend bool operator==(const EffectSpec&, const EffectSpec&) = default;
};

// off, scanlines-light, scanlines, glow-cheap, glow, soft-edge, crt-cheap, crt, crt-curved.
[[nodiscard]] const std::vector<std::string_view>& preset_names();
[[nodiscard]] bool is_preset(std::string_view name) noexcept;

// The effect for `spec`; nullopt with a one-line reason in `error` for an unknown preset or an out-of-range value.
[[nodiscard]] std::optional<DisplayEffect> resolve_effect(const EffectSpec& spec, std::string* error);

// Density = window pixels per source pixel. The mask needs >= 3 for a clean structure (design 5.3) and goes below that.
// Scanlines keep their full strength from 2 up (#447): exactly 2 draws one dark row per source row, any other density
// the filtered smooth profile. Below 2 the scanlines go; only vignette and curvature remain.
[[nodiscard]] DisplayEffect effect_for_density(const DisplayEffect& effect, float density) noexcept;

// Glow target = window size / divisor and the taps per axis of its downsampling blur. The divisor follows the window
// height so the glow radius is about the same share of the picture at every resolution; the cheap preset halves the
// target again and takes at most two taps per axis (the blur is then coarser, not absent).
struct GlowGeometry {
    int divisor = 8;
    int taps = 4;  // per axis; each bilinear tap covers 2x2 window pixels
    friend bool operator==(const GlowGeometry&, const GlowGeometry&) = default;
};
[[nodiscard]] GlowGeometry glow_geometry(int window_height, bool cheap) noexcept;

// True when the density is too low for any scanline structure (below 2 window pixels per source pixel).
[[nodiscard]] bool scanlines_too_dense(float density) noexcept;

// The curvature the mouse must be mapped through. It comes from the request, not from an effect that is already
// active: with curvature as the only part the effect only starts once the mouse maps through it (#445).
[[nodiscard]] float mouse_curvature(const DisplayEffect& requested, bool usable, bool degraded) noexcept;

// The passes the effect needs: the geometry/scanline pass runs always when anything is on; the mask pass only with a
// mask (and never in the cheap preset); the glow pass (blur into a small target, added back) only with glow.
struct EffectPasses {
    bool scan = false;
    bool mask = false;
    bool glow = false;
    friend bool operator==(const EffectPasses&, const EffectPasses&) = default;
};
[[nodiscard]] EffectPasses effect_passes(const DisplayEffect& effect) noexcept;

// --- curvature -------------------------------------------------------------------------------------------------
// Coordinates are centred and normalised to -1..1 over the canvas. The shader samples the source at warp_forward(c) for
// the window position c; so a mouse position maps to its picture point with warp_forward, and a picture point is shown
// at warp_inverse. `amount` is DisplayEffect::curvature (0..1).
struct Vec2 {
    float x = 0.0F;
    float y = 0.0F;
};
inline constexpr float kMaxBarrel = 0.08F;  // k at curvature 1.0

[[nodiscard]] Vec2 warp_forward(Vec2 c, float amount) noexcept;
[[nodiscard]] Vec2 warp_inverse(Vec2 s, float amount) noexcept;  // fixed-point iteration, exact to ~1e-6 for k <= 0.08

// --- watchdog --------------------------------------------------------------------------------------------------
// Fed with the time between two presents; escalates when a window of frames is slower than the budget: first to the
// cheap preset, then off. No GPU timer needed and no CPU read-back; the cost is one subtraction per frame.
class EffectWatchdog {
public:
    enum class Action : std::uint8_t { none, go_cheap, switch_off };

    explicit EffectWatchdog(float budget_ms = 40.0F, int window = 90, int warmup = 60) noexcept;
    // Restarts the measurement (effect or size changed). `cheap` = the effect already is the cheap preset.
    void reset(bool cheap) noexcept;
    // frame_ms: time since the previous present. Intervals above 250 ms (pause, minimised, loading) are ignored.
    Action feed(float frame_ms) noexcept;
    [[nodiscard]] float last_mean_ms() const noexcept { return last_mean_; }

private:
    float budget_;
    int window_;
    int warmup_;
    int seen_ = 0;
    int counted_ = 0;
    double sum_ = 0.0;
    float last_mean_ = 0.0F;
    bool cheap_ = false;
};

}  // namespace oa4::render
