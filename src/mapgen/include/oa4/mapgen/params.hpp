#pragma once
// Parameters of the random map generator (design 3): one struct, stored as JSON, also written into OPENA4.JSON of
// the result so the map can be regenerated. `version` is the generator version: a change that alters the output
// bumps kGeneratorVersion; seeds are reproducible only within one release (owner decision 1).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/save/json.hpp"

namespace oa4::mapgen {

inline constexpr unsigned kGeneratorVersion = 15;  // 2: heightfield, water, rivers (#410); 3: smoother hills; 4:
                                                   // vegetation (#411); 5: towns (#412); 6: transport network (#413);
                                                   // 7: scenario (#414); 8: terrain character (#426); 9: network across
                                                   // forest, water (#430); 10: cities, parks, protected towers (#429);
                                                   // 11: rail bridges, levelled gentle slopes (#451); 12: rail stations
                                                   // laid out first, the line runs between their track rows (#456); 13:
                                                   // city plateau, round iso cities, street grid, city_size (#449,
                                                   // #464); 14: no two bridge decks in one cell, hub fallback (#459);
                                                   // 15: smooth hill ramps, lakes off the valley river (#435)

enum class Region : std::uint8_t { island, coast, inland, archipelago, river_valley };
enum class Hills : std::uint8_t { flat, gentle, medium, steep };
enum class TownSize : std::uint8_t { small, mixed, large };
enum class CitySize : std::uint8_t { small, medium, large };  // the main city's area (#449)
enum class Difficulty : std::uint8_t { easy, normal, hard };

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Params {
    unsigned version = kGeneratorVersion;
    std::optional<std::uint64_t> seed{};  // empty = the caller draws one (CLI, dialog) and shows it
    Region region = Region::coast;
    unsigned extent = 100;      // percent of the 128 x 128 grid, 50..100
    unsigned water_share = 25;  // percent of cells under water, 0..70
    Hills hills = Hills::medium;
    unsigned rivers = 2;         // 0..6
    unsigned forest_share = 10;  // percent of land, 0..40
    unsigned towns = 6;          // 2..16
    TownSize town_size = TownSize::mixed;
    CitySize city_size = CitySize::medium;  // absent in older parameter files = medium (output unchanged)
    bool opt_towns = true;
    bool opt_vegetation = true;
    bool opt_network = false;
    Difficulty difficulty = Difficulty::normal;
    unsigned slot = 10;  // scenario slot 1..10
    std::string name{};  // empty = "RANDOM <seed>" (at most 16 characters)
};
// NOLINTEND(readability-redundant-member-init)

[[nodiscard]] std::string_view to_string(Region v) noexcept;
[[nodiscard]] std::string_view to_string(Hills v) noexcept;
[[nodiscard]] std::string_view to_string(TownSize v) noexcept;
[[nodiscard]] std::string_view to_string(CitySize v) noexcept;
[[nodiscard]] std::string_view to_string(Difficulty v) noexcept;

// Every problem of `p` as "field: what is wrong (allowed range)"; empty when valid. Reports all, not just the first.
[[nodiscard]] std::vector<std::string> validate(const Params& p);

// The map name to use: p.name, or "RANDOM <seed>" cut to 16 characters.
[[nodiscard]] std::string effective_name(const Params& p);

// JSON object with every field (the seed as a decimal string: JSON numbers are not safe above 2^53).
[[nodiscard]] save::Json to_json(const Params& p);

struct ParseResult {
    Params params{};
    std::vector<std::string> errors{};  // unknown keys, wrong types, unknown enum names, range errors, wrong version
    [[nodiscard]] bool ok() const noexcept { return errors.empty(); }
};
// Missing keys keep their defaults. Unknown keys are errors (a typo must not silently change the map). The result is
// also validate()d.
[[nodiscard]] ParseResult from_json(const save::Json& j);
// Parses JSON text first; a syntax error becomes one entry of `errors`.
[[nodiscard]] ParseResult from_json_text(std::string_view text);

}  // namespace oa4::mapgen
