#include "oa4/mods/minisign.hpp"

#include <algorithm>
#include <format>
#include <vector>

namespace oa4::mods {

namespace {

constexpr std::string_view kUntrusted = "untrusted comment: ";
constexpr std::string_view kTrusted = "trusted comment: ";
constexpr std::string_view kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr std::size_t kPublicKeyBytes = 2 + 8 + 32;
constexpr std::size_t kSignatureBytes = 2 + 8 + 64;

// Lines without their "\n" / "\r\n"; a final line end is optional.
std::vector<std::string_view> split_lines(std::string_view text) {
    std::vector<std::string_view> lines;
    while (!text.empty()) {
        const auto nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        if (line.ends_with('\r')) {
            line.remove_suffix(1);
        }
        lines.push_back(line);
        if (nl == std::string_view::npos) {
            break;
        }
        text.remove_prefix(nl + 1);
    }
    return lines;
}

bool printable_line(std::string_view s) {
    // UTF-8 is fine in comments; control characters (except tab, which minisign uses between fields) are not.
    return std::ranges::none_of(s, [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return (u < 0x20 && c != '\t') || u == 0x7F;
    });
}

template <std::size_t N>
std::array<std::uint8_t, N> take(const std::string& bytes, std::size_t offset) {
    std::array<std::uint8_t, N> out{};
    std::copy_n(reinterpret_cast<const std::uint8_t*>(bytes.data()) + offset, N, out.begin());
    return out;
}

std::span<const std::uint8_t> as_bytes(std::string_view s) {
    return {reinterpret_cast<const std::uint8_t*>(s.data()), s.size()};
}

}  // namespace

std::span<const MinisignPublicKey> builtin_index_keys() noexcept {
    return {};  // D4: no hosting, no key
}

std::string base64_encode(std::span<const std::uint8_t> data) {
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < data.size(); i += 3) {
        const std::size_t n = std::min<std::size_t>(3, data.size() - i);
        std::uint32_t v = static_cast<std::uint32_t>(data[i]) << 16;
        if (n > 1) {
            v |= static_cast<std::uint32_t>(data[i + 1]) << 8;
        }
        if (n > 2) {
            v |= data[i + 2];
        }
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += n > 1 ? kAlphabet[(v >> 6) & 63] : '=';
        out += n > 2 ? kAlphabet[v & 63] : '=';
    }
    return out;
}

std::optional<std::string> base64_decode(std::string_view text) {
    if (text.size() % 4 != 0) {
        return std::nullopt;
    }
    std::string out;
    out.reserve(text.size() / 4 * 3);
    for (std::size_t i = 0; i < text.size(); i += 4) {
        std::uint32_t v = 0;
        int pad = 0;
        for (std::size_t k = 0; k < 4; ++k) {
            const char c = text[i + k];
            if (c == '=') {
                // Padding only at the end, at most two characters, and nothing after it.
                if (i + 4 != text.size() || k < 2) {
                    return std::nullopt;
                }
                ++pad;
                v <<= 6;
                continue;
            }
            if (pad != 0) {
                return std::nullopt;
            }
            const auto pos = kAlphabet.find(c);
            if (pos == std::string_view::npos) {
                return std::nullopt;
            }
            v = (v << 6) | static_cast<std::uint32_t>(pos);
        }
        out += static_cast<char>((v >> 16) & 0xFF);
        if (pad < 2) {
            out += static_cast<char>((v >> 8) & 0xFF);
        }
        if (pad < 1) {
            out += static_cast<char>(v & 0xFF);
        }
    }
    return out;
}

std::string key_id_text(const MinisignKeyId& id) {
    std::string out;
    for (auto it = id.rbegin(); it != id.rend(); ++it) {
        out += std::format("{:02X}", *it);
    }
    return out;
}

std::optional<MinisignPublicKey> parse_minisign_public_key(std::string_view text, std::string& error) {
    if (text.size() > kMaxSignatureFileBytes) {
        error = "public key file is too large";
        return std::nullopt;
    }
    auto lines = split_lines(text);
    if (lines.size() == 2 && lines[0].starts_with(kUntrusted)) {
        lines.erase(lines.begin());
    }
    if (lines.size() != 1) {
        error = "not a minisign public key (expected \"untrusted comment: ...\" and one base64 line)";
        return std::nullopt;
    }
    const auto raw = base64_decode(lines[0]);
    if (!raw || raw->size() != kPublicKeyBytes || raw->substr(0, 2) != "Ed") {
        error = "not a minisign Ed25519 public key (bad base64 line)";
        return std::nullopt;
    }
    return MinisignPublicKey{.key_id = take<8>(*raw, 2), .key = take<32>(*raw, 10)};
}

