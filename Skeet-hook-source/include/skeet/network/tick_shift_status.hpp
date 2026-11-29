#pragma once
#include <cstdint>

namespace skeet::network {
// Snapshot of the tick-shift engine published once per processed command
// (phase5). Consumers in earlier phases see the previous command's state.
struct TickShiftStatus {
    std::int32_t mode = 0; // 0 none, 1 double tap, 2 on shot, 3 fake peek
    bool charged = false;  // available >= limit
};
inline TickShiftStatus tick_shift_status{};
} // namespace skeet::network
