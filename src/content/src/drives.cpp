#include "oa4/content/drives.hpp"

#include <fstream>
#include <sstream>
#include <string>

#include "oa4/core/log.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace oa4::content {

namespace {

// "\040" -> ' ' (mount points with spaces, /proc/self/mounts escapes space, tab, newline and backslash).
std::string unescape_mount(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '3' && s[i + 2] >= '0' &&
            s[i + 2] <= '7' && s[i + 3] >= '0' && s[i + 3] <= '7') {
            out.push_back(static_cast<char>(((s[i + 1] - '0') << 6) | ((s[i + 2] - '0') << 3) | (s[i + 3] - '0')));
            i += 3;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

#ifdef _WIN32
std::string to_utf8(const wchar_t* text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) {
        return {};
    }
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), n, nullptr, nullptr);
    out.pop_back();  // the terminating NUL
    return out;
}
#endif

}  // namespace

std::vector<OpticalDrive> parse_optical_mounts(std::string_view mounts) {
    std::vector<OpticalDrive> out;
    std::istringstream in{std::string{mounts}};
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        std::string device;
        std::string mount_point;
        std::string type;
        if (!(fields >> device >> mount_point >> type)) {
            continue;
        }
        if (type == "iso9660" || type == "udf") {
            out.push_back(
                {.root = std::filesystem::path(unescape_mount(mount_point)), .label = {}, .has_medium = true});
        }
    }
    return out;
}

std::vector<OpticalDrive> optical_drives() {
    std::vector<OpticalDrive> out;
#ifdef _WIN32
    // No "insert a disc" system dialogs for empty drives.
    DWORD old_mode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old_mode);
    const DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if ((mask & (DWORD{1} << static_cast<unsigned>(i))) == 0) {
            continue;
        }
        const std::wstring root{static_cast<wchar_t>(L'A' + i), L':', L'\\'};
        if (GetDriveTypeW(root.c_str()) != DRIVE_CDROM) {
            continue;
        }
        wchar_t label[MAX_PATH + 1] = {};
        const bool readable =
            GetVolumeInformationW(root.c_str(), label, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0) != 0;
        out.push_back({.root = std::filesystem::path(root),
                       .label = readable ? to_utf8(label) : std::string{},
                       .has_medium = readable});
    }
    SetThreadErrorMode(old_mode, nullptr);
#elif defined(__linux__)
    std::ifstream in("/proc/self/mounts");
    if (!in) {
        OA4_LOG_DEBUG("content", "optical drives: /proc/self/mounts not readable");
        return out;
    }
    std::ostringstream text;
    text << in.rdbuf();
    out = parse_optical_mounts(text.str());
    for (OpticalDrive& d : out) {
        d.label = d.root.filename().string();  // desktop mounts use the volume label as the folder name
    }
#endif
    for (const OpticalDrive& d : out) {
        OA4_LOG_DEBUG("content", "optical drive {} '{}' medium={}", d.root.string(), d.label, d.has_medium);
    }
    return out;
}

}  // namespace oa4::content
