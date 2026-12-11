#pragma once
// A display-effect preset from a mod (#441): `--shader <mod>:<preset>` (or "display_effect": "<mod>:<preset>" in
// openA4.json) names a file assets/display/presets/<preset>.json of an enabled mod. The preset only picks values for
// OpenA4's own effects, so the result is an ordinary EffectSpec.
#include <optional>
#include <string>

#include "oa4/render/display_effects.hpp"

namespace oa4::mods {
class LoadedMods;
}

namespace oa4::app {

// `spec` unchanged when its preset is a built-in name. For "<mod>:<preset>" the mod must be loaded (installed and
// enabled) and the file valid; the preset's effect, strength and parts replace the spec's, except that parts given
// explicitly in `spec` (--scanlines ... or the display_* keys) win over the preset's. nullopt with a one-line reason
// in `error` otherwise. `mods` may be null (no mods loaded).
[[nodiscard]] std::optional<render::EffectSpec> apply_mod_preset(const render::EffectSpec& spec,
                                                                 const mods::LoadedMods* mods, std::string* error);

}  // namespace oa4::app
