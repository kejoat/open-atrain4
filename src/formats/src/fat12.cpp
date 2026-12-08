#include "oa4/formats/fat12.hpp"

#include <algorithm>

#include "bytes.hpp"
#include "detail.hpp"

namespace oa4::formats {

namespace {

constexpr int kMaxDepth = 16;
constexpr std::uint32_t kMaxDirBytes = 1U << 20;  // a floppy directory never gets near this
constexpr std::uint16_t kEndOfChain = 0xFF8;
constexpr std::uint16_t kBadCluster = 0xFF7;

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) {
        s.pop_back();
    }
    return s;
}

bool power_of_two(std::uint32_t v) {
    return v != 0 && (v & (v - 1)) == 0;
}

}  // namespace

Fat12 Fat12::open(std::shared_ptr<const ByteSource> image) {
    using detail::fail;
    using detail::le16;
    const std::string& name = image->name();
    if (image->size() < 512) {
        fail(name, ": too small for a floppy disk image (", image->size(), " bytes)");
    }
    const std::vector<std::uint8_t> boot = image->read_vector(0, 512);
    const std::span<const std::uint8_t> b(boot);

    Fat12 fs;
    fs.image_ = image;
    const std::uint32_t bps = le16(b, 11);
    const std::uint32_t spc = b[13];
    const std::uint32_t reserved = le16(b, 14);
    const std::uint32_t fats = b[16];
    const std::uint32_t root_entries = le16(b, 17);
    std::uint32_t total = le16(b, 19);
    if (total == 0) {
        total = static_cast<std::uint32_t>(b[32]) | (static_cast<std::uint32_t>(b[33]) << 8U) |
                (static_cast<std::uint32_t>(b[34]) << 16U) | (static_cast<std::uint32_t>(b[35]) << 24U);
    }
    const std::uint32_t media = b[21];
    const std::uint32_t fat_sectors = le16(b, 22);
    if (bps < 128 || bps > 4096 || !power_of_two(bps)) {
        fail(name, ": not a FAT floppy image: bytes per sector is ", bps, " (boot sector offset 11)");
    }
    if (!power_of_two(spc) || spc > 128) {
        fail(name, ": not a FAT floppy image: sectors per cluster is ", spc, " (boot sector offset 13)");
    }
    if (reserved == 0 || fats == 0 || fats > 4 || fat_sectors == 0 || root_entries == 0) {
        fail(name, ": not a FAT12 image: reserved=", reserved, " FATs=", fats, " FAT sectors=", fat_sectors,
             " root entries=", root_entries);
    }
    if (media < 0xF0) {
        fail(name, ": not a FAT floppy image: media descriptor 0x", detail::hex(media).substr(2),
             " (expected >= 0xF0)");
    }
    if (total == 0 || static_cast<std::uint64_t>(total) * bps > image->size()) {
        fail(name, ": image is truncated or damaged: the boot sector says ", total, " sectors of ", bps, " bytes (",
             static_cast<std::uint64_t>(total) * bps, " bytes) but the file has ", image->size(), " bytes");
    }
    const std::uint32_t root_sectors = (root_entries * 32 + bps - 1) / bps;
    const std::uint32_t meta = reserved + fats * fat_sectors + root_sectors;
    if (meta >= total) {
        fail(name, ": damaged boot sector: file system metadata (", meta, " sectors) fills the whole image (", total,
             " sectors)");
    }
    fs.cluster_count_ = (total - meta) / spc;
    if (fs.cluster_count_ == 0 || fs.cluster_count_ >= 4085) {
        fail(name, ": not FAT12: ", fs.cluster_count_,
             " data clusters (FAT12 has fewer than 4085; FAT16/32 images are "
             "not supported)");
    }
    fs.bytes_per_sector_ = bps;
    fs.cluster_bytes_ = bps * spc;
    fs.root_start_ = (reserved + fats * fat_sectors) * bps;
    fs.root_bytes_ = root_entries * 32;
    fs.data_start_ = meta * bps;

    // FAT 1 (the second copy is not consulted; a damaged first copy is reported).
    const std::uint32_t entries = fs.cluster_count_ + 2;
    if (entries * 3 / 2 + 2 > fat_sectors * bps) {
        fail(name, ": damaged boot sector: FAT of ", fat_sectors, " sectors is too small for ", fs.cluster_count_,
             " clusters");
    }
    const std::vector<std::uint8_t> raw =
        image->read_vector(static_cast<std::uint64_t>(reserved) * bps, entries * 3 / 2 + 2);
    fs.fat_.resize(entries);
    for (std::uint32_t i = 0; i < entries; ++i) {
        const std::uint32_t at = i * 3 / 2;
        const std::uint32_t v = static_cast<std::uint32_t>(raw[at]) | (static_cast<std::uint32_t>(raw[at + 1]) << 8U);
        fs.fat_[i] = static_cast<std::uint16_t>((i & 1U) != 0 ? v >> 4U : v & 0xFFFU);
    }
    if ((fs.fat_[0] & 0xFFU) != media) {
        fail(name, ": damaged FAT: first entry 0x", detail::hex(fs.fat_[0]).substr(2),
             " does not match the media descriptor 0x", detail::hex(media).substr(2));
    }

    // Boot sector label (extended BPB) as a fallback.
    if (b[38] == 0x29 || b[38] == 0x28) {
        fs.label_ = trim(std::string(reinterpret_cast<const char*>(b.data()) + 43, 11));  // NOLINT
        if (fs.label_ == "NO NAME") {
            fs.label_.clear();
        }
    }
    const std::vector<std::uint8_t> root = image->read_vector(fs.root_start_, fs.root_bytes_);
    fs.list_dir(root, "", 0, true);
    return fs;
}

