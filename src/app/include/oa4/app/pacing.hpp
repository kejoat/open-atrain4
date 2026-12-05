#pragma once
// Real-time pace of the simulation by game speed ("Spieltakt", docs/spec/main-loop.md "Game speed"). The original has
// no clock: each tick spins (80 - speed) x 1000 empty loop passes, so its pace depends on the CPU. The remake uses the
// pace measured in the reference setup (DOSBox, 25,000 cycles: 44.2 ticks/s at speed 0, 87.6 at speed 40, several
// thousand at 80), fitted as a tick period of 220 + 280 x (80 - speed) microseconds: 22.6 ms (44.2/s) at 0, 11.4 ms
// (87.6/s) at 40, 0.22 ms (4,545/s) at 80. Speed never changes simulation results, only how many ticks run per second.
#include <cstdint>

namespace oa4::app {

[[nodiscard]] constexpr std::int64_t tick_period_us(int speed) noexcept {
    const int s = speed < 0 ? 0 : (speed > 80 ? 80 : speed);
    return 220 + 280 * static_cast<std::int64_t>(80 - s);
}

// Turns elapsed real time into a number of ticks; the remainder carries over to the next frame.
class TickPacer {
public:
    // Ticks due after `elapsed_us` more microseconds at `speed`, at most `max_ticks` (the rest of the time is
    // dropped, so a slow frame does not make the game race afterwards).
    [[nodiscard]] std::uint32_t advance(std::int64_t elapsed_us, int speed, std::uint32_t max_ticks) noexcept {
        const std::int64_t period = tick_period_us(speed);
        budget_us_ += elapsed_us < 0 ? 0 : elapsed_us;
        const std::int64_t due = budget_us_ / period;
        if (due > static_cast<std::int64_t>(max_ticks)) {
            budget_us_ = 0;
            return max_ticks;
        }
        budget_us_ -= due * period;
        return static_cast<std::uint32_t>(due);
    }
    void reset() noexcept { budget_us_ = 0; }

private:
    std::int64_t budget_us_ = 0;
};

}  // namespace oa4::app
