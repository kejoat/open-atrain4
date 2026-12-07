// The map picture job of BESSERE BILDER (app/picture_job.hpp).
#include "oa4/app/picture_job.hpp"

#include <ctime>
#include <exception>
#include <format>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/render/full_map.hpp"

namespace oa4::app {

PictureResult make_map_picture(PictureInput& input, std::atomic<int>& percent,
                               const std::atomic<bool>& cancel) noexcept {
    PictureResult result{.ok = false, .file = input.file, .error = {}, .width = 0, .height = 0};
    try {
        OA4_LOG_SCOPE("MapPicture", "file={} format={} scale={}", input.file.string(),
                      content::format_label(input.format), input.scale);
        if (!input.kit) {
            result.error = "no renderer available";
            return result;
        }
        if (input.hd) {
            input.hd->reference = &input.reference;  // the copy points at the job's own palette
        }
        render::MapRenderer renderer(input.kit->graphics, input.kit->tables);
        render::FullMapOptions options;
        options.hd = input.hd ? &*input.hd : nullptr;
        options.scale = input.scale;
        options.progress = [&percent, &cancel](int p) {
            percent.store(p);
            return !cancel.load();
        };
        std::optional<render::Rgba32Image> picture =
            render::render_full_map(renderer, input.map, input.palette, options);
        if (!picture) {
            result.error = "cancelled";
            return result;
        }
        result.width = picture->size.w;
        result.height = picture->size.h;
        if (!content::write_picture(input.file, input.format, static_cast<std::uint32_t>(picture->size.w),
                                    static_cast<std::uint32_t>(picture->size.h), picture->bytes)) {
            result.error = "the file could not be written";
            return result;
        }
        percent.store(100);
        result.ok = true;
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("app", "map picture {}: {}", input.file.string(), e.what());
        result.error = e.what();
    } catch (...) {
        OA4_LOG_ERROR("app", "map picture {}: unknown error", input.file.string());
        result.error = "unknown error";
    }
    return result;
}

std::string picture_time_stamp(std::chrono::system_clock::time_point when) {
    const std::time_t t = std::chrono::system_clock::to_time_t(when);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    return std::format("{:04}{:02}{:02}-{:02}{:02}{:02}", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                       local.tm_hour, local.tm_min, local.tm_sec);
}

std::filesystem::path unique_picture_path(const std::filesystem::path& dir, std::string_view stamp,
                                          content::ImageFormat format) {
    const std::string ext(content::format_label(format));
    std::error_code ec;
    for (int n = 1; n < 1000; ++n) {
        const std::string name =
            n == 1 ? std::format("A4MAP-{}.{}", stamp, ext) : std::format("A4MAP-{}-{}.{}", stamp, n, ext);
        const std::filesystem::path file = dir / name;
        if (!std::filesystem::exists(file, ec)) {
            return file;
        }
    }
    return dir / std::format("A4MAP-{}-x.{}", stamp, ext);
}

PictureJob::PictureJob(PictureInput input) {
    worker_ = std::thread([state = state_, in = std::move(input)]() mutable {
        PictureResult r = make_map_picture(in, state->percent, state->cancel);
        state->result = std::move(r);
        state->done.store(true);
    });
}

PictureJob::~PictureJob() {
    state_->cancel.store(true);
    if (worker_.joinable()) {
        worker_.join();
    }
}

PictureResult PictureJob::take() {
    return std::exchange(state_->result, PictureResult{});
}

}  // namespace oa4::app
