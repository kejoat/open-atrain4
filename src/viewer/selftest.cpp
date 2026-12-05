#include "selftest.hpp"

#include <cstdio>
#include <exception>
#include <format>
#include <string>

#include "assets.hpp"
#include "data_set.hpp"
#include "mod_assets.hpp"
#include "oa4/core/log.hpp"

namespace oa4::viewer {

namespace {
void print(const std::string& text) {
    static_cast<void>(std::fwrite(text.data(), 1, text.size(), stdout));
}
}  // namespace

int run_selftest_command(const std::filesystem::path& data_folder, const std::filesystem::path& mods_dir,
                         const std::vector<std::string>& enable) {
    OA4_LOG_SCOPE("run_selftest_command", "folder={} mods={}", data_folder.string(), mods_dir.string());
    try {
        const DataSet data = DataSet::scan(data_folder);
        const auto mods = make_mod_assets(data, mods_dir, enable);
        const SelfTestReport report = run_selftest(data, mods.get());
        print(std::format("data folder: {} ({})\n", data_folder.string(), data.imported() ? "imported" : "plain"));
        for (const auto& row : report.rows) {
            print(std::format("{:<22} ok {:>4}  failed {:>3}\n", std::string{to_string(row.kind)}, row.ok, row.failed));
        }
        print(std::format("sprites: {} of 512 directory entries loaded (full + half size), {} non-empty\n",
                          report.sprites_loaded, report.sprites_non_empty));
        for (const std::string& f : report.failures) {
            print("FAILED " + f + "\n");
        }
        if (mods) {
            print(std::format("mods: {} loaded, {} replacement(s) used, {} rejected\n",
                              mods->mods().resolution().load_order.size(), report.mod_replacements,
                              report.mod_rejections));
        }
        const std::size_t failed = report.failed_total();
        print(std::format("{} failure(s)\n", failed));
        return failed == 0 ? 0 : 1;
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("viewer", "self test failed: {}", e.what());
        print(std::string{"self test failed: "} + e.what() + "\n");
        return 1;
    }
}

}  // namespace oa4::viewer
