#pragma once
// Document::run and Document::try_command dispatch of the M9.7 editor-only commands (transport.cpp). They work on a
// Network so the dry run can use a copy.
#include "oa4/editor/document.hpp"
#include "oa4/editor/transport_commands.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::editor::detail {

Result run_transport(const SetPortal& e, sim::transport::Network& net);
Result run_transport(const SetTrackPiece& e, sim::transport::Network& net);
Result run_transport(const SetStopName& e, sim::transport::Network& net);
Result run_transport(const RepairJunctions& e, sim::transport::Network& net);

}  // namespace oa4::editor::detail
