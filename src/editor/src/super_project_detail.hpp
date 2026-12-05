#pragma once
// Document::run and Document::try_command dispatch of the Super Project commands (super_project.cpp). They work on a
// Network and a GameState so the dry run can use copies.
#include "oa4/editor/document.hpp"
#include "oa4/editor/super_project_commands.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::editor::detail {

Result run_super_project(const SetSuperProject& e, sim::transport::Network& net, sim::GameState& state);
Result run_super_project(const ClearSuperProject& e, sim::transport::Network& net, sim::GameState& state);

}  // namespace oa4::editor::detail
