#pragma once
// Edition identification (ADR 0004/0011): which edition a source holds and which of its files are present, missing
// or different.
//
// 1. The build is recognised by the game EXE: every source file with an edition's EXE name and size is hashed and
//    looked up. Where it was found also gives the layout: the medium itself (e.g. "HD/_.EXE" on a CD), an installed
//    copy (the CD's install folder copied to the hard disk: "_.EXE"), possibly below a sub folder of the source.
// 2. Without an EXE match (unknown or patched EXE) the edition whose file names and sizes match best is reported as
//    "closest", so the user sees which files differ.
// 3. Every manifest file is then hashed in the source (and every CD-audio track if the source is an image).

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/content/edition.hpp"
#include "oa4/content/source.hpp"

namespace oa4::content {

enum class CheckStatus : std::uint8_t { ok, missing, mismatch };
[[nodiscard]] std::string_view to_string(CheckStatus status) noexcept;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct FileCheck {
    const ManifestFile* file = nullptr;
    CheckStatus status = CheckStatus::missing;
    const SourceFile* source_file = nullptr;  // set unless missing
    std::string actual_sha256{};              // set for mismatches with the right size
};

struct AudioCheck {
    const AudioTrack* track = nullptr;
    CheckStatus status = CheckStatus::missing;
    std::uint32_t actual_sectors = 0;
    std::string actual_pcm_sha256{};
};

// Progress of long steps: `what` ("hash", "audio"), current item, bytes done/total of the whole step.
using ProgressFn =
    std::function<void(std::string_view what, std::string_view item, std::uint64_t done, std::uint64_t total)>;

struct IdentifyOptions {
    bool check_audio = true;  // read and hash the audio tracks of image sources
    ProgressFn progress{};
};

struct Identification {
    const Source* source = nullptr;
    const Edition* edition = nullptr;  // nullptr: not recognised
    bool exe_match = false;            // recognised by the EXE hash (false: closest match by file names/sizes)
    bool installed_layout = false;     // the source is an installed copy (install-prefix stripped)
    std::string root{};                // sub folder of the source that holds the edition ("" = source root)
    std::string exe_found{};           // source path of the EXE that was checked (may be empty)
    std::string exe_sha256{};
    std::vector<FileCheck> files{};      // one per manifest file, manifest order
    std::vector<AudioCheck> audio{};     // one per manifest track (only for image sources with check_audio)
    std::vector<std::string> unknown{};  // source files below `root` that the manifest does not list
    std::vector<int> extra_audio{};      // audio tracks on the image that the manifest does not list

    [[nodiscard]] std::size_t count(CheckStatus status, bool imported_only = false) const noexcept;
    // Every file the importer needs is present with the right hash.
    [[nodiscard]] bool complete() const noexcept;
    // Source path a manifest path maps to in this layout, or "" when the layout cannot contain it.
    [[nodiscard]] std::string source_path(std::string_view manifest_path) const;
};
// NOLINTEND(readability-redundant-member-init)

// The result points into `source` and `db`: both must outlive it.
[[nodiscard]] Identification identify(const Source& source, const EditionDb& db, const IdentifyOptions& options = {});
Identification identify(const Source& source, EditionDb&& db, const IdentifyOptions& options = {}) = delete;

// Human-readable report (several lines) for the CLI.
[[nodiscard]] std::string describe(const Identification& id, std::size_t max_list = 20);

}  // namespace oa4::content
