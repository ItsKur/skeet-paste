#include "skeet/anti_aim/hidden_angles.hpp"
#include <cmath>

namespace skeet::anti_aim {
namespace {
float normalized(float angle) noexcept { // NL 0x41573C40 single pass
    angle = std::fmod(angle, 360.0f);
    if (angle > 180.0f)
        angle -= 360.0f;
    if (angle < -180.0f)
        angle += 360.0f;
    return angle;
}
} // namespace

HiddenAngles& hidden_angles() noexcept {
    static HiddenAngles state;
    return state;
}

void note_networked_tick_base(HiddenAngles& state, std::int32_t tick_base) noexcept {
    // shortcut: NL only ever raises the max; a large drop means a new map/session, so restart it.
    if (tick_base > state.max_tick_base || std::int64_t(tick_base) + 64 < state.max_tick_base)
        state.max_tick_base = tick_base;
}

bool in_defensive_window(const HiddenAngles& state, std::int32_t tick_base) noexcept {
    // shortcut: NL narrows the margin to 1 inside a post-shift counter window; we always use 2.
    return std::int64_t(tick_base) + 2 < state.max_tick_base;
}

bool apply_hidden_angles(HiddenAngles& state, std::array<float, 3>& angles,
                         std::int32_t tick_base, std::uint32_t buttons,
                         bool defensive_flick) noexcept {
    const bool requested = state.pitch_set || state.yaw_set;
    const bool flick = !requested && defensive_flick && !(buttons & 0x801u);
    const bool apply = (requested || flick) && !(buttons & 0x20u) &&
                       in_defensive_window(state, tick_base);
    if (apply && flick) {
        angles[0] = 89.0f;
        angles[1] = normalized(angles[1] + 70.0f);
    }
    if (apply && state.yaw_set)
        angles[1] = normalized(angles[1] - state.yaw);
    if (apply && state.pitch_set)
        angles[0] = normalized(state.pitch);
    state.pitch_set = state.yaw_set = false;
    return apply;
}
} // namespace skeet::anti_aim
