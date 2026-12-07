#include "oa4/app/app_icon.hpp"

#include <cstdint>
#include <format>
#include <span>
#include <utility>

#include "oa4/content/png_decode.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::app {

namespace detail {
std::span<const unsigned char> app_icon_png() noexcept;  // generated app_icon_png.cpp
}  // namespace detail

namespace {
constexpr std::uint32_t kIconSide = 128;
}  // namespace

render::Rgba32Image app_icon() {
    const std::span<const unsigned char> png = detail::app_icon_png();
    OA4_LOG_SCOPE("app_icon", "png={} bytes", png.size());
    content::DecodedPng decoded =
        content::decode_png(png, "app icon (assets/icon/openA4-128.png)", {.width = kIconSide, .height = kIconSide});
    if (!decoded.true_colour()) {
        throw formats::FormatError(
            std::format("app icon: colour type {} (expected RGB or RGBA)", static_cast<int>(decoded.color_type)));
    }
    return {.size = {.w = static_cast<std::int32_t>(kIconSide), .h = static_cast<std::int32_t>(kIconSide)},
            .bytes = std::move(decoded.rgba)};
}

}  // namespace oa4::app
