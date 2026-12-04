#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/formats/byte_source.hpp"

namespace oa4::formats {

inline constexpr std::uint32_t kUserSectorSize = 2048;  // user data of a data sector
inline constexpr std::uint32_t kRawSectorSize = 2352;   // one CD frame (sync + header + data + EDC/ECC, or audio)
inline constexpr std::uint32_t kSubchannelSize = 96;    // appended by Alcohol (2448-byte sectors)
inline constexpr std::uint32_t kSectorsPerSecond = 75;

enum class TrackMode : std::uint8_t {
    Mode1Cooked,  // MODE1/2048: user data only (plain ISO)
    Mode1Raw,     // MODE1/2352: sync(12) header(4) data(2048) EDC/ECC(288)
    Mode2Raw,     // MODE2/2352 (XA Form 1): sync header(4) subheader(8) data(2048) ...
    Audio,        // 16-bit little-endian stereo PCM, 44.1 kHz, 2352 bytes = 588 sample frames per sector
};

[[nodiscard]] std::string_view to_string(TrackMode mode) noexcept;

// One track. Disc LBA 0 is the first sector of track 1 (MSF 00:02:00); `start_lba` is the first sector after the
// pregap (INDEX 01). Sector n of the track (0 <= n < length) lies at
// `source->read(file_offset + n * sector_size, ...)`. Pregaps that are not stored in the image still advance the LBA
// (so the audio tracks of the German CD start 150 sectors after the end of the previous track).
struct Track {
    int number = 0;
    TrackMode mode = TrackMode::Audio;
    std::uint32_t start_lba = 0;
    std::uint32_t length = 0;  // sectors, from INDEX 01 to the end of the track
    std::uint32_t pregap = 0;  // sectors before INDEX 01 (stored in the image or not)
    std::shared_ptr<const ByteSource> source;
    std::uint64_t file_offset = 0;  // offset of the sector at start_lba in `source`
    std::uint32_t sector_size = 0;  // stride in the file: 2048, 2352 or 2448 (2352 + 96 subchannel)

    [[nodiscard]] bool is_audio() const noexcept { return mode == TrackMode::Audio; }
    [[nodiscard]] std::uint32_t end_lba() const noexcept { return start_lba + length; }
};

class DiscImage {
public:
    // Validates the track list (see below); throws FormatError with the offending track and values.
    // Rules: tracks are numbered 1..99 in ascending order, sorted by LBA without overlap, sector sizes fit the mode
    // and every track lies completely inside its source.
    DiscImage(std::string name, std::vector<Track> tracks);

    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] const std::vector<Track>& tracks() const noexcept { return tracks_; }
    [[nodiscard]] std::uint32_t total_sectors() const noexcept { return tracks_.back().end_lba(); }

    // Track with this number, or nullptr.
    [[nodiscard]] const Track* find_track(int number) const noexcept;
    // Track containing this LBA, or nullptr (pregaps that are not stored belong to no track).
    [[nodiscard]] const Track* find_track_at(std::uint32_t lba) const noexcept;
    // First data track, or nullptr.
    [[nodiscard]] const Track* first_data_track() const noexcept;

    // The 2048 user bytes of a MODE1 (or MODE2 Form 1) sector. Raw sectors are checked: sync pattern, header mode
    // byte (and the Form 2 flag for MODE2). Throws if the LBA lies outside every track or in an audio track.
    void read_data_sector(std::uint32_t lba, std::span<std::uint8_t, kUserSectorSize> out) const;
    [[nodiscard]] std::array<std::uint8_t, kUserSectorSize> read_data_sector(std::uint32_t lba) const;

    // Raw PCM of an audio track: `count` sectors starting at track-relative sector `first_sector`
    // (count * 2352 bytes). Loop over this to stream a track in chunks.
    [[nodiscard]] std::vector<std::uint8_t> read_audio(int track_number, std::uint32_t first_sector,
                                                       std::uint32_t count) const;

private:
    std::string name_;
    std::vector<Track> tracks_;
};

// ---- readers -------------------------------------------------------------------------------------------------

// Opens the file behind a path mentioned by a cue sheet (replaceable for tests).
using SourceOpener = std::function<std::shared_ptr<const ByteSource>(const std::filesystem::path&)>;
[[nodiscard]] SourceOpener file_opener();

// Dispatches on the extension (case-insensitive): .iso; .cue or .bin (needs the sibling .cue); .mds or .mdf
// (Alcohol 120%); .ccd or .img (CloneCD, sibling files). Throws FormatError for anything else.
[[nodiscard]] DiscImage open_disc_image(const std::filesystem::path& path);

// Plain ISO: 2048-byte sectors, a single MODE1 data track.
[[nodiscard]] DiscImage read_iso(std::shared_ptr<const ByteSource> iso);

// Cue sheet text. FILE paths are resolved against the directory of `cue_path` and opened through `opener`.
// Supported: several FILE entries (BINARY), TRACK MODE1/2048, MODE1/2352, MODE2/2352, AUDIO, INDEX 00/01, PREGAP;
// REM/TITLE/PERFORMER/FLAGS/CATALOG/ISRC are ignored.
[[nodiscard]] DiscImage read_cue(std::string_view cue_text, const std::filesystem::path& cue_path,
                                 const SourceOpener& opener);

// Alcohol 120% descriptor (MDS v1.x, one session) plus the data file (.mdf, 2352 or 2448-byte sectors).
[[nodiscard]] DiscImage read_mds(const ByteSource& mds, std::shared_ptr<const ByteSource> mdf);

// CloneCD control file text plus the 2352-byte-sector .img (the .sub file is not needed).
[[nodiscard]] DiscImage read_ccd(std::string_view ccd_text, std::string_view ccd_name,
                                 std::shared_ptr<const ByteSource> img);

}  // namespace oa4::formats
