#pragma once
// OPENA4.JSON: data the original's files have no place for (ADR 0006). The original never reads it. Unknown keys of
// newer releases are kept and written back unchanged, so an older release cannot destroy them.
//
// Version 2 (M8.10, design docs/design/mod-api.md 9.1) adds per-mod records (id, version, package hash, API,
// settings, storage, generator state, suspension), the events waiting for the next flush and the "remake_only"
// marker. Version 1 is migrated when read: its "mods" array was a placeholder, so only entries that are already
// version-2 records (objects with an "id") are kept.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/save/json.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/mod_hooks.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::save {

inline constexpr std::uint32_t kSidecarVersion = 2;  // bump with a migration step when the layout changes
inline constexpr std::string_view kSidecarFileName = "OPENA4.JSON";
// Larger sidecars are not read (a save is untrusted input; the real ones are a few KiB plus mod storage).
inline constexpr std::uintmax_t kMaxSidecarBytes = std::uintmax_t{64} * 1024 * 1024;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
// One game-affecting mod of the game (D3 (c): rules, maps, sim scripts and their settings are fixed per game).
struct SidecarMod {
    std::string id{};
    std::string version{};
    std::string package{};           // "sha256:" + package hash (mods/package.hpp), "" = not known
    std::string api{};               // declared API "MAJOR.REVISION", "" = none declared
    bool remake_only = false;        // mod.json "remake_only": the save is not meant for the original
    Json settings = Json::object();  // effective setting values by id (boolean, integer or string)
    std::string storage = "{}";      // oa4.storage as canonical text (scripting/storage.hpp), kept as a JSON string
    std::uint64_t rng = 0;           // state of the mod's generator; written as 16 hex digits
    std::string suspended{};         // why the mod was suspended (D5); "" = it runs
    std::string suspended_at{};      // game date of the suspension
    int errors = 0;                  // script errors counted so far (D5); written only when > 0
    Json unknown = Json::object();   // keys of newer releases, written back unchanged

    [[nodiscard]] Json to_json() const;
    // Reads one record; nullopt (and a message in `problem`) when it is not an object with a string "id".
    [[nodiscard]] static std::optional<SidecarMod> from_json(const Json& json, std::string* problem = nullptr);
    bool operator==(const SidecarMod&) const = default;
};
// NOLINTEND(readability-redundant-member-init)

struct Sidecar {
    std::uint32_t version = kSidecarVersion;       // save-format version (older files are migrated when read)
    std::uint32_t read_version = kSidecarVersion;  // the version the file had ("version" of the text)
    std::string release;                           // release of the remake that wrote it ("" = unknown)
    bool vanilla = true;                           // false: options or mods are active
    bool remake_only = false;                      // a remake_only mod or a remake extra ("remake_extras"); load list
    Json options = Json::object();                 // active rule options by id (options_to_json)
    std::string rules_hash;        // effective rules hash of the game (sim/rule_set.hpp; "" = not recorded)
    std::vector<SidecarMod> mods;  // game-affecting mods in load order, then the kept records of missing mods
    std::vector<sim::HookEvent> pending_events;  // mod hook events waiting for the next flush (execute_now)
    Json unknown = Json::object();               // top-level keys this release does not know, in source order
    std::vector<std::string> problems;           // what reading skipped (bad mod records, unknown hooks); also logged

    // True when the file was written by a newer sidecar version (the caller warns, loading continues).
    [[nodiscard]] bool newer_than_supported() const noexcept { return read_version > kSidecarVersion; }
    [[nodiscard]] const SidecarMod* find_mod(std::string_view id) const noexcept;

    // Throws formats::FormatError for malformed JSON or a top level that is not an object.
    [[nodiscard]] static Sidecar from_json_text(std::string_view text);
    [[nodiscard]] std::string to_json_text() const;
};

// Load-time comparison of the game's mods with the installed ones (design 9.1): the data of the dialog.
enum class ModChange : std::uint8_t {
    missing,  // recorded in the save, not installed (or not loadable): its record is kept unchanged
    version,  // installed in another version (game.migrate runs)
    package,  // same version, other package hash (the files changed)
};
[[nodiscard]] std::string_view to_string(ModChange change) noexcept;

// NOLINTBEGIN(readability-redundant-member-init)
struct ModDifference {
    ModChange change = ModChange::missing;
    std::string id{};
    std::string saved{};      // version or package hash in the save
    std::string installed{};  // the installed one ("" when missing)
    // "monthly_subsidy: other version (saved 1.0.0, installed 1.1.0)"
    [[nodiscard]] std::string to_string() const;
};

struct ModComparison {
    std::vector<ModDifference> differences{};  // in the save's order
    std::vector<std::string> not_in_save{};    // installed game-affecting mods the game does not use (D3 (c))
    [[nodiscard]] bool empty() const noexcept { return differences.empty(); }
};
// NOLINTEND(readability-redundant-member-init)

// Compares the save's records with the installed game-affecting mods (only id, version and package are read).
[[nodiscard]] ModComparison compare_mods(std::span<const SidecarMod> saved, std::span<const SidecarMod> installed);

