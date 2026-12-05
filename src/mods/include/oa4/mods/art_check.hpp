#pragma once
// Checks of a package's HD art (D6 (b), docs/design/hd-art.md) that need no game data, for `openA4-cli mod validate`:
// every file below hd/ must be an HD art path (hd/2x|3x|4x/pictures/<FILE>.png, hd/<k>x/sprites/T01..T08.X32/
// <0..63>.png) and a PNG the game can use at that scale (colour type, alpha, size a multiple of the scale). The size
// against the original and the palette are checked when the game loads the art (they need the player's data).
#include <vector>

#include "oa4/mods/package.hpp"

namespace oa4::mods {

// One error per bad file; empty when the package has no HD art or all of it passes. `package` must be readable
// (read_package without I/O errors); a file that cannot be read is an error too.
[[nodiscard]] std::vector<PackageError> check_hd_art(const Package& package, const PackageLimits& limits = {});

}  // namespace oa4::mods
