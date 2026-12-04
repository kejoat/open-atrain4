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
// NOLINTEND(readability-redundant-member-init)

[[nodiscard]] ImportResult run_import(const ImportOptions& options, const EditionDb& db);

}  // namespace oa4::content
