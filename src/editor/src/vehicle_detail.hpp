#pragma once
// Document::run and Document::try_command dispatch of the M9.8 editor-only commands (vehicle.cpp). They work on a
// command target so the dry run can use copies.
#include "oa4/editor/document.hpp"
#include "oa4/editor/vehicle_commands.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::editor::detail {

Result run_vehicle(const SetVehicleName& e, const sim::cmd::Target& t);
Result run_vehicle(const SetJunctionChoice& e, sim::transport::Network& net);

}  // namespace oa4::editor::detail