std::optional<MinisignSignature> parse_minisign_signature(std::string_view text, std::string& error) {
    if (text.size() > kMaxSignatureFileBytes) {
        error = std::format("signature file is larger than {} bytes", kMaxSignatureFileBytes);
        return std::nullopt;
    }
    const auto lines = split_lines(text);
    if (lines.size() != 4 || !lines[0].starts_with(kUntrusted) || !lines[2].starts_with(kTrusted)) {
        error =
            "not a minisign signature (expected four lines: untrusted comment, signature, trusted comment, "
            "global signature)";
        return std::nullopt;
    }
    const auto raw = base64_decode(lines[1]);
    if (!raw || raw->size() != kSignatureBytes) {
        error = "minisign signature line is not valid base64 of 74 bytes";
        return std::nullopt;
    }
    if (raw->substr(0, 2) != "ED") {
        error = raw->substr(0, 2) == "Ed" ? "legacy (non-prehashed) minisign signatures are not accepted; sign with a "
                                            "current minisign (default -H mode)"
                                          : "unknown minisign signature algorithm";
        return std::nullopt;
    }
    const std::string_view comment = lines[2].substr(kTrusted.size());
    if (!printable_line(comment)) {
        error = "trusted comment contains control characters";
        return std::nullopt;
    }
    const auto global = base64_decode(lines[3]);
    if (!global || global->size() != 64) {
        error = "minisign global signature line is not valid base64 of 64 bytes";
        return std::nullopt;
    }
    return MinisignSignature{.key_id = take<8>(*raw, 2),
                             .signature = take<64>(*raw, 10),
                             .trusted_comment = std::string{comment},
                             .global_signature = take<64>(*global, 0)};
}

std::string format_minisign_public_key(const MinisignPublicKey& key, std::string_view comment) {
    std::vector<std::uint8_t> raw{'E', 'd'};
    raw.insert(raw.end(), key.key_id.begin(), key.key_id.end());
    raw.insert(raw.end(), key.key.begin(), key.key.end());
    return std::format("{}{}\n{}\n", kUntrusted, comment, base64_encode(raw));
}

std::string format_minisign_signature(const MinisignSignature& sig, std::string_view comment) {
    std::vector<std::uint8_t> raw{'E', 'D'};
    raw.insert(raw.end(), sig.key_id.begin(), sig.key_id.end());
    raw.insert(raw.end(), sig.signature.begin(), sig.signature.end());
    return std::format("{}{}\n{}\n{}{}\n{}\n", kUntrusted, comment, base64_encode(raw), kTrusted, sig.trusted_comment,
                       base64_encode(sig.global_signature));
}

std::optional<std::string> verify_minisign(std::span<const std::uint8_t> data, const MinisignSignature& sig,
                                           std::span<const MinisignPublicKey> keys, const SignatureBackend* backend,
                                           std::string_view file_name) {
    if (backend == nullptr) {
        return "signature check not available (the crypto library could not be initialised)";
    }
    const auto key = std::ranges::find(keys, sig.key_id, &MinisignPublicKey::key_id);
    if (key == keys.end()) {
        return std::format("signed by an unknown key ({})", key_id_text(sig.key_id));
    }
    const Blake2b512 digest = backend->blake2b512(data);
    if (!backend->ed25519_verify(sig.signature, digest, key->key)) {
        return std::format("signature does not match the file (key {})", key_id_text(sig.key_id));
    }
    std::vector<std::uint8_t> global(sig.signature.begin(), sig.signature.end());
    const auto comment = as_bytes(sig.trusted_comment);
    global.insert(global.end(), comment.begin(), comment.end());
    if (!backend->ed25519_verify(sig.global_signature, global, key->key)) {
        return "the trusted comment of the signature was changed";
    }
    // The trusted comment is authenticated now; it must name this file so a signature of another file of the same
    // key cannot be replayed (fields are separated by tabs or spaces).
    const std::string wanted = std::format("file:{}", file_name);
    bool named = false;
    std::string_view rest = sig.trusted_comment;
    while (!rest.empty() && !named) {
        const auto end = rest.find_first_of(" \t");
        named = rest.substr(0, end) == wanted;
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    }
    if (!named) {
        return std::format("the signature is for another file (its trusted comment does not contain \"{}\")", wanted);
    }
    return std::nullopt;
}

std::optional<std::string> trusted_comment_field(std::string_view comment, std::string_view name) {
    while (!comment.empty()) {
        const auto end = comment.find_first_of(" \t");
        const std::string_view field = comment.substr(0, end);
        if (field.size() > name.size() && field.starts_with(name) && field[name.size()] == ':') {
            return std::string{field.substr(name.size() + 1)};
        }
        comment = end == std::string_view::npos ? std::string_view{} : comment.substr(end + 1);
    }
    return std::nullopt;
}

}  // namespace oa4::mods
