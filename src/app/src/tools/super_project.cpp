// Super Projects HGV / Schwebebahn: tools 25 / 26, windows 55 / 56 (ui.md 16.5). Package G2c; the sim
// command super_project_start is declared and refused (not_specified) until the RE of the 5051 dialog.
#include "../windows/factories.hpp"

namespace oa4::app::factory {

std::unique_ptr<GameWindow> super_project(const WindowEntry& entry) {
    return factory::tool_session(entry);
}

}  // namespace oa4::app::factory
