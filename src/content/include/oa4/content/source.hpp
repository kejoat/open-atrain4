#pragma once
// Import sources (ADR 0004): a CD image file (ISO, BIN/CUE, MDF/MDS, CCD/IMG), one or several floppy disk images
// (.ima/.img/.vfd, FAT12; one image per disk, merged into one tree like the copied files of a folder) or a folder (CD
// drive, mounted image, installed game, copied files). Read-only: a source is never modified.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/disc_image.hpp"

namespace oa4::content {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct SourceFile {
    std::string path{};  // normalized (normalize_path), relative to the source root
    std::uint64_t size = 0;
};
// NOLINTEND(readability-redundant-member-init)

using ChunkSink = std::function<void(std::span<const std::uint8_t>)>;

class Source {
public:
    Source() = default;
    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;
    Source(Source&&) = delete;
    Source& operator=(Source&&) = delete;
    virtual ~Source() = default;

    // What the user passed (path), for messages.
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    // "image", "floppy" or "folder".
    [[nodiscard]] virtual std::string_view type() const noexcept = 0;
    // All regular files, sorted by path.
    [[nodiscard]] const std::vector<SourceFile>& files() const noexcept { return files_; }
    [[nodiscard]] const SourceFile* find(std::string_view normalized_path) const noexcept;

    // Streams the file in chunks (at most 1 MiB each) to `sink`. Throws ContentError (or formats::FormatError for
    // a broken image) naming the source and file.
    virtual void read(const SourceFile& file, const ChunkSink& sink) const = 0;
    // The disc behind an image source (for CD audio); nullptr for folders.
    [[nodiscard]] virtual const formats::DiscImage* disc() const noexcept { return nullptr; }

    // Lower-case hex SHA-256 of a file (streamed).
    [[nodiscard]] std::string sha256(const SourceFile& file) const;

protected:
    std::string name_;
    std::vector<SourceFile> files_;  // filled by the subclass constructor, then sorted by finish_listing()
    void finish_listing();
};

// Opens a path: an existing directory becomes a folder source, a file a disc image (by extension, see
// formats::open_disc_image). Throws ContentError with the reason.
[[nodiscard]] std::unique_ptr<Source> open_source(const std::filesystem::path& path);
// True if `path` is meant as a floppy disk image: .ima or .vfd, or .img without a sibling .ccd (that is a CloneCD CD).
[[nodiscard]] bool is_floppy_image_path(const std::filesystem::path& path);
// The floppy disk images `path` stands for: the image itself, or all images of a folder that holds nothing but floppy
// images (plus .txt/.nfo/.diz notes), which is one disk set. Empty for anything else.
[[nodiscard]] std::vector<std::filesystem::path> floppy_images_of(const std::filesystem::path& path);
// Floppy source over one or more FAT12 disk images (the disks of one edition, any order: they are sorted by volume
// label, then file name). Throws ContentError naming the damaged image.
[[nodiscard]] std::unique_ptr<Source> open_floppy_source(const std::vector<std::filesystem::path>& images);
// The same over already opened images (tests use synthetic ones).
[[nodiscard]] std::unique_ptr<Source> make_floppy_source(std::vector<std::shared_ptr<const formats::ByteSource>> disks);
[[nodiscard]] std::unique_ptr<Source> open_folder_source(const std::filesystem::path& dir);
// Image source over an already opened disc (tests use synthetic images).
[[nodiscard]] std::unique_ptr<Source> make_image_source(formats::DiscImage image);

}  // namespace oa4::content
