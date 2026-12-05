#pragma once
// Test helpers for mod packages: zip files are built in memory with libzip (no binary fixtures in the repo), manifests
// from a template, folders in a temporary directory below the build folder.
#include <zip.h>

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "../test_tmp.hpp"
#include "oa4/mods/manifest.hpp"
#include "oa4/mods/package.hpp"

namespace oa4::test {

namespace fs = std::filesystem;

// A valid mod.json; `extra` adds properties (a "game" in it replaces the default "*").
inline std::string mod_json(std::string_view id, std::string_view version = "1.0.0", std::string_view extra = {}) {
    const bool has_game = extra.find("\"game\"") != std::string_view::npos;
    return std::format(
        R"({{"manifest":1,"id":"{}","name":"{}","version":"{}","authors":["Test"],"license":"MIT"{}{}{}}})", id, id,
        version, has_game ? "" : R"(,"game":"*")", extra.empty() ? "" : ",", extra);
}

class ZipBuilder {
public:
    enum class Kind : std::uint8_t { file, folder, symlink };

    ZipBuilder& add(std::string name, std::string data, bool deflate = true) {
        entries_.push_back({std::move(name), std::move(data), deflate, Kind::file});
        return *this;
    }
    ZipBuilder& folder(std::string name) {
        entries_.push_back({std::move(name), {}, false, Kind::folder});
        return *this;
    }
    ZipBuilder& symlink(std::string name, std::string target) {
        entries_.push_back({std::move(name), std::move(target), false, Kind::symlink});
        return *this;
    }

    [[nodiscard]] std::vector<std::uint8_t> build() const {
        zip_error_t error;
        zip_error_init(&error);
        zip_source_t* out = zip_source_buffer_create(nullptr, 0, 0, &error);
        REQUIRE(out != nullptr);
        zip_source_keep(out);
        zip_t* archive = zip_open_from_source(out, ZIP_TRUNCATE, &error);
        REQUIRE(archive != nullptr);
        for (const Entry& e : entries_) {
            zip_int64_t index = -1;
            if (e.kind == Kind::folder) {
                index = zip_dir_add(archive, e.name.c_str(), ZIP_FL_ENC_UTF_8);
            } else {
                zip_source_t* src = zip_source_buffer(archive, e.data.data(), e.data.size(), 0);
                REQUIRE(src != nullptr);
                index = zip_file_add(archive, e.name.c_str(), src, ZIP_FL_ENC_UTF_8);
                if (index < 0) {
                    zip_source_free(src);
                }
            }
            INFO(e.name << ": " << zip_strerror(archive));
            REQUIRE(index >= 0);
            const auto i = static_cast<zip_uint64_t>(index);
            if (e.kind != Kind::folder) {
                REQUIRE(zip_set_file_compression(archive, i, e.deflate ? ZIP_CM_DEFLATE : ZIP_CM_STORE, 0) == 0);
            }
            if (e.kind == Kind::symlink) {
                REQUIRE(zip_file_set_external_attributes(archive, i, 0, ZIP_OPSYS_UNIX, 0120777U << 16) == 0);
            }
        }
        REQUIRE(zip_close(archive) == 0);
        REQUIRE(zip_source_open(out) == 0);
        REQUIRE(zip_source_seek(out, 0, SEEK_END) == 0);
        const zip_int64_t size = zip_source_tell(out);
        REQUIRE(size > 0);
        REQUIRE(zip_source_seek(out, 0, SEEK_SET) == 0);
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        REQUIRE(zip_source_read(out, bytes.data(), bytes.size()) == size);
        zip_source_close(out);
        zip_source_free(out);
        return bytes;
    }

    void write(const fs::path& path) const {
        const auto bytes = build();
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }

private:
    struct Entry {
        std::string name;
        std::string data;  // stays alive until zip_close (libzip reads the buffers then)
        bool deflate;
        Kind kind;
    };
    std::deque<Entry> entries_;
};

// Unique folder below the current directory (the build folder under ctest), removed at the end of the test.
class ModTempDir {
public:
    explicit ModTempDir(std::string_view name) {
        static std::atomic<int> counter{0};
        // Per process: ctest runs the cases in parallel as separate processes, and `counter` alone would collide.
        path_ = unique_root("mods-test-tmp", fs::current_path()) / std::format("{}-{}", name, counter++);
        fs::remove_all(path_);
        fs::create_directories(path_);
    }
    ModTempDir(const ModTempDir&) = delete;
    ModTempDir& operator=(const ModTempDir&) = delete;
    ModTempDir(ModTempDir&&) = delete;
    ModTempDir& operator=(ModTempDir&&) = delete;
    ~ModTempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    [[nodiscard]] const fs::path& path() const noexcept { return path_; }

private:
    fs::path path_;
};

inline void write_text(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    file << text;
    REQUIRE(file.good());
}

// True when some error of the package names `file` and contains `text`.
inline bool has_error(const mods::Package& p, std::string_view file, std::string_view text) {
    for (const auto& e : p.errors) {
        if (e.file == file && e.message.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

inline std::string errors_text(const mods::Package& p) {
    std::string out;
    for (const auto& e : p.errors) {
        out += e.to_string() + "\n";
    }
    return out;
}

}  // namespace oa4::test
