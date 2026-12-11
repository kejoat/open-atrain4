#include "oa4/app/mod_effect.hpp"

#include <format>

#include "oa4/core/log.hpp"
#include "oa4/mods/display_preset.hpp"
#include "oa4/mods/mod_setup.hpp"

namespace oa4::app {

std::optional<render::EffectSpec> apply_mod_preset(const render::EffectSpec& spec, const mods::LoadedMods* mods,
                                                   std::string* error) {
    if (!mods::looks_like_preset_ref(spec.preset)) {
        return spec;
    }
    const auto fail = [&](std::string message) -> std::optional<render::EffectSpec> {
        if (error != nullptr) {
            *error = std::move(message);
        }
        return std::nullopt;
    };
    const auto ref = mods::parse_preset_ref(spec.preset);
    if (!ref) {
        return fail(std::format("'{}' is not a mod preset (expected <mod>:<preset>, e.g. my_mod:soft)",
                                log::untrusted(spec.preset, 80)));
    }
    const mods::LoadedMod* found = nullptr;
    if (mods != nullptr) {
        for (const mods::LoadedMod& m : mods->resolution().load_order) {
            if (m.id == ref->mod) {
                found = &m;
            }
        }
    }
    if (found == nullptr) {
        return fail(std::format("mod '{}' is not installed or not enabled", ref->mod));
    }
    const mods::LoadedDisplayPreset loaded =
        mods::load_display_preset(*found->package, ref->preset, render::preset_names());
    if (!loaded.preset) {
        return fail(std::format("mod '{}': {}", ref->mod, loaded.error));
    }
    const mods::DisplayPreset& p = *loaded.preset;
    render::EffectSpec out = spec;
    out.preset = p.effect;
    out.strength = spec.strength_given ? spec.strength : p.strength.value_or(spec.strength);
    const auto part = [](const std::optional<int>& given, const std::optional<int>& from_preset) {
        return given.has_value() ? given : from_preset;
    };
    out.scanlines = part(spec.scanlines, p.scanlines);
    out.mask = part(spec.mask, p.mask);
    out.curvature = part(spec.curvature, p.curvature);
    out.vignette = part(spec.vignette, p.vignette);
    OA4_LOG_INFO("app", "display effect: preset '{}' of mod '{}' (effect {}, strength {})", ref->preset, ref->mod,
                 out.preset, out.strength);
    return out;
}

}  // namespace oa4::app
