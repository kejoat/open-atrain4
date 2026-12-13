#include "oa4/mapgen/generator.hpp"

#include <format>
#include <random>
#include <string>

#include "oa4/core/log.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/mapgen/heightfield.hpp"
#include "oa4/mapgen/network.hpp"
#include "oa4/mapgen/random.hpp"
#include "oa4/mapgen/scenario.hpp"
#include "oa4/mapgen/towns.hpp"
#include "oa4/mapgen/vegetation.hpp"

namespace oa4::mapgen {

std::uint64_t random_seed() {
    std::random_device rd;
    return (static_cast<std::uint64_t>(rd()) << 32) ^ rd();
}

std::unique_ptr<editor::Document> generate(const Params& params, const editor::Tables& tables) {
    OA4_LOG_SCOPE("mapgen::generate", "version={} region={} slot={}", params.version, to_string(params.region),
                  params.slot);
    if (const auto errors = validate(params); !errors.empty()) {
        OA4_LOG_ERROR("mapgen", "invalid parameters: {}", errors.front());
        throw MapgenError(std::format("invalid parameters: {}", errors.front()));
    }
    if (!params.seed) {
        throw MapgenError("seed: not set (the caller draws one with random_seed() and shows it)");
    }
    const std::uint64_t seed = *params.seed;
    OA4_LOG_INFO("mapgen", "generating: seed {} (blank sub-seed {})", seed, sub_seed(seed, Stage::blank));

    // Stage 1: the blank document (flat ground, no original bytes). Later stages each draw from
    // Rng rng(sub_seed(seed, Stage::x)) and change the document only through Document::execute.
    auto doc = editor::Document::create_blank(tables, params.slot,
                                              // The name is typed as UTF-8; the game's font has capitals only, so it is
                                              // stored in the game's text codes (#433).
                                              formats::utf8_to_game_text(effective_name(params)));
    if (!doc->mark_generated()) {
        throw MapgenError("generator bug: the blank document refused provenance 'generated'");
    }

    // Stages 2 and 3: heightfield, sea, lakes and rivers (the empty map: terrain and water only). The options for
    // vegetation, towns and the network (G3..G5) add their stages after this one; with all of them off this is the map.
    const Heightfield field = make_heightfield(params, seed);
    apply_heightfield(*doc, field);

    // Stage 4: forests with growth stages and fields on flat land (the check box "vegetation").
    if (params.opt_vegetation) {
        apply_vegetation(*doc, params, seed, field.cities);
    }

    // Stage 5: towns and villages on flat land near water, with a few groves around them (the check box "towns").
    TownReport towns;
    if (params.opt_towns) {
        towns = apply_towns(*doc, params, seed, field.cities);
    }

    // Stage 6: the towns joined by road and a starting rail line with the first stations, built with the game's own
    // tools (the check box "transport network"). Needs towns; without them there is nothing to connect.
    if (params.opt_network) {
        if (towns.towns.empty()) {
            OA4_LOG_INFO("mapgen", "network: no towns on the map (towns option off or no site), nothing to connect");
        } else {
            apply_network(*doc, params, seed, towns.towns);
        }
    }

    // Stage 8: the start camera on a town (else on land) and the remake-only start cash and date. The name and the
    // slot (scenario profile) came with the blank document; the seed is stored with the parameters below.
    apply_scenario(*doc, params, towns.towns);

    // The parameters go into OPENA4.JSON (map.generator) so the map can be regenerated.
    save::Json info = doc->map_info().is_object() ? doc->map_info() : save::Json::object();
    save::Json generator = save::Json::object();
    generator.set("version", save::Json::number(params.version));
    generator.set("parameters", to_json(params));
    info.set("generator", std::move(generator));
    doc->set_map_info(std::move(info));

    // Final stage: an error from the validator is a generator bug, the map is never emitted.
    for (const editor::Finding& f : editor::validate(*doc)) {
        if (f.severity == editor::Severity::error) {
            OA4_LOG_ERROR("mapgen", "validator: {} at ({}, {}): {}", f.rule, f.x, f.y, f.message);
            throw MapgenError(std::format("generator bug: {} at ({}, {}): {}", f.rule, f.x, f.y, f.message));
        }
        OA4_LOG_WARN("mapgen", "validator: {} at ({}, {}): {}", f.rule, f.x, f.y, f.message);
    }
    OA4_LOG_INFO("mapgen", "map '{}' ready: hash {}", doc->display_name(), doc->state_hash());
    return doc;
}

}  // namespace oa4::mapgen
