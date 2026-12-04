#pragma once
// `--selftest-load-all`: loads every asset of a data folder through the readers; no window, no audio.
#include <filesystem>

namespace oa4::viewer {

// Prints a summary per asset type and every failure to stdout; returns 0 when everything loaded.
[[nodiscard]] int run_selftest_command(const std::filesystem::path& data_folder);

}  // namespace oa4::viewer
