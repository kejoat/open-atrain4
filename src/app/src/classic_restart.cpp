#include "oa4/app/classic_restart.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace oa4::app {

std::vector<std::string> classic_restart_arguments(std::span<const std::string> args) {
    // Options that start, press or end something once: the restarted run begins on the title screen.
    constexpr std::array<std::string_view, 9> kOneShot{"--new-game", "--load",      "--save-slot",
                                                       "--press",    "--shot",      "--frames",
                                                       "--replay",   "--replay-at", "--bench-frames"};
    constexpr std::array<std::string_view, 2> kAdded{"--classic", "--no-intro"};
    std::vector<std::string> out;
    out.reserve(args.size() + kAdded.size());
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (std::ranges::find(kAdded, a) != kAdded.end() ||
            a == "--reset-settings") {  // the restart keeps the new settings
            continue;
        }
        if (std::ranges::find(kOneShot, a) != kOneShot.end()) {
            ++i;  // "--opt value": the value goes too
            continue;
        }
        const auto eq = a.find('=');
        if (eq != std::string_view::npos && std::ranges::find(kOneShot, a.substr(0, eq)) != kOneShot.end()) {
            continue;
        }
        out.emplace_back(a);
    }
    out.insert(out.end(), kAdded.begin(), kAdded.end());
    return out;
}

}  // namespace oa4::app
