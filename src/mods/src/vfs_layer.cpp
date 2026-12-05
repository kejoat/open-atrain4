#include "oa4/mods/vfs_layer.hpp"

#include <format>
#include <utility>

#include "oa4/core/log.hpp"

namespace oa4::mods {

PackageLayer::PackageLayer(Package package)
    : package_(std::move(package)),
      id_(package_.manifest ? package_.manifest->id : std::string{"?"}),
      label_(package_.label()) {
    files_.reserve(package_.files.size());
    for (const PackageFile& f : package_.files) {
        files_.push_back(f.path);
    }
}

std::optional<std::string> PackageLayer::read(std::string_view path, std::vector<std::uint8_t>& out) const {
    return read_package_file(package_, path, out);
}

void mount_mods(content::Vfs& vfs, const Resolution& resolution, std::uint8_t classes) {
    for (const LoadedMod& m : resolution.load_order) {
        if (m.package == nullptr || !m.package->ok()) {
            OA4_LOG_WARN("mods", "mod '{}' has no usable package; not mounted", m.id);
            continue;
        }
        vfs.mount(std::make_shared<PackageLayer>(*m.package), classes);
    }
}

}  // namespace oa4::mods
