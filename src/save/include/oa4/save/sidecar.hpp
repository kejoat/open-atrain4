#pragma once
// OPENA4.JSON: data the original's files have no place for (ADR 0006). The original never reads it. Unknown keys of
// newer releases are kept and written back unchanged, so an older release cannot destroy them.

#include <cstdint>
#include <string>
#include <string_view>

#include "oa4/save/json.hpp"

namespace oa4::save {

inline constexpr std::uint32_t kSidecarVersion = 1;  // bump with a migration step when the layout changes
inline constexpr std::string_view kSidecarFileName = "OPENA4.JSON";

struct Sidecar {
    std::uint32_t version = kSidecarVersion;  // save-format version of the writer
    std::string release;                      // release of the remake that wrote it ("" = unknown)
    bool vanilla = true;            // false: options or mods are active ("remake only" when not representable)
    Json options = Json::object();  // active rule options
    Json mods = Json::array();      // mods with versions and hashes (placeholder until M8)
    Json unknown = Json::object();  // top-level keys this release does not know, in source order

    // True when the file was written by a newer sidecar version (the caller warns, loading continues).
    [[nodiscard]] bool newer_than_supported() const noexcept { return version > kSidecarVersion; }

    // Throws formats::FormatError for malformed JSON or a top level that is not an object.
    [[nodiscard]] static Sidecar from_json_text(std::string_view text);
    [[nodiscard]] std::string to_json_text() const;
};

}  // namespace oa4::save
