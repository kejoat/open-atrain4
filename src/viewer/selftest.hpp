#pragma once
// `--selftest-load-all`: loads every asset of a data folder through the readers; no window, no audio.
#include <filesystem>
#include <string>
#include <vector>

namespace oa4::viewer {

// Prints a summary per asset type and every failure to stdout; returns 0 when everything loaded. With `mods_dir`,
// the mods there (or the `enable` list, in that order) are loaded and their replacements counted (M8.5).
[[nodiscard]] int run_selftest_command(const std::filesystem::path& data_folder,
                                       const std::filesystem::path& mods_dir = {},
                                       const std::vector<std::string>& enable = {});

}  // namespace oa4::viewer
