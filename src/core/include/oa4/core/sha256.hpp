#pragma once
// SHA-256 (FIPS 180-4), streaming. Used to identify editions and verify imported files (ADR 0004).
//
//   oa4::Sha256 h;
//   h.update(chunk1);
//   h.update(chunk2);
//   const std::string hex = oa4::to_hex(h.finish());

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace oa4 {

using Sha256Digest = std::array<std::uint8_t, 32>;

class Sha256 {
public:
    Sha256() noexcept { reset(); }

    void reset() noexcept;
    void update(std::span<const std::uint8_t> data) noexcept;
    void update(std::string_view text) noexcept;
    // Returns the digest and resets the object for the next message.
    [[nodiscard]] Sha256Digest finish() noexcept;

    // Bytes fed since the last reset.
    [[nodiscard]] std::uint64_t size() const noexcept { return total_; }

private:
    void block(const std::uint8_t* data) noexcept;

    std::array<std::uint32_t, 8> state_{};
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t buffered_ = 0;
    std::uint64_t total_ = 0;
};

// Lower-case hex string of the digest (64 characters).
[[nodiscard]] std::string to_hex(const Sha256Digest& digest);
// One-shot helper: lower-case hex SHA-256 of `data`.
[[nodiscard]] std::string sha256_hex(std::span<const std::uint8_t> data);
[[nodiscard]] std::string sha256_hex(std::string_view text);

}  // namespace oa4
