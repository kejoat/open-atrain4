# sim: the deterministic game simulation (clock, RNG, economy, bank). Depends on core only: no SDL, no rendering, no
# file formats. Map/city/vehicle models of later milestones plug in through oa4/sim/world.hpp.
openA4_add_module(sim
    SOURCES
        src/bank.cpp
        src/clock.cpp
        src/economy.cpp
        src/game_state.cpp
        src/rng.cpp
        src/simulation.cpp
        src/world.cpp
    DEPS oa4::core)
