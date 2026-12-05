// Super Project round trip with the original (SP.1 acceptance, local only; needs the player's game files):
//   A4_TEST_EXE=<_.EXE>  A4_TEST_SP_MAP=<MAP01 Berlin folder>  A4_TEST_SP_OUT=<folder>: new game, Schwebebahn pick
//     P (108, 0) with d = 5 (a free line on the Berlin start, L 4) and ACCEPT, three cells built, saved as <out>/SAV01;
//     the game then runs on to the completion and writes every head change with its date to <out>/remake.txt.
//   A4_TEST_SP_IN=<save folder written by the original>: loaded and run to the completion; head changes to
//     <out>/remake-from-original.txt.
// The DOSBox side (load SAV01, continue, save) is driven by local scripts; the logs are compared there.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include "oa4/app/session.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/sim/transport/super_project.hpp"
#include "oa4/world/exe_tables.hpp"

namespace {

namespace fs = std::filesystem;

std::string env(const char* name) {
    std::string out;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, name) == 0 && raw != nullptr) {
        out = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv(name)) {  // NOLINT(concurrency-mt-unsafe)
        out = v;
    }
#endif
    return out;
}

// Ticks until the Schwebebahn is finished (or `days` pass), writing each head change with its date.
void run_to_completion(oa4::app::GameSession& s, std::ofstream& log, int days) {
    const auto& r = s.state().super_projects[1];
    int hx = r.hx;
    int hy = r.hy;
    for (std::uint64_t t = 0; t < static_cast<std::uint64_t>(days) * oa4::sim::kTicksPerDay && r.state != 2; ++t) {
        (void)s.tick();
        if (r.hx != hx || r.hy != hy || r.state == 2) {
            hx = r.hx;
            hy = r.hy;
            const auto& st = s.state();
            log << std::format("{:02}-{:02} {:02}:{:03} wd {} state {} head ({},{})\n", st.month, st.day, st.hour,
                               st.sub_tick, st.weekday, r.state, hx, hy);
        }
    }
}

}  // namespace

TEST_CASE("super project round trip with the original (A4_TEST_SP_*)", "[app][real][project]") {
    const std::string exe = env("A4_TEST_EXE");
    const std::string out = env("A4_TEST_SP_OUT");
    if (exe.empty() || out.empty()) {
        SKIP("A4_TEST_EXE / A4_TEST_SP_OUT not set");
    }
    const oa4::world::GameTables tables = oa4::world::read_exe_tables(oa4::formats::FileSource(exe));
    fs::create_directories(out);
    if (const std::string map = env("A4_TEST_SP_MAP"); !map.empty()) {
        auto s = oa4::app::GameSession::new_game(fs::path(map), 1, &tables);
        REQUIRE(s != nullptr);
        auto& sim = s->simulation();
        REQUIRE(s->has_transport());
        const oa4::sim::cmd::Result pick =
            sim.execute_now(oa4::sim::cmd::SuperProjectPick{.project = 1, .flag = 1, .x = 108, .y = 0});
        INFO(oa4::sim::cmd::reason_name(pick.reason) << " L " << s->state().super_projects[1].level);
        REQUIRE(pick.ok());
        s->state().cash =
            500'000'000;  // like the trainer in the spec's DOSBox run: a long line costs more than the start
        const oa4::sim::cmd::Result accept = sim.execute_now(oa4::sim::cmd::SuperProjectStart{.project = 1});
        REQUIRE(accept.ok());
        const auto& r = s->state().super_projects[1];
        for (int guard = 0; guard < 40 * static_cast<int>(oa4::sim::kTicksPerDay) && r.hy < 9; ++guard) {
            (void)s->tick();
        }
        REQUIRE(r.state == 1);
        REQUIRE(r.hy == 9);
        REQUIRE(s->save(fs::path(out) / "SAV01").ok());
        std::ofstream log(fs::path(out) / "remake.txt");
        log << std::format("saved {:02}-{:02} {:02}:{:03} head ({},{}) L {} booked {} cash {}\n", s->state().month,
                           s->state().day, s->state().hour, s->state().sub_tick, r.hx, r.hy, r.level, accept.amount,
                           s->state().cash);
        run_to_completion(*s, log, 60);
        CHECK(r.state == 2);
        CHECK(s->network()->vehicles[51].model == 54);
    }
    if (const std::string in = env("A4_TEST_SP_IN"); !in.empty()) {
        auto s = oa4::app::GameSession::load(fs::path(in), &tables);
        REQUIRE(s != nullptr);
        std::ofstream log(fs::path(out) / "remake-from-original.txt");
        const auto& r = s->state().super_projects[1];
        log << std::format("loaded {:02}-{:02} {:02}:{:03} state {} head ({},{})\n", s->state().month, s->state().day,
                           s->state().hour, s->state().sub_tick, r.state, r.hx, r.hy);
        run_to_completion(*s, log, 60);
        CHECK(r.state == 2);
        CHECK(s->network()->vehicles[51].model == 54);
    }
}
