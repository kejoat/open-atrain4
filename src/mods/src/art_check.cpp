#include "oa4/mods/art_check.hpp"

#include <exception>
#include <format>

#include "oa4/content/png_decode.hpp"
#include "oa4/content/replacements.hpp"
#include "oa4/content/vfs.hpp"

namespace oa4::mods {

std::vector<PackageError> check_hd_art(const Package& package, const PackageLimits& limits) {
    std::vector<PackageError> out;
    for (const PackageFile& f : package.files) {
        if (!content::vfs_key(f.path).starts_with("HD/")) {
            continue;
        }
        const auto parsed = content::parse_hd_art_path(f.path);
        if (!parsed) {
            out.push_back({.file = f.path,
                           .message = "not an HD art path (expected hd/2x|3x|4x/pictures/<FILE>.png or "
                                      "hd/2x|3x|4x/sprites/T01..T08.X32/<0..63>.png)"});
            continue;
        }
        std::vector<std::uint8_t> bytes;
        if (const auto error = read_package_file(package, f.path, bytes, limits)) {
            out.push_back({.file = f.path, .message = *error});
            continue;
        }
        try {
            const content::DecodedPng png =
                content::decode_png(bytes, "PNG", {.max_pixels = content::hd_art_pixel_budget(parsed->scale)});
            const bool sprite = parsed->kind == content::HdArtPath::Kind::sprite;
            if (const auto problem = content::check_hd_png(png, parsed->scale, sprite)) {
                out.push_back({.file = f.path, .message = *problem});
            }
        } catch (const std::exception& e) {
            out.push_back({.file = f.path, .message = e.what()});
        }
    }
    return out;
}

}  // namespace oa4::mods
