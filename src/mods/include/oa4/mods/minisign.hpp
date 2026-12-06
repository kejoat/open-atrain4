#pragma once
// minisign signatures of the mod index (design docs/design/mod-index.md section 4): the public key and signature
// file formats, and verification through a SignatureBackend (Ed25519 + BLAKE2b-512).
//
// The backend of the game is libsodium (owner decision D12, sodium_backend.cpp); verification fails closed when it is
// missing. Tests may inject their own backend.

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace oa4::mods {

using MinisignKeyId = std::array<std::uint8_t, 8>;
using Ed25519PublicKey = std::array<std::uint8_t, 32>;
using Ed25519Signature = std::array<std::uint8_t, 64>;
using Blake2b512 = std::array<std::uint8_t, 64>;

inline constexpr std::size_t kMaxSignatureFileBytes = 4096;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct MinisignPublicKey {
    MinisignKeyId key_id{};
    Ed25519PublicKey key{};
};

struct MinisignSignature {
    MinisignKeyId key_id{};
    Ed25519Signature signature{};         // over BLAKE2b-512 of the file ("ED", prehashed)
    std::string trusted_comment{};        // without "trusted comment: "
    Ed25519Signature global_signature{};  // over signature || trusted_comment
};
// NOLINTEND(readability-redundant-member-init)

// The primitives minisign needs. Implementations must be constant-time where it matters (libsodium is, D12).
class SignatureBackend {
public:
    SignatureBackend() = default;
    SignatureBackend(const SignatureBackend&) = delete;
    SignatureBackend& operator=(const SignatureBackend&) = delete;
    SignatureBackend(SignatureBackend&&) = delete;
    SignatureBackend& operator=(SignatureBackend&&) = delete;
    virtual ~SignatureBackend() = default;

    [[nodiscard]] virtual Blake2b512 blake2b512(std::span<const std::uint8_t> data) const = 0;
    [[nodiscard]] virtual bool ed25519_verify(const Ed25519Signature& signature, std::span<const std::uint8_t> message,
                                              const Ed25519PublicKey& key) const = 0;
};

// libsodium (D12); nullptr only when sodium_init() failed (then every index is refused).
[[nodiscard]] const SignatureBackend* default_signature_backend() noexcept;

// The trusted public keys built into the game (design 4.3). Empty: nothing is hosted (D4).
[[nodiscard]] std::span<const MinisignPublicKey> builtin_index_keys() noexcept;

// A .pub file ("untrusted comment: ..." + base64 line) or just its base64 line. nullopt with `error`.
[[nodiscard]] std::optional<MinisignPublicKey> parse_minisign_public_key(std::string_view text, std::string& error);
// A .minisig file (four lines). Only the prehashed "ED" algorithm is accepted.
[[nodiscard]] std::optional<MinisignSignature> parse_minisign_signature(std::string_view text, std::string& error);

// The files' text (LF line ends), e.g. for tests and tools.
[[nodiscard]] std::string format_minisign_public_key(const MinisignPublicKey& key, std::string_view comment);
[[nodiscard]] std::string format_minisign_signature(const MinisignSignature& sig, std::string_view comment);

// "8A3F...": the key id as minisign prints it (upper-case hex of the little-endian 64-bit number).
[[nodiscard]] std::string key_id_text(const MinisignKeyId& id);

// Checks `sig` over `data` (design 4.1 steps 2-4): key id among `keys`, signature over BLAKE2b-512(data), global
// signature over signature || trusted comment, and the trusted comment names `file_name` ("file:<name>" token).
// Returns the reason on failure; nullopt = valid.
[[nodiscard]] std::optional<std::string> verify_minisign(std::span<const std::uint8_t> data,
                                                         const MinisignSignature& sig,
                                                         std::span<const MinisignPublicKey> keys,
                                                         const SignatureBackend* backend, std::string_view file_name);

// The value of a "<name>:<value>" field of a trusted comment (fields are separated by spaces or tabs, as minisign
// writes "timestamp:<t>\tfile:<name>"); nullopt when the field is absent. The first field of that name counts.
[[nodiscard]] std::optional<std::string> trusted_comment_field(std::string_view comment, std::string_view name);

// Base64 (RFC 4648, with padding); used for the minisign lines.
[[nodiscard]] std::string base64_encode(std::span<const std::uint8_t> data);
[[nodiscard]] std::optional<std::string> base64_decode(std::string_view text);

}  // namespace oa4::mods
