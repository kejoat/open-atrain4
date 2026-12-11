// --bench-json (#440): the report's numbers and the JSON layout scripts/bench-display.py relies on.
#include "oa4/app/bench_report.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>

using oa4::app::BenchContext;
using oa4::app::BenchFrame;
using oa4::app::BenchLog;
using Catch::Matchers::ContainsSubstring;

TEST_CASE("bench: statistics use nearest-rank p95", "[app][bench]") {
    std::vector<double> v;
    for (int i = 1; i <= 100; ++i) {
        v.push_back(static_cast<double>(i));
    }
    const auto s = oa4::app::bench_stat(v);
    CHECK(s.avg == 50.5);
    CHECK(s.p95 == 95.0);
    CHECK(s.max == 100.0);
    const auto none = oa4::app::bench_stat({});
    CHECK(none.avg == 0.0);
    CHECK(none.max == 0.0);
}

TEST_CASE("bench: JSON has the schema, the run and every part", "[app][bench]") {
    BenchLog log;
    for (int i = 0; i < 12; ++i) {
        log.add({.convert = 1.0, .upload = 0.5, .draw = i < 2 ? 100.0 : 2.0, .present = 3.0, .total = 4.0});
    }
    BenchContext c;
    c.version = "1.2.3";
    c.renderer = "gpu";
    c.gpu_driver = "vulkan";
    c.gpu_synced = true;
    c.effect = "crt \"x\"";
    c.window_w = 3840;
    c.window_h = 2160;
    c.canvas_w = 1280;
    c.canvas_h = 720;
    c.scale = 3;
    c.dest_w = 3840;
    c.dest_h = 2160;
    const std::string j = log.json(c, 2);  // two warm-up frames (the 100 ms ones) are left out
    CHECK_THAT(j, ContainsSubstring("\"schema\":1,"));
    CHECK_THAT(j, ContainsSubstring("\"renderer\":\"gpu\",\"gpu_driver\":\"vulkan\",\"gpu_synced\":true"));
    CHECK_THAT(j, ContainsSubstring("\"effect\":\"crt \\\"x\\\"\""));
    CHECK_THAT(j, ContainsSubstring("\"window\":[3840,2160],\"canvas\":[1280,720],\"scale\":3,\"dest\":[3840,2160]"));
    CHECK_THAT(j, ContainsSubstring("\"frames\":10,\"warmup\":2,"));
    CHECK_THAT(j, ContainsSubstring("\"draw\":{\"avg\":2.0000,\"p95\":2.0000,\"max\":2.0000}"));
    for (const char* part : {"sim", "map", "ui", "convert", "upload", "draw", "present", "total"}) {
        CHECK_THAT(j, ContainsSubstring(std::string{"\""} + part + "\":{\"avg\":"));
    }
    CHECK(j.back() == '\n');
}

TEST_CASE("bench: the text report keeps every frame and an empty log is safe", "[app][bench]") {
    BenchLog log;
    BenchContext c;
    CHECK_THAT(log.text(c), ContainsSubstring("bench: 0 frames"));
    CHECK_THAT(log.json(c, 30), ContainsSubstring("\"frames\":0,\"warmup\":0,"));
    log.add({.draw = 4.0, .total = 6.0});
    CHECK_THAT(log.text(c), ContainsSubstring("draw"));
    CHECK_THAT(log.text(c), ContainsSubstring("6.000"));
}
