#pragma once
// The generator entry point (design 4, 5). Builds a Document through the editor's commands, runs the validator in
// game-rules strictness and returns the document; saving (Document::save) is the caller's. Stages are added by the
// steps G2..G6 inside generate(); each draws from its own sub-seed (random.hpp).

#include <memory>
#include <stdexcept>

#include "oa4/editor/document.hpp"
#include "oa4/mapgen/params.hpp"

namespace oa4::mapgen {

// Invalid parameters, a missing seed or a generator bug (the validator found an error): the message names the field
// or rule and cell.
class MapgenError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// A random seed from the operating system (for callers that got no seed from the player).
[[nodiscard]] std::uint64_t random_seed();

// Pure function of (params, tables): same release + same parameters + same seed = identical 13 files. Throws
// MapgenError (params invalid, params.seed empty, or validation errors; never returns a map with errors).
[[nodiscard]] std::unique_ptr<editor::Document> generate(const Params& params, const editor::Tables& tables);

}  // namespace oa4::mapgen
