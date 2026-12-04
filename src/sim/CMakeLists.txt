# sim: the deterministic game simulation (clock, RNG, economy, bank, transport). Depends on core only: no SDL, no
# rendering, no file formats. Map/city/vehicle models plug in through oa4/sim/world.hpp; the transport model of M6
# (src/transport) brings its own copy of the map layers and EXE tables, filled by the caller.
openA4_add_module(sim
    SOURCES
        src/bank.cpp
        src/clock.cpp
        src/economy.cpp
        src/game_state.cpp
        src/rng.cpp
        src/simulation.cpp
        src/world.cpp
        src/transport/commerce.cpp
        src/transport/construction.cpp
        src/transport/map_layers.cpp
        src/transport/movement.cpp
        src/transport/network.cpp
        src/transport/tables.cpp
        src/transport/transport_world.cpp
    DEPS oa4::core)
