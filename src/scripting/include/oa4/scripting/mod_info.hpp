#pragma once
// What a Lua host needs to know about one mod (design docs/design/mod-api.md sections 6.1-6.5, M8.9): id, version,
// declared API, effective settings, its own texts and its files; the per-mod random generator; the record a save
// keeps per mod (storage, generator state); and the read-only view of the models the read API reads.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "oa4/mods/manifest.hpp"
#include "oa4/scripting/sandbox.hpp"

namespace oa4::sim {
struct RuleOptions;
class RuleSet;
namespace transport {
struct Network;
}
namespace city {
struct City;
}
}  // namespace oa4::sim

namespace oa4::scripting {

using SettingValue = std::variant<bool, std::int64_t, std::string>;
// The mod's own text `key` (UTF-8, the menu language with English fallback), nullopt if it has none.
using TextLookup = std::function<std::optional<std::string>(std::string_view key)>;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ModInfo {
    std::string id{};
    std::string version = "0.0.0";
    std::optional<mods::ApiVersion> api{};                         // declared in mod.json; nullopt = this build's
    std::vector<std::pair<std::string, SettingValue>> settings{};  // effective values, in manifest order
    TextLookup text{};
    ScriptSource source{};
};

// Per-mod data a save keeps (sidecar, M8.10): the mod version that wrote it, `oa4.storage` as canonical text
// (storage.hpp), the state of the mod's random generator and its suspension (D5; a reload stays suspended).
struct ModRecord {
    std::string mod{};
    std::string version{};
    std::string storage = "{}";
    std::uint64_t rng = 0;
    std::string suspended{};     // why the mod was suspended; "" = it runs
    std::string suspended_at{};  // game date of the suspension, "YYY-MM-DD hh:00"
    int errors = 0;              // script errors counted so far (D5: a reload suspends at the same error)
    bool operator==(const ModRecord&) const = default;
};

// The models the read API reads besides GameState (all optional: functions that need a missing one return empty
// lists or raise an error, see the reference).
struct WorldView {
    const sim::transport::Network* net = nullptr;
    const sim::city::City* city = nullptr;
    const sim::RuleOptions* options = nullptr;  // nullptr = vanilla options
    const sim::RuleSet* rules = nullptr;        // oa4.rules.get
};

// A message box text of a mod, resolved and formatted, for the UI.
struct UiMessage {
    std::string mod{};
    std::string key{};
    std::string text{};
    bool operator==(const UiMessage&) const = default;
};
// NOLINTEND(readability-redundant-member-init)

// ModInfo from a validated manifest: settings at their defaults, then `overrides` (by id; a value of the wrong type
// or outside the setting's range is ignored with a WARN).
[[nodiscard]] ModInfo make_mod_info(const mods::ModManifest& manifest, ScriptSource source, TextLookup text,
                                    const std::vector<std::pair<std::string, SettingValue>>& overrides = {});

// The per-mod generator (design 6.3): splitmix64, seeded from the game seed and the mod id, separate from the
// game's generator; its state is one integer that the save keeps.
class ModRng {
public:
    explicit ModRng(std::uint64_t state = 0) noexcept : state_(state) {}
    [[nodiscard]] static std::uint64_t seed_for(std::uint64_t game_seed, std::string_view mod_id) noexcept;
    std::uint64_t next() noexcept;
    // Uniform in [lo, hi] (lo <= hi), without modulo bias.
    std::int64_t range(std::int64_t lo, std::int64_t hi) noexcept;
    [[nodiscard]] std::uint64_t state() const noexcept { return state_; }
    void set_state(std::uint64_t state) noexcept { state_ = state; }

private:
    std::uint64_t state_;
};

// Longest text a mod can put into a window (message, dialog, Extras label): the original's boxes show far less, and
// without a cap "%1%1%1..." with a long argument would build gigabytes outside the Lua memory cap (M8.13).
inline constexpr std::size_t kMaxTextBytes = 4096;

// Replaces %1..%9 (%% = %) in `text` by args[0..8] (missing ones by ""); everything else is copied. The result is cut
// after kMaxTextBytes.
[[nodiscard]] std::string format_text(std::string_view text, const std::vector<std::string>& args);

}  // namespace oa4::scripting
