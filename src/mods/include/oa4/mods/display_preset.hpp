#pragma once
// Display-effect presets from mods (#441, docs/design/gpu-presentation-and-shaders.md 5.4,
// docs/modding/display-presets.md): a JSON file `assets/display/presets/<id>.json` that names one of OpenA4's own
// effects and sets its parameters. No shader code: the preset only picks values for passes the game already has, so it
// cannot touch rules, saves or determinism (display-only content like HD art). The file is validated strictly (unknown
// keys, wrong types and values outside 0..100 are errors); the game and `mod check` use the same parser.
//
// Selection is by start parameter or config only: `--shader <mod>:<preset>` (design 12.1, no menu entry).
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/mods/manifest.hpp"
#include "oa4/mods/package.hpp"

namespace oa4::mods {

inline constexpr std::string_view kDisplayPresetDir = "assets/display/presets/";

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct DisplayPreset {
    std::string id{};                // file name without ".json"
    std::string effect{};            // one of the built-in effects (the `known_effects` the caller passed)
    LocalizedText name{};            // optional display name
    std::optional<int> strength{};   // master strength 0..100
    std::optional<int> scanlines{};  // overrides of single parts, 0..100
    std::optional<int> mask{};
    std::optional<int> curvature{};
    std::optional<int> vignette{};
};

struct DisplayPresetProblem {
    std::string pointer{};  // RFC 6901 into the file, "" = the file
    std::string message{};
};

struct DisplayPresetResult {
    std::optional<DisplayPreset> preset{};  // set exactly when problems is empty
    std::vector<DisplayPresetProblem> problems{};
};
// NOLINTEND(readability-redundant-member-init)

// A preset id (and the part after the colon of `--shader mod:preset`): 1 to 32 characters a-z, 0-9, '_' and '-',
// starting with a letter or digit.
[[nodiscard]] bool is_valid_preset_id(std::string_view id) noexcept;

// Parses and validates one preset file. `known_effects` are the names of the built-in effects.
[[nodiscard]] DisplayPresetResult parse_display_preset(std::string_view id, std::string_view json_text,
                                                       std::span<const std::string_view> known_effects);

// Every file below assets/display/presets/ of the package checked: the path (only <id>.json), size and content.
// One error per problem; empty when the package has no presets or all of them pass.
[[nodiscard]] std::vector<PackageError> check_display_presets(const Package& package,
                                                              std::span<const std::string_view> known_effects,
                                                              const PackageLimits& limits = {});

// The ids of the presets a package carries (valid file names only, sorted); no content check.
[[nodiscard]] std::vector<std::string> list_display_presets(const Package& package);

// Reads and validates one preset of a package. Returns the problems as a one-line text on failure (also when the
// package has no such preset).
struct LoadedDisplayPreset {
    std::optional<DisplayPreset> preset{};
    std::string error{};
};
[[nodiscard]] LoadedDisplayPreset load_display_preset(const Package& package, std::string_view id,
                                                      std::span<const std::string_view> known_effects,
                                                      const PackageLimits& limits = {});

// "<mod>:<preset>" split at the colon; nullopt when the text has no colon or either part is not a valid id.
struct PresetRef {
    std::string mod{};
    std::string preset{};
};
[[nodiscard]] std::optional<PresetRef> parse_preset_ref(std::string_view text);
[[nodiscard]] bool looks_like_preset_ref(std::string_view text) noexcept;  // contains ':'

}  // namespace oa4::mods
