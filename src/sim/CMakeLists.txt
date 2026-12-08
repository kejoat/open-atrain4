# sim: the deterministic game simulation (clock, RNG, economy, bank, transport, city/market). Depends on core only:
# no SDL, no rendering, no file formats. Map/city/vehicle models plug in through oa4/sim/world.hpp; the transport
# model of M6 (src/transport) and the city/market model of M7 (src/city) bring their own copies of the map layers and
# EXE tables, filled by the caller.
openA4_add_module(sim
    SOURCES
        src/bank.cpp
        src/clock.cpp
        src/currency.cpp
        src/commands/command.cpp
        src/commands/demolish.cpp
        src/commands/execute.cpp
        src/economy.cpp
        src/game_state.cpp
        src/mod_hooks.cpp
        src/rng.cpp
        src/rule_set.cpp
        src/rules.cpp
        src/simulation.cpp
        src/world.cpp
        src/city/buildings.cpp
        src/city/city_world.cpp
        src/city/detail.cpp
        src/city/goods.cpp
        src/city/growth.cpp
        src/city/land.cpp
        src/city/market.cpp
        src/city/news.cpp
        src/city/planes.cpp
        src/city/ships.cpp
        src/city/state.cpp
        src/city/subsidiaries.cpp
        src/city/tables.cpp
        src/city/trading.cpp
        src/transport/commerce.cpp
        src/transport/construction.cpp
        src/transport/diagram.cpp
        src/transport/map_layers.cpp
        src/transport/movement.cpp
        src/transport/network.cpp
        src/transport/portal.cpp
        src/transport/schedule.cpp
        src/transport/station_build.cpp
        src/transport/super_project.cpp
        src/transport/tables.cpp
        src/transport/track_build.cpp
        src/transport/transport_world.cpp
    DEPS oa4::core)