std::vector<std::uint16_t> Fat12::chain(std::uint16_t first, const std::string& what) const {
    std::vector<std::uint16_t> out;
    std::uint16_t c = first;
    while (c < kEndOfChain) {
        if (c < 2 || c >= fat_.size()) {
            detail::fail(name(), ": damaged FAT: ", what, " has the invalid cluster ", c);
        }
        if (c == kBadCluster) {
            detail::fail(name(), ": ", what, " uses a bad cluster");
        }
        if (out.size() >= cluster_count_) {
            detail::fail(name(), ": damaged FAT: the cluster chain of ", what, " loops");
        }
        out.push_back(c);
        c = fat_[c];
    }
    return out;
}

std::vector<std::uint8_t> Fat12::read_chain(const std::vector<std::uint16_t>& clusters, std::uint64_t limit) const {
    std::vector<std::uint8_t> out;
    for (const std::uint16_t c : clusters) {
        if (out.size() >= limit) {
            break;
        }
        const std::size_t at = out.size();
        out.resize(at + cluster_bytes_);
        image_->read(data_start_ + static_cast<std::uint64_t>(c - 2) * cluster_bytes_,
                     std::span<std::uint8_t>(out).subspan(at));
    }
    return out;
}

void Fat12::list_dir(const std::vector<std::uint8_t>& data, const std::string& prefix, int depth, bool root) {
    using detail::fail;
    const std::span<const std::uint8_t> d(data);
    for (std::size_t o = 0; o + 32 <= d.size() && d[o] != 0; o += 32) {
        const std::uint8_t first = d[o];
        const std::uint8_t attr = d[o + 11];
        if (first == 0xE5 || attr == 0x0F) {  // deleted, or a long-name part
            continue;
        }
        std::string base(reinterpret_cast<const char*>(d.data() + o), 8);     // NOLINT
        std::string ext(reinterpret_cast<const char*>(d.data() + o + 8), 3);  // NOLINT
        if (first == 0x05) {
            base[0] = static_cast<char>(0xE5);
        }
        base = trim(base);
        ext = trim(ext);
        if ((attr & 0x08) != 0) {  // volume label
            if (root) {
                label_ = trim(std::string(reinterpret_cast<const char*>(d.data() + o), 11));  // NOLINT
            }
            continue;
        }
        if (base == "." || base == "..") {
            continue;
        }
        const std::string full = prefix + base + (ext.empty() ? "" : "." + ext);
        const std::uint16_t cluster = detail::le16(d, o + 26);
        const std::uint32_t size =
            static_cast<std::uint32_t>(d[o + 28]) | (static_cast<std::uint32_t>(d[o + 29]) << 8U) |
            (static_cast<std::uint32_t>(d[o + 30]) << 16U) | (static_cast<std::uint32_t>(d[o + 31]) << 24U);
        if ((attr & 0x10) != 0) {
            if (depth >= kMaxDepth) {
                fail(name(), ": directories nested deeper than ", kMaxDepth, " levels at '", full, "'");
            }
            const auto clusters = chain(cluster, "directory '" + full + "'");
            if (clusters.size() * static_cast<std::uint64_t>(cluster_bytes_) > kMaxDirBytes) {
                fail(name(), ": directory '", full, "' is implausibly large");
            }
            list_dir(read_chain(clusters, ~std::uint64_t{0}), full + "/", depth + 1, false);
            continue;
        }
        if (size != 0) {
            // Verify the chain now so that a damaged image is rejected up front, not half-way through the import.
            const auto clusters = chain(cluster, "file '" + full + "'");
            if (clusters.size() * static_cast<std::uint64_t>(cluster_bytes_) < size) {
                fail(name(), ": file '", full, "' is ", size, " bytes but its cluster chain holds only ",
                     clusters.size() * static_cast<std::uint64_t>(cluster_bytes_), " (damaged image)");
            }
        }
        files_.push_back({.path = full, .size = size, .first_cluster = cluster});
    }
}

void Fat12::read_file_range(const FatFile& file, std::uint64_t offset, std::span<std::uint8_t> out) const {
    if (offset > file.size || out.size() > file.size - offset) {
        detail::fail(name(), ": read of ", out.size(), " bytes at ", offset, " is outside '", file.path, "' (",
                     file.size, " bytes)");
    }
    if (out.empty()) {
        return;
    }
    const auto clusters = chain(file.first_cluster, "file '" + file.path + "'");
    std::uint64_t pos = offset;
    std::size_t done = 0;
    while (done < out.size()) {
        const std::uint64_t index = pos / cluster_bytes_;
        const std::uint64_t within = pos % cluster_bytes_;
        if (index >= clusters.size()) {
            detail::fail(name(), ": file '", file.path, "' ends inside its cluster chain (damaged image)");
        }
        const std::size_t n =
            static_cast<std::size_t>(std::min<std::uint64_t>(cluster_bytes_ - within, out.size() - done));
        image_->read(data_start_ + static_cast<std::uint64_t>(clusters[index] - 2) * cluster_bytes_ + within,
                     out.subspan(done, n));
        done += n;
        pos += n;
    }
}

}  // namespace oa4::formats
