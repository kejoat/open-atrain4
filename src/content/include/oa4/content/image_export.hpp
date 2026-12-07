#pragma once
// Picture files of the BMP button (issue #125, Modern): the format the player chose in Optionen (BILDFORMAT) and the
// writers for it. The original's own 8-bit BMP stays with the Classic path (app/windows/bmp_export.hpp); these write
// true-colour pictures from RGBA pixels:
//
//   write_picture("map.png", ImageFormat::png, w, h, rgba);
//
// BMP is written here (24 bit, bottom-up, rows padded to 4 bytes); PNG and JPEG come from stb_image_write (public
// domain / MIT, header only, no runtime dependency). The PNG writer of oa4::formats stores uncompressed, which is fine
// for the small pictures of the UI but not for a whole map (tens of megabytes); stb compresses.
#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace oa4::content {

enum class ImageFormat : std::uint8_t { bmp, png, jpg };

[[nodiscard]] constexpr ImageFormat next_format(ImageFormat f) noexcept {
    return f == ImageFormat::bmp ? ImageFormat::png : (f == ImageFormat::png ? ImageFormat::jpg : ImageFormat::bmp);
}
// "BMP" / "PNG" / "JPG": the label of the right panel button, also the extension (upper case, like the game's).
[[nodiscard]] constexpr std::string_view format_label(ImageFormat f) noexcept {
    return f == ImageFormat::bmp ? "BMP" : (f == ImageFormat::png ? "PNG" : "JPG");
}
// "bmp" / "png" / "jpg" for openA4.json; unknown text gives false.
[[nodiscard]] bool parse_format(std::string_view name, ImageFormat& out) noexcept;
[[nodiscard]] std::string_view format_key(ImageFormat f) noexcept;

inline constexpr int kJpegQuality = 92;

// The encoded file for `rgba` (width * height * 4 bytes, the alpha is ignored); empty when the size is 0, does not
// match the pixel count or the encoder fails.
[[nodiscard]] std::vector<std::uint8_t> encode_picture(ImageFormat format, std::uint32_t width, std::uint32_t height,
                                                       std::span<const std::uint8_t> rgba);

// encode_picture() into `file` (the folder is created). False with a WARN log (file, size, reason) on any failure; a
// half-written file is removed.
bool write_picture(const std::filesystem::path& file, ImageFormat format, std::uint32_t width, std::uint32_t height,
                   std::span<const std::uint8_t> rgba);

}  // namespace oa4::content
