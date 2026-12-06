#pragma once
// KLASS. STARTEN / START CLASSIC (title menu, remake mode only; ui.md 5.3): openA4 starts again in Classic mode for
// one run, like a start with --classic. The stored settings stay as they are, so the next normal start is the remake
// again.
#include <span>
#include <string>
#include <vector>

namespace oa4::app {

// The arguments of the new run: this run's arguments (without argv[0]) minus the one-shot start options (--new-game,
// --load, --save-slot, --press, --shot, --frames, --bench-frames, as "--opt value" or "--opt=value"), minus earlier
// --classic / --no-intro, then --classic and --no-intro (the intro has played already). Everything else (--data,
// --user-dir, --log-level, ...) is kept in its order.
[[nodiscard]] std::vector<std::string> classic_restart_arguments(std::span<const std::string> args);

}  // namespace oa4::app
