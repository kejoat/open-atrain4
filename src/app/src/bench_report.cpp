#include "oa4/app/bench_report.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <utility>

namespace oa4::app {

namespace {

constexpr std::array<std::pair<const char*, double BenchFrame::*>, 8> kParts{{{"sim", &BenchFrame::sim},
                                                                              {"map", &BenchFrame::map},
                                                                              {"ui", &BenchFrame::ui},
                                                                              {"convert", &BenchFrame::convert},
                                                                              {"upload", &BenchFrame::upload},
                                                                              {"draw", &BenchFrame::draw},
                                                                              {"present", &BenchFrame::present},
                                                                              {"total", &BenchFrame::total}}};

// JSON string with the escapes the run's text can need (names, versions); control characters become \u00XX.
std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (ch == '"' || ch == '\\') {
            out += '\\';
            out += ch;
        } else if (c < 0x20) {
            out += std::format("\\u{:04x}", c);
        } else {
            out += ch;
        }
    }
    return out + "\"";
}

}  // namespace

BenchStat bench_stat(std::vector<double> samples) {
    if (samples.empty()) {
        return {};
    }
    std::ranges::sort(samples);
    double sum = 0;
    for (const double x : samples) {
        sum += x;
    }
    const std::size_t p95 = std::min(samples.size() - 1, (samples.size() * 95 + 99) / 100 - 1);
    return {.avg = sum / static_cast<double>(samples.size()), .p95 = samples[p95], .max = samples.back()};
}

BenchStat BenchLog::stat(double BenchFrame::*part, std::size_t skip) const {
    std::vector<double> v;
    for (std::size_t i = std::min(skip, frames_.size()); i < frames_.size(); ++i) {
        v.push_back(frames_[i].*part);
    }
    return bench_stat(std::move(v));
}

std::string BenchLog::text(const BenchContext& c) const {
    std::string out = std::format("bench: {} frames, canvas {}x{} at zoom {} -> {}x{} pixels, game speed {}\n",
                                  frames_.size(), c.canvas_w, c.canvas_h, c.scale, c.dest_w, c.dest_h, c.speed);
    out += "part         avg ms    p95 ms    max ms\n";
    if (frames_.empty()) {
        return out;
    }
    for (const auto& [name, member] : kParts) {
        const BenchStat s = stat(member);
        out += std::format("{:<10} {:>8.3f}  {:>8.3f}  {:>8.3f}\n", name, s.avg, s.p95, s.max);
    }
    return out;
}

std::string BenchLog::json(const BenchContext& c, std::size_t warmup) const {
    const auto b = [](bool v) { return v ? "true" : "false"; };
    std::string out = std::format("{{\"schema\":1,\"run\":{{\"version\":{},\"renderer\":{},\"gpu_driver\":{},", quoted(c.version),
                                  quoted(c.renderer), quoted(c.gpu_driver));
    out += std::format("\"gpu_synced\":{},\"effect\":{},\"effect_active\":{},\"classic\":{},", b(c.gpu_synced),
                       quoted(c.effect), b(c.effect_active), b(c.classic));
    out += std::format("\"window\":[{},{}],\"canvas\":[{},{}],\"scale\":{},\"dest\":[{},{}],\"speed\":{},", c.window_w,
                       c.window_h, c.canvas_w, c.canvas_h, c.scale, c.dest_w, c.dest_h, c.speed);
    out += std::format("\"hd_map\":{},\"hd_pictures\":{},\"hd_pixels\":{}}},", b(c.hd_map), b(c.hd_pictures),
                       c.hd_pixels);
    const std::size_t skipped = std::min(warmup, frames_.size());
    out += std::format("\"frames\":{},\"warmup\":{},\"parts\":{{", frames_.size() - skipped, skipped);
    bool first = true;
    for (const auto& [name, member] : kParts) {
        const BenchStat s = stat(member, skipped);
        out += std::format("{}\"{}\":{{\"avg\":{:.4f},\"p95\":{:.4f},\"max\":{:.4f}}}", first ? "" : ",", name, s.avg,
                           s.p95, s.max);
        first = false;
    }
    return out + "}}\n";
}

}  // namespace oa4::app
