#pragma once
// PAK archives of the floppy installers (docs/spec/formats/pak.md): a table of entry offsets, then per entry a small
// header (sizes, method, 8.3 name) and the data, stored or compressed with PKWARE "implode" (the method of PKZIP
// 1.x, three or two Shannon-Fano trees, 4 or 8 KiB window). A PAK larger than a disk is split into parts of the same
// name on consecutive disks; the parts concatenated in disk order are the archive.

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace oa4::formats {

struct PakEntry {
    std::string name;               // 8.3 name as stored (upper case), e.g. "_.EXE"
    std::uint32_t offset = 0;       // archive offset of the entry header
    std::uint32_t data_offset = 0;  // archive offset of the stored / compressed bytes
    std::uint32_t packed_size = 0;  // bytes at data_offset
    std::uint32_t size = 0;         // unpacked size
    std::uint16_t method = 0;       // 0 stored, 1 imploded
    bool large_window = false;      // implode: 8 KiB window (7 low distance bits), else 4 KiB (6)
    bool literal_tree = false;      // implode: literals coded with a third tree (minimum match 3, else 2)
};

class Pak {
public:
    // Parses the entry table of a whole archive (all parts concatenated). `name` names it in messages. Throws
    // FormatError naming the archive, the entry and the field for a damaged or unsupported archive.
    static Pak parse(std::vector<std::uint8_t> bytes, std::string name);

    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] const std::vector<PakEntry>& entries() const noexcept { return entries_; }
    // The unpacked bytes of an entry. Throws FormatError for corrupt data.
    [[nodiscard]] std::vector<std::uint8_t> extract(const PakEntry& entry) const;

private:
    Pak() = default;
    std::string name_;
    std::vector<std::uint8_t> bytes_;
    std::vector<PakEntry> entries_;
};

// PKWARE implode decoder (PKZIP method 6): `out_size` bytes from `in`, which starts with the tree descriptions.
// `what` names the data in messages. Throws FormatError for a bad tree, a bad code or data that ends early.
[[nodiscard]] std::vector<std::uint8_t> explode(std::span<const std::uint8_t> in, std::size_t out_size,
                                                bool large_window, bool literal_tree, const std::string& what);

}  // namespace oa4::formats
