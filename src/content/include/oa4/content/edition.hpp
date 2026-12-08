#pragma once
// Edition database (ADR 0011): every supported build of the original with the list of its files (path, size,
// SHA-256) and CD-audio tracks. Manifests are text files under data/editions/<id>.tsv (facts only: names, sizes,
// hashes; no game data, ADR 0009), compiled into the program and optionally loaded from a folder at runtime.
//
// Manifest format (UTF-8, one record per line, fields separated by TAB, '#' starts a comment line):
//   format          1
//   id              de-cd                        lower-case, [a-z0-9-]
//   name            A IV Network$ (German CD)
//   language        de                           ISO 639-1
//   medium          cd | floppy
//   priority        10                           lower = preferred when editions are merged (reference first)
//   status          full | exe-only              exe-only: build known by its EXE hash, file list not generated yet
//   exe             HD/_.EXE                     manifest path of the game EXE
//   exe-size        463185
//   exe-sha256      <64 hex>
//   install-prefix  HD/                          folder of the medium that the original installer copies to the
//                                                hard disk (empty for floppy editions: the files are the install)
//   file            <kind> <size> <sha256> <path>   kind: game | map | media | extra (see FileKind)
//   audio           <track> <sectors> <pcm sha256>  CD-audio track: length and hash of its raw PCM
// Paths are normalized: upper case ASCII, '/' separators, relative to the medium root.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::content {

// Error style of the content module (like formats::FormatError): messages name the file/line/edition and the values.
class ContentError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

enum class FileKind : std::uint8_t {
    game,   // installed game files (EXE, graphics, texts, speech, sound): needed
    map,    // MAPnn folders of the medium: needed
    media,  // other files of the medium the DOS game uses (MUX videos, news pictures, launcher files): needed
    extra,  // not needed: installer, Windows version (AVI, VFW), demos of other games, readme files
};

[[nodiscard]] std::string_view to_string(FileKind kind) noexcept;
[[nodiscard]] std::optional<FileKind> parse_file_kind(std::string_view text) noexcept;
// Whether the importer copies files of this kind.
[[nodiscard]] constexpr bool is_imported(FileKind kind) noexcept {
    return kind != FileKind::extra;
}

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ManifestFile {
    std::string path{};  // normalized
    FileKind kind = FileKind::game;
    std::uint64_t size = 0;
    std::string sha256{};  // lower-case hex
};

// Files the original game rewrites while it runs (its settings, DIP.DAT): any content of the right size is accepted
// and imported as it is (#304). The user's options then become the remake's first-start defaults.
[[nodiscard]] bool is_user_data(const ManifestFile& f) noexcept;

struct AudioTrack {
    int number = 0;
    std::uint32_t sectors = 0;  // from INDEX 01 to the end of the track
    std::string pcm_sha256{};
};

struct Edition {
    std::string id{};
    std::string name{};
    std::string language{};
    std::string medium{};  // "cd" or "floppy"
    int priority = 100;
    bool exe_only = false;
    std::string exe_path{};
    std::uint64_t exe_size = 0;
    std::string exe_sha256{};
    std::string install_prefix{};       // normalized, ends with '/' or is empty
    std::vector<ManifestFile> files{};  // sorted by path
    std::vector<AudioTrack> audio{};    // sorted by track number

    [[nodiscard]] const ManifestFile* find_file(std::string_view path) const noexcept;
    [[nodiscard]] bool is_cd() const noexcept { return medium == "cd"; }
};
// NOLINTEND(readability-redundant-member-init)

// "hd\\Map01/av.dat" -> "HD/MAP01/AV.DAT": upper-case ASCII, '/' separators, no leading or doubled separators.
[[nodiscard]] std::string normalize_path(std::string_view path);

// Parses and validates a manifest (see the format above). `origin` names it in error messages.
// Throws ContentError with origin, line number and the offending value.
[[nodiscard]] Edition parse_manifest(std::string_view text, std::string_view origin);
// Writes a manifest in the canonical form (the inverse of parse_manifest).
[[nodiscard]] std::string format_manifest(const Edition& edition);

class EditionDb {
public:
    // Adds an edition; replaces an earlier one with the same id (so a folder can override the built-in data).
    void add(Edition edition);
    // Loads every *.tsv of a folder. Throws ContentError naming the file.
    void load_dir(const std::filesystem::path& dir);

    // Editions sorted by priority, then id.
    [[nodiscard]] std::span<const Edition> editions() const noexcept { return editions_; }
    [[nodiscard]] const Edition* find(std::string_view id) const noexcept;
    // Editions whose EXE has this size and hash (normally zero or one).
    [[nodiscard]] std::vector<const Edition*> find_by_exe(std::uint64_t size, std::string_view sha256) const;

    // The manifests compiled into the program from data/editions/.
    [[nodiscard]] static EditionDb builtin();

private:
    std::vector<Edition> editions_;
};

}  // namespace oa4::content
