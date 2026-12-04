#pragma once
#include <array>
#include <cstdint>
#include <limits>

namespace skeet::anti_aim {
// Neverlose "hidden" (defensive) angles, from the original core 0x414E5855..0x414E5EDD.
// Lua requests them each command; they are written only while the local tickbase is
// behind the highest networked tickbase, i.e. in ticks enemies cannot lag-compensate.
struct HiddenAngles {
    float pitch = 0.0f, yaw = 0.0f;
    bool pitch_set = false, yaw_set = false;
    std::int32_t max_tick_base = std::numeric_limits<std::int32_t>::min();
};
HiddenAngles& hidden_angles() noexcept;
// Running max of the networked tickbase (NL global 0x4250367C).
void note_networked_tick_base(HiddenAngles&, std::int32_t tick_base) noexcept;
bool in_defensive_window(const HiddenAngles&, std::int32_t tick_base) noexcept;
// Consumes the pending request. Yaw is an offset subtracted from the final yaw;
// pitch replaces it. The native flick supplies both angles when Lua made no request.
bool apply_hidden_angles(HiddenAngles&, std::array<float, 3>& angles, std::int32_t tick_base,
                         std::uint32_t buttons, bool defensive_flick = false) noexcept;
} // namespace skeet::anti_aim
