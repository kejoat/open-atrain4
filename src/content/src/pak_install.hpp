#pragma once
// The installed view of a floppy installer set (docs/spec/formats/pak.md): disks with UNPAK.EXE and *.PAK archives
// appear as the folder the original installer (DINSTALL + PAKINST.BAT) leaves on the hard disk, so identification and
// import work on them exactly as on an installed game folder. Internal to the content module.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "oa4/content/source.hpp"

namespace oa4::content::detail {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct DiskFile {
    std::string path{};  // normalized, relative to the disk root
    std::uint64_t size = 0;
    std::function<void(const ChunkSink&)> read{};
};
// NOLINTEND(readability-redundant-member-init)
using Disk = std::vector<DiskFile>;

// True if the disks (in disk order) hold an installer set: UNPAK.EXE and at least one *.PAK.
[[nodiscard]] bool is_pak_installer(const std::vector<Disk>& disks);

// The installed view over the disks: the unpacked archives (MAP<n>.PAK into MAP0<n>/, the others into the root,
// TOTO*.VO joined into FINFO15.VOC like PAKINST.BAT) plus the disks' other files (first disk wins for a name that is on
// several). An archive split over several disks is joined in disk order. Reads every archive into memory (a few MB)
// and checks its table; throws ContentError naming the archive and the reason.
[[nodiscard]] std::unique_ptr<Source> make_pak_install_source(std::string name, std::string type,
                                                              const std::vector<Disk>& disks);

}  // namespace oa4::content::detail
