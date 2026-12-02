#pragma once
#include <cstdint>

namespace skeet::network {
// Snapshot published after phase 1 mode selection and refreshed in phase 5.
struct TickShiftStatus {
    std::int32_t mode = 0; // 0 none, 1 double tap, 2 on shot, 3 fake peek
    bool charged = false;  // available >= limit
};
inline TickShiftStatus tick_shift_status{};
} // namespace skeet::network
