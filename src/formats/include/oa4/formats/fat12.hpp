#pragma once
// Read-only FAT12 file system on a raw floppy disk image (.ima/.img/.vfd, 720 KB / 1.44 MB and the other DOS
// floppy sizes). Short 8.3 names only (long-name entries are skipped); no write support.

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "oa4/formats/byte_source.hpp"

namespace oa4::formats {

struct FatFile {
    std::string path;  // '/'-separated 8.3 names as stored (upper case), e.g. "MAP01/AV.DAT"
    std::uint32_t size = 0;
    std::uint16_t first_cluster = 0;
};

class Fat12 {
public:
    // Validates the boot sector (BPB) and the FAT, then lists all files of all directories. Throws FormatError
    // naming the image and the field for a damaged or unsupported image (not FAT12, wrong size, loops ...).
    static Fat12 open(std::shared_ptr<const ByteSource> image);

    [[nodiscard]] const std::string& name() const noexcept { return image_->name(); }
    // Volume label from the root directory (preferred) or the boot sector; trimmed, may be empty.
    [[nodiscard]] const std::string& volume_label() const noexcept { return label_; }
    // All regular files (recursive), in directory order.
    [[nodiscard]] const std::vector<FatFile>& files() const noexcept { return files_; }

    // Fills `out` with the bytes at [offset, offset + out.size()) of the file. Throws if the range lies outside the
    // file or the cluster chain is damaged.
    void read_file_range(const FatFile& file, std::uint64_t offset, std::span<std::uint8_t> out) const;

private:
    Fat12() = default;
    [[nodiscard]] std::vector<std::uint16_t> chain(std::uint16_t first, const std::string& what) const;
    [[nodiscard]] std::vector<std::uint8_t> read_chain(const std::vector<std::uint16_t>& clusters,
                                                       std::uint64_t limit) const;
    void list_dir(const std::vector<std::uint8_t>& data, const std::string& prefix, int depth, bool root);

    std::shared_ptr<const ByteSource> image_;
    std::vector<std::uint16_t> fat_;  // decoded entries, index = cluster number
    std::uint32_t bytes_per_sector_ = 0;
    std::uint32_t cluster_bytes_ = 0;
    std::uint32_t root_start_ = 0;  // byte offset
    std::uint32_t root_bytes_ = 0;
    std::uint32_t data_start_ = 0;  // byte offset of cluster 2
    std::uint32_t cluster_count_ = 0;
    std::string label_;
    std::vector<FatFile> files_;
};

}  // namespace oa4::formats
