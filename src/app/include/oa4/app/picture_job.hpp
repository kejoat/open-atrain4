#pragma once
// BESSERE BILDER (issue #125): the BMP button writes the whole map as a true-colour picture. The picture is drawn and
// encoded on a worker thread so the game keeps running; the app polls percent() for the label on the button and
// take() for the result.
//
//   PictureJob job(std::move(input));           // starts at once
//   ... each frame: job.percent(), job.finished() -> job.take()
//
// The worker owns everything it reads (a copy of the map, the graphics and tables in a MapRenderKit, the palette, the
// HD sprites): the game's renderer and map keep changing under the player's hands.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "oa4/content/image_export.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/world/game_tables.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::app {

// What a renderer of its own needs (MapRenderer keeps a reference to the graphics): copies of the painter's.
struct MapRenderKit {
    render::MapGraphics graphics;
    world::GameTables tables;
};

struct PictureInput {
    std::shared_ptr<const MapRenderKit> kit;
    world::MapData map;
    formats::Palette palette;               // the palette on screen now
    std::optional<render::HdSpriteSet> hd;  // HD art of `scale` (its `reference` is set to `reference` below)
    formats::Palette reference;             // what the true-colour art is anchored to
    std::int32_t scale = 1;
    content::ImageFormat format = content::ImageFormat::png;
    std::filesystem::path file;
};

struct PictureResult {
    bool ok = false;
    std::filesystem::path file;
    std::string error;  // when !ok
    std::int32_t width = 0;
    std::int32_t height = 0;
};

// The synchronous work of the job (also what the tests call): renders, encodes and writes `input.file`. `percent`
// receives 0..100, `cancel` is polled between bands. Never throws.
[[nodiscard]] PictureResult make_map_picture(PictureInput& input, std::atomic<int>& percent,
                                             const std::atomic<bool>& cancel) noexcept;

// "20261207-143005" (local time).
[[nodiscard]] std::string picture_time_stamp(std::chrono::system_clock::time_point when);
// dir / "A4MAP-<stamp>.<EXT>"; "-2", "-3" ... before the extension while the file exists, so nothing is overwritten.
[[nodiscard]] std::filesystem::path unique_picture_path(const std::filesystem::path& dir, std::string_view stamp,
                                                        content::ImageFormat format);

class PictureJob {
public:
    explicit PictureJob(PictureInput input);
    PictureJob(const PictureJob&) = delete;
    PictureJob& operator=(const PictureJob&) = delete;
    PictureJob(PictureJob&&) = delete;
    PictureJob& operator=(PictureJob&&) = delete;
    ~PictureJob();  // cancels and waits

    [[nodiscard]] int percent() const noexcept { return state_->percent.load(); }
    [[nodiscard]] bool finished() const noexcept { return state_->done.load(); }
    // After finished(): the result (once).
    [[nodiscard]] PictureResult take();

private:
    struct State {
        std::atomic<int> percent{0};
        std::atomic<bool> done{false};
        std::atomic<bool> cancel{false};
        PictureResult result;
    };
    std::shared_ptr<State> state_ = std::make_shared<State>();
    std::thread worker_;  // last: started after everything it uses exists
};

}  // namespace oa4::app
