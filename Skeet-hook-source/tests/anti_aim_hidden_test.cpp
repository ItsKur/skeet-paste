#include "skeet/anti_aim/hidden_angles.hpp"
#include <cassert>

using namespace skeet::anti_aim;

int main() {
    HiddenAngles state;
    note_networked_tick_base(state, 1000);
    note_networked_tick_base(state, 990); // after a shift the networked tickbase falls back
    assert(state.max_tick_base == 1000);
    assert(!in_defensive_window(state, 998) && in_defensive_window(state, 997));

    std::array<float, 3> angles{89.0f, 170.0f, 0.0f};
    state.yaw_set = state.pitch_set = true;
    state.yaw = -45.0f;
    state.pitch = -89.0f;
    assert(apply_hidden_angles(state, angles, 990, 0));
    assert(angles[1] == -145.0f && angles[0] == -89.0f); // 170 - (-45) wraps to -145
    assert(!state.yaw_set && !state.pitch_set);         // consumed once

    angles = {89.0f, 170.0f, 0.0f};
    state.yaw_set = true;
    assert(!apply_hidden_angles(state, angles, 999, 0)); // lag-compensated tick: untouched
    assert(angles[1] == 170.0f && !state.yaw_set);
    state.yaw_set = true;
    assert(!apply_hidden_angles(state, angles, 990, 0x20U)); // holding IN_USE
    assert(angles[1] == 170.0f);

    angles = {0.0f, 170.0f, 0.0f};
    const auto base_angles = angles;
    assert(!apply_hidden_angles(state, angles, 990, 0));
    assert(!apply_hidden_angles(state, angles, 998, 0, true));
    assert(!apply_hidden_angles(state, angles, 990, 0x20u, true));
    assert(!apply_hidden_angles(state, angles, 990, 1u, true));
    assert(!apply_hidden_angles(state, angles, 990, 0x800u, true));
    assert(angles == base_angles);
    assert(apply_hidden_angles(state, angles, 990, 0, true));
    assert(angles[0] == 89.0f && angles[1] == -120.0f);

    angles = base_angles;
    state.pitch_set = true;
    assert(apply_hidden_angles(state, angles, 990, 0, true));
    assert(angles[0] == -89.0f && angles[1] == base_angles[1]);

    note_networked_tick_base(state, 10); // new map: restart the max
    assert(state.max_tick_base == 10 && !in_defensive_window(state, 10));
}
