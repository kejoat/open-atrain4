// Per-process scratch roots for tests. catch_discover_tests runs every test case as its own process and ctest runs
// them in parallel, so fixed folder names collide; the process id makes each root unique, and it is removed at exit.
#pragma once

#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace oa4::test {

namespace detail {
inline std::vector<std::filesystem::path>& roots() {
    static std::vector<std::filesystem::path> r;
    return r;
}
inline void remove_roots() {
    std::error_code ec;
    for (const auto& r : roots()) {
        std::filesystem::remove_all(r, ec);
    }
}
}  // namespace detail

// `<base>-<pid>` below `parent` (default: the system temp dir); removed when the process exits.
inline std::filesystem::path unique_root(const std::string& base, const std::filesystem::path& parent = {}) {
#ifdef _WIN32
    const long pid = _getpid();
#else
    const long pid = static_cast<long>(getpid());
#endif
    static std::mutex mutex;
    const std::scoped_lock lock(mutex);
    std::error_code ec;
    const std::filesystem::path base_dir = parent.empty() ? std::filesystem::temp_directory_path(ec) : parent;
    const std::filesystem::path root = base_dir / (base + "-" + std::to_string(pid));
    auto& r = detail::roots();
    if (r.empty()) {
        std::atexit(detail::remove_roots);
    }
    r.push_back(root);
    return root;
}

}  // namespace oa4::test
