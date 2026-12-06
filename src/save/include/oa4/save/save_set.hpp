#pragma once
// A map or save folder of the original game (docs/spec/formats/saves.md section 1): 13 files for a map, 16 for a save
// (+ CI/CE/CJ), the SAV/MAP marker file and the remake's OPENA4.JSON sidecar. The files are raw memory images, so the
// set simply holds their bytes; AV.DAT is interpreted through av_codec.hpp.

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/save/av_codec.hpp"
#include "oa4/save/sidecar.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::save {

// Files in the order the original reads and writes them.
enum class SaveFile : std::uint8_t { mb, mr, mh, ma, dc, db, dr, ap, pb, as, sb, at, av, ci, ce, cj };
inline constexpr std::size_t kFileCount = 16;
inline constexpr std::size_t kMapFileCount = 13;  // MB .. AV; a save adds CI, CE, CJ
inline constexpr std::size_t kEventTableSize = 149;

struct FileSpec {
    SaveFile id;
    std::string_view name;  // e.g. "MB.DAT"
    std::size_t size;       // bytes of the memory buffer
};
[[nodiscard]] std::span<const FileSpec, kFileCount> file_specs() noexcept;
[[nodiscard]] const FileSpec& file_spec(SaveFile file) noexcept;

enum class SetKind : std::uint8_t {
    map,     // 13 files
    save,    // 16 files
    detect,  // reading only: a save if CI/CE/CJ exist or the folder is named SAVnn, else a map
};

// What a write produces. A save folder is always complete (13 map files + CE/CI/CJ + SAV marker): the original's loader
// reports only the last file's error and silently fails on a save without CE/CI/CJ (saves.md 2.6, verified in DOSBox).
enum class WriteKind : std::uint8_t {
    map_folder,   // the 13 map files (+ the MAP marker if the set has one)
    save_folder,  // 16 files + SAV marker
};

enum class IssueKind : std::uint8_t {
    missing,        // file not found
    unreadable,     // open/read/write failed
    short_file,     // shorter than the buffer: only the first bytes are overwritten (the rest keeps its content)
    long_file,      // longer than the buffer: the extra bytes are ignored
    bad_sidecar,    // OPENA4.JSON is malformed and was ignored
    newer_sidecar,  // OPENA4.JSON was written by a newer release
};

struct FileIssue {
    std::string file;
    IssueKind kind = IssueKind::missing;
    std::size_t actual_size = 0;
    std::size_t expected_size = 0;
    std::string message;
};

// Outcome of a read or write. Every problem is listed; `original_failed` is what the original would have reported:
// for reading only the result of the last file (AV for a map, CJ for a save) counts and a short file is no error; for
// writing any failure counts.
struct IoReport {
    std::vector<FileIssue> issues;
    bool original_failed = false;
    [[nodiscard]] bool ok() const noexcept { return issues.empty(); }
    [[nodiscard]] std::string summary() const;
};

// Hooks for things outside the save format that a load must redo (saves.md 2.6, 4.4).
struct LoadHooks {
    // Rebuild the 256 city-block statistics from the map (derived data, not stored).
    std::function<void()> rebuild_city_blocks;
    // Last step of the load rules, with the loaded state: derived model data that needs it (the city statistics and
    // track length of city::rebuild_on_load, the station records of transport::sync_economy).
    std::function<void(sim::GameState&)> after_load;
};

class SaveSet {
public:
    explicit SaveSet(SetKind kind = SetKind::save);  // all buffers zero

    [[nodiscard]] bool is_save() const noexcept { return is_save_; }
    void set_save(bool is_save) noexcept { is_save_ = is_save; }

    [[nodiscard]] std::vector<std::uint8_t>& file(SaveFile f) noexcept { return files_[static_cast<std::size_t>(f)]; }
    [[nodiscard]] const std::vector<std::uint8_t>& file(SaveFile f) const noexcept {
        return files_[static_cast<std::size_t>(f)];
    }

    // The empty marker file of a slot folder ("SAV" or "MAP"; a CD map's MAP lists the file names). Kept verbatim.
    [[nodiscard]] const std::optional<std::string>& marker_name() const noexcept { return marker_name_; }
    [[nodiscard]] const std::vector<std::uint8_t>& marker_data() const noexcept { return marker_data_; }
    void set_marker(std::string name, std::vector<std::uint8_t> data);
    void clear_marker() noexcept;

    // OPENA4.JSON content; has_sidecar() is false for a set from the original game.
    [[nodiscard]] bool has_sidecar() const noexcept { return sidecar_.has_value(); }
    [[nodiscard]] Sidecar& sidecar();  // creates a default one on first use
    [[nodiscard]] const std::optional<Sidecar>& sidecar_opt() const noexcept { return sidecar_; }
    void clear_sidecar() noexcept { sidecar_.reset(); }

    // Reads a folder into a new set. Throws formats::FormatError only when `folder` is not a directory; every file
    // problem is in the report (a missing file leaves zeros, a short file overwrites only its length, saves.md 2.1).
    [[nodiscard]] static SaveSet read(const std::filesystem::path& folder, SetKind kind, IoReport& report);
    // Same, into an existing set: files that are missing or short keep the old content like the original's buffers.
    // Resets the event tables first (saves.md 2.6 step 1).
    void read_into(const std::filesystem::path& folder, SetKind kind, IoReport& report);
    // Writes the files of `kind` (creating `folder` if needed), the marker and the sidecar. All files are attempted.
    // A save folder from a set that is a map gets the reset event state (CE/CI = 0, CJ bit 7 clear; CJ bits 0..6 are
    // EXE data the set does not have, so they stay as in the buffer); the SAV marker is always written.
    void write(const std::filesystem::path& folder, WriteKind kind, IoReport& report) const;

    // events_reset (saves.md 10): CE and CI = 0, bit 7 of every CJ entry cleared.
    void reset_events();

    // AV.DAT through the codec.
    [[nodiscard]] AvImage av() const;
    void set_av(const AvImage& image, AvWriteMode mode);

    // Stations (AS), bus stops (SB) and vehicle records (AT) as far as sim::GameState models them. write_network
    // changes only those fields in the raw buffers.
    void read_network(sim::GameState& state) const;
    void write_network(const sim::GameState& state);

    // The transport model (transport.md): AT/AS/SB/AP/PB <-> sim::transport::Network. read_network returns false
    // (network untouched, reason logged) if a buffer has the wrong size; write_network replaces the five buffers
    // completely (the records cover every byte, so an unchanged network writes identical files).
    [[nodiscard]] bool read_network(sim::transport::Network& network) const;
    void write_network(const sim::transport::Network& network);

private:
    bool is_save_ = true;
    std::array<std::vector<std::uint8_t>, kFileCount> files_;
    std::optional<std::string> marker_name_;
    std::vector<std::uint8_t> marker_data_;
    std::optional<Sidecar> sidecar_;
};

// What a load does besides copying bytes (saves.md 4.4, 2.6): the six unrestored bytes (vanilla only), the clock moves
// to the next full hour at tick 0 without running that hour's jobs, the day type and office-hours flag are
// recomputed, derived state is reset (land valuation row, new-game flag, news flags), the tax due is cleared outside
// April/May (April..June with fix.economy.keep_tax_on_load, which also pays the tax when the load lands on 1 June
// 09:00), and `hooks` run. `world` receives the clock's day/month
// hooks (default: none).
void apply_load_rules(AvImage& image, const LoadHooks& hooks = {}, bool vanilla_quirks = true,
                      sim::World& world = sim::null_world(), const sim::RuleOptions& rules = {});

}  // namespace oa4::save
