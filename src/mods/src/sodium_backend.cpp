// The game's SignatureBackend: libsodium (owner decision D12, docs/design/mod-index.md section 9), the library minisign
// itself is built on, so the verification is the reference behaviour.
#include <sodium.h>

#include "oa4/core/log.hpp"
#include "oa4/mods/minisign.hpp"

namespace oa4::mods {

namespace {

class SodiumBackend final : public SignatureBackend {
public:
    [[nodiscard]] Blake2b512 blake2b512(std::span<const std::uint8_t> data) const override {
        static_assert(crypto_generichash_BYTES_MAX == std::tuple_size_v<Blake2b512>);
        Blake2b512 out{};
        // Unkeyed BLAKE2b-512, as minisign's prehashed ("ED") mode.
        crypto_generichash(out.data(), out.size(), data.data(), data.size(), nullptr, 0);
        return out;
    }

    [[nodiscard]] bool ed25519_verify(const Ed25519Signature& signature, std::span<const std::uint8_t> message,
                                      const Ed25519PublicKey& key) const override {
        static_assert(crypto_sign_BYTES == std::tuple_size_v<Ed25519Signature>);
        static_assert(crypto_sign_PUBLICKEYBYTES == std::tuple_size_v<Ed25519PublicKey>);
        return crypto_sign_verify_detached(signature.data(), message.data(), message.size(), key.data()) == 0;
    }
};

}  // namespace

const SignatureBackend* default_signature_backend() noexcept {
    // sodium_init() is thread-safe and may be called again; the static runs it once.
    static const bool ready = [] {
        if (sodium_init() < 0) {
            OA4_LOG_ERROR("mods", "libsodium could not be initialised; mod index signatures cannot be checked");
            return false;
        }
        return true;
    }();
    static const SodiumBackend backend;
    return ready ? &backend : nullptr;
}

}  // namespace oa4::mods
