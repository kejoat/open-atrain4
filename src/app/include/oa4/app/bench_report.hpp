#pragma once
// --bench-frames report (#440): per-frame times by part, as text and as JSON (--bench-json), so a tester can measure a
// weak machine and send the file. The JSON layout is stable ("schema": 1); scripts/bench-display.py reads it.
#include <cstdint>
#include <string>
#include <vector>

namespace oa4::app {

struct BenchFrame {
    double sim = 0;      // simulation ticks
    double map = 0;      // map view drawing (with magnification)
    double ui = 0;       // the rest of GameApp::frame: input, windows, frame pictures, cursor
    double convert = 0;  // 8-bit canvas -> RGBA (CPU palette conversion)
    double upload = 0;   // RGBA canvas -> texture (CPU copy; part of present)
    double draw = 0;     // scaling, effect passes, ImGui, GPU wait with a synced bench (part of present)
    double present = 0;  // upload + draw + the remaining bookkeeping of Window::present
    double total = 0;    // the whole frame without the pacer's wait
};

struct BenchStat {
    double avg = 0;
    double p95 = 0;
    double max = 0;
};

// Average, 95th percentile (nearest rank) and maximum; zeros for no samples.
[[nodiscard]] BenchStat bench_stat(std::vector<double> samples);

// What the run was, for the JSON's "run" object.
struct BenchContext {
    std::string version;
    std::string renderer;     // SDL render driver ("gpu", "direct3d11", "software", ...)
    std::string gpu_driver;   // behind "gpu"
    bool gpu_synced = false;  // the GPU was waited for every frame (draw = real GPU time)
    std::string effect;       // preset name or "off"
    bool effect_active = false;
    bool classic = false;
    int window_w = 0;
    int window_h = 0;
    int canvas_w = 0;
    int canvas_h = 0;
    int scale = 1;
    int dest_w = 0;
    int dest_h = 0;
    int speed = 0;
    bool hd_map = false;
    bool hd_pictures = false;
    std::uint64_t hd_pixels = 0;
};

class BenchLog {
public:
    void add(const BenchFrame& f) { frames_.push_back(f); }
    [[nodiscard]] std::size_t size() const noexcept { return frames_.size(); }
    // The frames to summarise: the first `skip` are warm-up (texture creation, caches) and left out.
    [[nodiscard]] BenchStat stat(double BenchFrame::* part, std::size_t skip = 0) const;

    // The human table printed by --bench-frames (all frames, as before).
    [[nodiscard]] std::string text(const BenchContext& c) const;
    // The JSON document of --bench-json: {"schema":1,"run":{...},"frames":n,"warmup":k,"parts":{"sim":{"avg":..}}}.
    [[nodiscard]] std::string json(const BenchContext& c, std::size_t warmup) const;

private:
    std::vector<BenchFrame> frames_;
};

}  // namespace oa4::app
