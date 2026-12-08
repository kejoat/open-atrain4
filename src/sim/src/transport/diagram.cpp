#include "oa4/sim/transport/diagram.hpp"

#include "oa4/core/log.hpp"

// The diagram is the stop list of the schedule windows (one routine in the original, 3a59:02ea): this file only
// converts its rows. The trace itself lives in schedule.cpp, which the oracle compares byte for byte.
namespace oa4::sim::transport {

Diagram schedule_diagram(const Network& net, int hour, int sub_tick, unsigned slot) {
    Diagram d;
    if (!is_train_slot(slot) && !is_bus_slot(slot)) {
        OA4_LOG_ERROR("transport", "schedule_diagram: slot {} is not a train or bus (0..49, 52..61)", slot);
        d.status = -2;
        return d;
    }
    const StopList list = stop_list(net, slot, hour, sub_tick);
    for (int i = 0; i < list.count && i < static_cast<int>(kStopRows); ++i) {
        const StopRow& r = list.rows[static_cast<std::size_t>(i)];
        if (r.empty()) {
            break;
        }
        d.rows.push_back({.station = r.station,
                          .flags = r.flags,
                          .arrive = r.hour,
                          .depart = r.departure,
                          .platform = r.platform,
                          .direction = r.dir});
    }
    d.status = list.result;
    d.error = list.error;
    OA4_LOG_DEBUG("transport", "diagram slot {} at {}:{}: {} rows, status {}, error {}", slot, hour, sub_tick,
                  d.rows.size(), d.status, d.error);
    return d;
}

}  // namespace oa4::sim::transport
