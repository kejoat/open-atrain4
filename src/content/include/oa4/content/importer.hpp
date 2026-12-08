#pragma once
// Importer (ADR 0004): identifies the sources, copies and verifies the files the remake needs into a data folder,
// converts CD audio to FLAC and merges several editions. Layout and rules: docs/installer.md.
//
//   <target>/import.json                          summary of all imported editions, merged map list (rebuilt each run)
//   <target>/editions/<id>/manifest.tsv           the manifest the files were verified against
//   <target>/editions/<id>/imported.tsv           import record (status, counts, FLAC hashes for resuming)
//   <target>/editions/<id>/files/<manifest path>  verified copies (medium layout, upper-case names)
//   <target>/editions/<id>/audio/trackNN.flac     CD-audio tracks (lossless, verified by decoding)
//
// Sources are only read. Nothing is copied unless every source is recognised and every edition complete. Re-runs
// skip files that are already present and verified; interrupted runs leave only *.part files that are redone.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "oa4/content/edition.hpp"
#include "oa4/content/identify.hpp"

namespace oa4::content {

inline constexpr std::string_view kImportJson = "import.json";

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ImportOptions {
    std::vector<std::filesystem::path> sources{};
    std::filesystem::path target{};
    bool audio = true;                                // convert CD-audio tracks of image sources to FLAC
    bool force = false;                               // re-copy and re-encode even what is already verified
    std::uint32_t flac_level = 8;                     // libFLAC compression level 0..8
    ProgressFn progress{};                            // stage "identify" / "copy" / "audio"
    std::function<void(const std::string&)> event{};  // one compact JSON object per event (JSON-lines log)
};

enum class ImportStatus : std::uint8_t {
    ok,
    invalid_arguments,  // e.g. no source, target inside a source
    source_problem,     // a source is unreadable, not recognised, or an edition is incomplete/modified
    failed,             // I/O or verification error while importing
};
[[nodiscard]] std::string_view to_string(ImportStatus status) noexcept;

struct SourceReport {
    std::string source{};
    std::string type{};     // "image" / "folder"
    std::string edition{};  // empty if not recognised
    bool exe_match = false;
    bool installed_layout = false;
    std::size_t ok = 0;
    std::size_t missing = 0;
    std::size_t different = 0;
    std::string report{};  // describe() text
};

struct AudioReport {
    int track = 0;
    std::uint32_t sectors = 0;
    std::uint64_t pcm_bytes = 0;
    std::uint64_t flac_bytes = 0;
    bool skipped = false;            // already imported and verified
    bool matches_reference = false;  // PCM hash equals the manifest's reference rip
};

struct EditionReport {
    std::string id{};
    std::string name{};
    std::vector<std::string> sources{};
    std::size_t files_total = 0;
    std::size_t files_copied = 0;
    std::size_t files_skipped = 0;  // already present and verified
    std::uint64_t bytes_total = 0;
    std::uint64_t bytes_copied = 0;
    std::vector<AudioReport> audio{};
    double seconds = 0.0;
};

struct MapEntry {
    std::string edition{};
    std::string folder{};        // e.g. "MAP01"
    std::string name{};          // map name from AV.DAT
    std::string duplicate_of{};  // "<edition>/<folder>" of an identical map of a preferred edition, else empty
};

struct ImportResult {
    ImportStatus status = ImportStatus::ok;
    std::string message{};
    std::vector<SourceReport> sources{};
    std::vector<EditionReport> editions{};  // imported in this run
    std::vector<std::string> available{};   // all editions in the target after this run (priority order)
    std::string primary{};                  // preferred edition (texts, rules)
    std::string music{};                    // "cd-audio:<edition>" or "opl:<edition>"
    std::vector<MapEntry> maps{};           // merged over all editions in the target
    std::vector<std::string> warnings{};
    double seconds = 0.0;

    [[nodiscard]] std::string to_json(bool pretty = true) const;
};
// What probe_sources() found in one source (the setup wizard's check page).
struct ProbeSource {
    std::string source{};
    std::string type{};        // "image" / "folder"; empty if the source cannot be read
    std::size_t disks = 0;     // floppy disk set: number of disk images in the set (on every member, 0 otherwise)
    std::string error{};       // why the source cannot be read (empty otherwise)
    std::string edition{};     // edition id; empty if not recognised
    std::string name{};        // edition display name
    std::string language{};    // ISO 639-1
    std::string medium{};      // "cd" / "floppy"
    std::string exe_sha256{};  // build of the EXE that was found (may be empty)
    bool exe_match = false;    // recognised by the EXE hash (false: closest match by file names/sizes)
    bool installed_layout = false;
    bool exe_only = false;  // build known by its EXE only (file list not recorded yet): cannot be imported
    bool audio = false;     // an image with CD-audio tracks: the music is converted to FLAC
    std::size_t ok = 0;
    std::size_t missing = 0;
    std::size_t different = 0;
    bool usable = false;  // recognised, and its edition is complete with the other sources of the same edition
};

// One edition the sources hold, put together like the importer does it.
struct ProbeEdition {
    std::string id{};
    std::string name{};
    std::string language{};
    std::string medium{};
    std::vector<std::size_t> sources{};  // indices into ProbeResult::sources
    bool complete = false;               // every needed file is present and verified in one of the sources
    std::size_t files = 0;               // needed files
    std::uint64_t bytes = 0;             // their total size
    std::size_t maps = 0;                // MAPnn folders among them
    std::size_t audio_tracks = 0;        // CD-audio tracks that will be converted (0: none or no image source)
    bool audio_unavailable = false;      // a CD edition with music, but no image source (drives cannot be read)
    std::vector<std::string> missing{};  // needed files missing or different in every source (first 10)
    std::size_t missing_count = 0;
};

struct ProbeResult {
    ImportStatus status = ImportStatus::ok;  // ok: at least one edition can be imported
    std::string message{};
    std::vector<ProbeSource> sources{};
    std::vector<ProbeEdition> editions{};  // priority order
    double seconds = 0.0;

    // The sources an import should be given (every usable one, in the order given).
    [[nodiscard]] std::vector<std::string> usable_sources() const;
    [[nodiscard]] std::string to_json(bool pretty = true) const;
};
// NOLINTEND(readability-redundant-member-init)

[[nodiscard]] ImportResult run_import(const ImportOptions& options, const EditionDb& db);

// Identifies the sources and checks whether they can be imported, with the importer's own rules, without writing
// anything (`target`, `audio`, `force`, `flac_level` are ignored). Unlike run_import an unknown or unreadable source
// does not fail the whole probe: it is reported as not usable, and the status is ok when any edition is complete.
// Events (options.event): "probe_start" per source, "probe_source" and "probe_edition" with the findings, "result".
[[nodiscard]] ProbeResult probe_sources(const ImportOptions& options, const EditionDb& db);

}  // namespace oa4::content
