#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/formats/disc_image.hpp"

namespace oa4::formats {

// ISO 9660 recording date (7-byte directory form). year is the full year (1995), offset in 15-minute steps.
struct IsoDate {
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int utc_offset_quarters = 0;
};

struct IsoEntry {
    std::string name;  // without ";1" version suffix and trailing "."; as stored (usually upper case)
    bool is_directory = false;
    std::uint32_t lba = 0;   // extent location relative to the start of the data track
    std::uint32_t size = 0;  // bytes
    IsoDate date;
};

// Read-only ISO 9660 level 1/2 file system (no Joliet, no Rock Ridge, no multi-extent files) on a data track.
// Paths use '/' or '\' as separators, are matched case-insensitively and may start with a separator.
// All methods throw FormatError on malformed structures, naming the sector and the field.
class Iso9660 {
public:
    // `track_number` 0 selects the first data track.
    static Iso9660 open(DiscImage image, int track_number = 0);

    [[nodiscard]] const std::string& volume_id() const noexcept { return volume_id_; }
    [[nodiscard]] std::uint32_t volume_sectors() const noexcept { return volume_sectors_; }
    [[nodiscard]] const DiscImage& image() const noexcept { return image_; }

    // Entries of a directory in on-disc order (without "." and ".."). Throws if `path` is not a directory.
    [[nodiscard]] std::vector<IsoEntry> list(std::string_view path = "/") const;
    // Entry for a path ("/" gives the root), or nullopt when a component does not exist.
    [[nodiscard]] std::optional<IsoEntry> find(std::string_view path) const;
    // Whole file content. Throws if the entry is a directory or lies outside the track.
    [[nodiscard]] std::vector<std::uint8_t> read_file(const IsoEntry& entry) const;
    // Convenience: find() + read_file(); throws "file not found" when missing.
    [[nodiscard]] std::vector<std::uint8_t> read_file(std::string_view path) const;
    // Streams part of a file: fills `out` with the bytes at [offset, offset + out.size()). Throws if the entry is a
    // directory or the range lies outside the file.
    void read_file_range(const IsoEntry& entry, std::uint64_t offset, std::span<std::uint8_t> out) const;

private:
    Iso9660(DiscImage image, const Track& track)
        : image_(std::move(image)), track_start_(track.start_lba), track_length_(track.length) {}
    [[nodiscard]] std::vector<std::uint8_t> read_extent(std::uint32_t lba, std::uint32_t size) const;
    [[nodiscard]] std::vector<IsoEntry> parse_directory(const IsoEntry& dir) const;

    DiscImage image_;
    std::uint32_t track_start_ = 0;
    std::uint32_t track_length_ = 0;
    std::uint32_t volume_sectors_ = 0;
    std::string volume_id_;
    IsoEntry root_;
};

}  // namespace oa4::formats
