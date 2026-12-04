#include "oa4/formats/byte_source.hpp"

#include <algorithm>
#include <limits>

#include "detail.hpp"

namespace oa4::formats {

namespace {

void check_range(const ByteSource& src, std::uint64_t offset, std::size_t count) {
    const std::uint64_t size = src.size();
    if (offset > size || count > size - offset) {
        detail::fail(src.name(), ": read of ", count, " bytes at offset ", detail::hex(offset),
                     " is outside the data (size ", size, ")");
    }
}

}  // namespace

std::vector<std::uint8_t> ByteSource::read_vector(std::uint64_t offset, std::size_t count) const {
    check_range(*this, offset, count);  // also guards the allocation against absurd sizes
    std::vector<std::uint8_t> v(count);
    read(offset, v);
    return v;
}

FileSource::FileSource(const std::filesystem::path& path) : name_(path.string()) {
    std::error_code ec;
    const auto sz = std::filesystem::file_size(path, ec);
    if (ec) {
        detail::fail(name_, ": cannot get file size: ", ec.message());
    }
    size_ = sz;
    stream_.open(path, std::ios::binary);
    if (!stream_) {
        detail::fail(name_, ": cannot open file for reading");
    }
}

void FileSource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
    check_range(*this, offset, out.size());
    if (out.empty()) {
        return;
    }
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max())) {
        detail::fail(name_, ": offset ", detail::hex(offset), " exceeds the supported file position range");
    }
    const std::scoped_lock lock(mutex_);
    stream_.clear();
    stream_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    stream_.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (!stream_ || static_cast<std::size_t>(stream_.gcount()) != out.size()) {
        detail::fail(name_, ": I/O error reading ", out.size(), " bytes at offset ", detail::hex(offset), " (got ",
                     stream_.gcount(), ")");
    }
}

void MemorySource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
    check_range(*this, offset, out.size());
    const auto first = bytes_.begin() + static_cast<std::ptrdiff_t>(offset);
    std::copy_n(first, out.size(), out.begin());
}

}  // namespace oa4::formats