// The "options" object: every switch that is on as "<id>": true, each parameter of such a switch as "<id>": number
// (sim::active_options order). Vanilla = {}.
[[nodiscard]] Json options_to_json(const sim::RuleOptions& options);
// Reads an "options" object. Switches that are false are ignored; unknown ids, wrong value kinds and numbers out of
// range are skipped with a message in `problems` (and a warning in the log). The version-1 names "bank_always_open"
// and "no_tax" of release 0.x are read as tweak.bank_always_open / tweak.no_tax.
[[nodiscard]] sim::RuleOptions options_from_json(const Json& json, std::vector<std::string>* problems = nullptr);

// True when an "options" object has the retired switch tweak.higher_cash_cap (issue #213) on. options_from_json
// ignores that key; the loader turns on tweak.cash_64bit instead when the saved money exceeds the original cap.
[[nodiscard]] bool options_had_retired_cash_cap(const Json& json);

// 64-bit money (tweak.cash_64bit, issue #152, saves.md 14): the values that hold cash (cash, min_cash, cash_hist,
// aktiva, capital, profit) may leave the i32 range of their AV.DAT fields. AV.DAT keeps them clamped to the i32 range
// (0x7FFFFFFF at most), the sidecar's top-level object "money64" in full. SaveSet writes and applies it.
inline constexpr std::string_view kMoney64Key = "money64";
// The "money64" object of state, or a null Json when every value fits its AV field (then no object is written).
[[nodiscard]] Json money64_to_json(const sim::GameState& state);
// Applies a "money64" object to a state decoded from AV.DAT. A value is taken only where AV.DAT holds its clamp: a
// field the original game (or a tool) changed since keeps the AV value. Values are bounded (cash and min_cash to
// +-kCashMax64, the others to twice that), wrong kinds are skipped with a message in problems. Returns the number
// of values taken.
std::size_t apply_money64(const Json& json, sim::GameState& state, std::vector<std::string>* problems = nullptr);

// Per-stop freight settings (tweak.freight_stop_control, issue #200, saves.md 14a): the original's files have no place
// for them, the sidecar's top-level object "freight_stops" keeps the non-default ones: "stops" = [[train slot, AS
// record, blocked bits (1 no load, 2 no unload)], ...] and "origins" = [[train slot, x, y], ...] (where the present
// load was picked up). SaveSet writes and applies it with the transport records.
inline constexpr std::string_view kFreightStopsKey = "freight_stops";
// The "freight_stops" object, or a null Json when every train has the automatic rule and no pick-up place.
[[nodiscard]] Json freight_stops_to_json(const sim::transport::FreightStops& freight);
// Replaces `freight` by a "freight_stops" object. Entries out of range or of the wrong kind are skipped with a message
// in problems. Returns the number of entries taken.
std::size_t apply_freight_stops(const Json& json, sim::transport::FreightStops& freight,
                                std::vector<std::string>* problems = nullptr);

// Count limits lifted by the rules (tweak.more_ports / more_airports, issue #363, saves.md 14d): AV.DAT holds the
// original's five ship records and two plane records; the sidecar's top-level object "count_limits" holds the rest:
// "ships" = [[active, dock x, dock y, dir, entry x, entry y, course, edge x, edge y, cargo], ...] for records 5, 6,
// ..., "ship_current" = the record under way when it is 5 or more (AV.DAT then says 4), "planes" = [[24 words in AV
// order], ...] for records 2, 3, ... (two per further airport). The port count stays in AV.DAT (u16, the original
// refuses a new port at 5 or more), the airport count is 1 + the further plane pairs while AV.DAT's flag is 1.
inline constexpr std::string_view kCountLimitsKey = "count_limits";
// The "count_limits" object, or a null Json when the state fits the original's tables.
[[nodiscard]] Json count_limits_to_json(const sim::GameState& state);
// Applies a "count_limits" object to a state decoded from AV.DAT whose port count word is `av_ports` and airport flag
// `av_airport`. Stale parts are skipped: the ship records only while more than five ports are counted, the planes only
// while the airport flag is set, ship_current only while AV.DAT says 4. Wrong kinds and values outside the i16 range
// are skipped with a message in problems. Returns the number of records taken.
std::size_t apply_count_limits(const Json& json, std::uint16_t av_ports, std::uint16_t av_airport,
                               sim::GameState& state, std::vector<std::string>* problems = nullptr);

// Buses 21..30 (tweak.more_buses, issue #377, saves.md 14d): AT.DAT holds the original's slots 0..51; the sidecar's
// top-level object "extra_buses" holds the rest: "vehicles" = [[slot 52..61, [64 bytes of the AT record]], ...] for
// the bought ones, "stops" = [[SB record, slot, turn, pm, nibble], ...] and "junctions" = [[PB record, slot, field
// byte], ...] for the per-bus fields that differ from a fresh record (transport ExtraBuses).
inline constexpr std::string_view kExtraBusesKey = "extra_buses";
// The "extra_buses" object, or a null Json when no extra bus is bought and every field is fresh.
[[nodiscard]] Json extra_buses_to_json(const sim::transport::Network& net);
// Applies an "extra_buses" object to a network read from AT/SB/PB (load_records left the extra slots empty and the
// fields fresh). Entries out of range, of the wrong kind, a vehicle that is not a bus (model 43..52) and fields of a
// record that is not in use (the original may have removed it since) are skipped with a message in problems.
// Returns the number of entries taken.
std::size_t apply_extra_buses(const Json& json, sim::transport::Network& net,
                              std::vector<std::string>* problems = nullptr);

}  // namespace oa4::save
