#include "oa4/mods/zip_writer.hpp"

#include <zip.h>

#include <cstdio>
#include <format>
#include <fstream>
#include <memory>

#include "oa4/core/log.hpp"

namespace oa4::mods {

namespace {

struct SourceFree {
    void operator()(zip_source_t* s) const noexcept { zip_source_free(s); }
};

}  // namespace

std::optional<std::vector<std::uint8_t>> build_zip(std::span<const ZipFile> entries, std::string& error) {
    OA4_LOG_SCOPE("build_zip", "entries={}", entries.size());
    zip_error_t zerr;
    zip_error_init(&zerr);
    std::unique_ptr<zip_source_t, SourceFree> out(zip_source_buffer_create(nullptr, 0, 0, &zerr));
    if (!out) {
        error = std::format("cannot create the zip buffer: {}", zip_error_strerror(&zerr));
        zip_error_fini(&zerr);
        return std::nullopt;
    }
    zip_source_keep(out.get());  // the archive's close must not free the buffer we read afterwards
    zip_t* archive = zip_open_from_source(out.get(), ZIP_TRUNCATE, &zerr);
    if (archive == nullptr) {
        error = std::format("cannot create the zip: {}", zip_error_strerror(&zerr));
        zip_error_fini(&zerr);
        zip_source_free(out.get());  // undo the keep
        return std::nullopt;
    }
    zip_error_fini(&zerr);
    for (const ZipFile& e : entries) {
        // The data stays alive in `entries` until zip_close, which is when libzip reads it.
        zip_source_t* src = zip_source_buffer(archive, e.data.data(), e.data.size(), 0);
        const zip_int64_t index = src == nullptr ? -1 : zip_file_add(archive, e.path.c_str(), src, ZIP_FL_ENC_UTF_8);
        if (index < 0) {
            error = std::format("cannot add '{}' to the zip: {}", e.path, zip_strerror(archive));
            if (src != nullptr) {
                zip_source_free(src);
            }
            zip_discard(archive);
            return std::nullopt;
        }
        if (zip_set_file_compression(archive, static_cast<zip_uint64_t>(index), ZIP_CM_DEFLATE, 9) != 0) {
            error = std::format("cannot compress '{}': {}", e.path, zip_strerror(archive));
            zip_discard(archive);
            return std::nullopt;
        }
    }
    if (zip_close(archive) != 0) {
        error = std::format("cannot finish the zip: {}", zip_strerror(archive));
        zip_discard(archive);
        return std::nullopt;
    }
    if (zip_source_open(out.get()) != 0) {
        error = "cannot read the finished zip buffer";
        return std::nullopt;
    }
    std::vector<std::uint8_t> bytes;
    if (zip_source_seek(out.get(), 0, SEEK_END) == 0) {
        const zip_int64_t size = zip_source_tell(out.get());
        if (size > 0 && zip_source_seek(out.get(), 0, SEEK_SET) == 0) {
            bytes.resize(static_cast<std::size_t>(size));
            if (zip_source_read(out.get(), bytes.data(), bytes.size()) != size) {
                bytes.clear();
            }
        }
    }
    zip_source_close(out.get());
    if (bytes.empty()) {
        error = "the finished zip buffer is empty";
        return std::nullopt;
    }
    return bytes;
}

std::optional<std::string> write_zip(const std::filesystem::path& path, std::span<const ZipFile> entries) {
    OA4_LOG_SCOPE("write_zip", "file={} entries={}", log::path_str(path), entries.size());
    std::string error;
    const auto bytes = build_zip(entries, error);
    if (!bytes) {
        OA4_LOG_ERROR("mods", "zip {}: {}", log::path_str(path), error);
        return error;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    file.close();
    if (!file) {
        const std::string reason = std::format("cannot write '{}'", log::path_str(path));
        OA4_LOG_ERROR("mods", "{}", reason);
        return reason;
    }
    OA4_LOG_INFO("mods", "wrote {} ({} entries, {} bytes)", log::path_str(path), entries.size(), bytes->size());
    return std::nullopt;
}

}  // namespace oa4::mods
