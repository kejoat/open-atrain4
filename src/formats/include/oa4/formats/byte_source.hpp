#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace oa4::formats {

// Random-access, read-only byte container with 64-bit offsets (files > 4 GiB are fine). Reads are all-or-nothing:
// a request outside [0, size()) throws FormatError. Implementations are thread-safe.
class ByteSource {
public:
    ByteSource() = default;
    ByteSource(const ByteSource&) = delete;
    ByteSource& operator=(const ByteSource&) = delete;
    virtual ~ByteSource() = default;

    [[nodiscard]] virtual std::uint64_t size() const noexcept = 0;
    // Name used in error messages (file path or a test label).
    [[nodiscard]] virtual const std::string& name() const noexcept = 0;
    virtual void read(std::uint64_t offset, std::span<std::uint8_t> out) const = 0;

    [[nodiscard]] std::vector<std::uint8_t> read_vector(std::uint64_t offset, std::size_t count) const;
};

class FileSource final : public ByteSource {
public:
    explicit FileSource(const std::filesystem::path& path);
    [[nodiscard]] std::uint64_t size() const noexcept override { return size_; }
    [[nodiscard]] const std::string& name() const noexcept override { return name_; }
    void read(std::uint64_t offset, std::span<std::uint8_t> out) const override;

private:
    std::string name_;
    std::uint64_t size_ = 0;
    mutable std::mutex mutex_;
    mutable std::ifstream stream_;
};

class MemorySource final : public ByteSource {
public:
    MemorySource(std::string name, std::vector<std::uint8_t> bytes)
        : name_(std::move(name)), bytes_(std::move(bytes)) {}
    [[nodiscard]] std::uint64_t size() const noexcept override { return bytes_.size(); }
    [[nodiscard]] const std::string& name() const noexcept override { return name_; }
    void read(std::uint64_t offset, std::span<std::uint8_t> out) const override;

private:
    std::string name_;
    std::vector<std::uint8_t> bytes_;
};

}  // namespace oa4::formats
