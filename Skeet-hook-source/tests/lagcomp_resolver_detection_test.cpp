#include "skeet/client/player_state.hpp"
#include "skeet/lagcomp/history_resolver_update.hpp"
#include "skeet/movement/engine_collision.hpp"
#include "skeet/rage/engine_ballistics.hpp"
#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <limits>

namespace {
using namespace skeet;
using namespace skeet::lagcomp;

constexpr float interval = 1.0f / 64.0f;

void duration_requires_consecutive_samples() {
    LagTimeline packets{};
    ResolverDetectionState state{};
    state.field_a6 = 8;
    ResolverDetectionInput input{16, interval, 55.0f, 0.0f, 80.0f, packets};
    assert(!update_resolver_detection(state, input));
    assert(state.field_a6 == 0);
    assert(state.yaw_duration_1c0 == 0 && state.pitch_duration_178 == 0);

    for (int sample = 0; sample < 8; ++sample) {
        input.observed_yaw_1ac = 50.0f + sample;
        input.pitch = 10.0f;
        assert(!update_resolver_detection(state, input));
    }
    input.observed_yaw_1ac = 0.0f;
    input.pitch = 80.0f;
    assert(!update_resolver_detection(state, input));

    for (int sample = 0; sample < 8; ++sample) {
        input.previous_yaw_118 = -input.previous_yaw_118;
        input.pitch = -input.pitch;
        assert(!update_resolver_detection(state, input));
        assert(state.yaw_duration_1c0 == 0 && state.pitch_duration_178 == 0);
    }
    assert(!update_resolver_detection(state, input));
    assert(state.yaw_duration_1c0 == 0.25f && state.pitch_duration_178 == 0.25f);

    packets.packet_count = 1;
    packets.packets[0].field_00 = 100;
    packets.packets[0].field_18 = 103;
    input.simulation_ticks = 1;
    assert(update_resolver_detection(state, input));
    assert(state.yaw_duration_1c0 == 0 && state.pitch_duration_178 == 0);
    assert(state.yaw_direction == 0 && state.pitch_direction == 0);

    input.simulation_ticks = 16;
    assert(update_resolver_detection(state, input));
    assert(state.yaw_duration_1c0 == 0 && state.pitch_duration_178 == 0);
    assert(update_resolver_detection(state, input));
    assert(state.yaw_duration_1c0 == 0.25f && state.pitch_duration_178 == 0.25f);
    input.simulation_ticks = 0;
    assert(update_resolver_detection(state, input));
    assert(state.yaw_duration_1c0 == 0 && state.pitch_duration_178 == 0);
    assert(state.yaw_direction == 0 && state.pitch_direction == 0);
}

void sustained_detection_seeds_attempts(float yaw, float pitch, std::uint8_t expected,
                                        bool has_feedback = false) {
    LagTimeline packets{};
    ResolverDetectionState state{};
    state.enabled = has_feedback;
    state.field_a6 = has_feedback ? 1 : 0;
    state.selection = {{0, 2, 1, 0}, 3};
    const ResolverDetectionInput input{16, interval, yaw, 0.0f, pitch, packets};
    for (int sample = 0; sample < 5; ++sample)
        assert(update_resolver_detection(state, input) == has_feedback);
    assert(update_resolver_detection(state, input));
    if (expected) {
        assert(state.selection.attempt_by_mode[1] == expected);
        assert(state.selection.attempt_by_mode[2] == expected);
        assert(state.selection.status == 0);
    } else {
        assert(state.selection.attempt_by_mode[1] == 2);
        assert(state.selection.attempt_by_mode[2] == 1);
        assert(state.selection.status == 3);
    }
}

std::int32_t __thiscall player_index(void*) {
    return 1;
}

void history_resolver_applies_flick_side() {
    client::NativePlayerStateLayout native{};
    client::PlayerState owner(native);
    LagRecord previous{};
    previous.header.player_history_1ac = std::bit_cast<std::uint32_t>(179.0f);
    owner.history = {0, 1, {&previous}};
    native.reference_yaw = -179.0f;
    native.flags = client::inline_feedback_active;
    native.resolver_slots[1].attempt = 1;
    native.resolver_slots[2].attempt = 2;

    struct Player {
        std::byte padding[8];
        void** networkable;
        Vector angles;
        float lower_body_yaw;
        Vector velocity;
    } player{};
    std::array<void*, 11> networkable{};
    networkable[10] = reinterpret_cast<void*>(&player_index);
    player.networkable = networkable.data();
    std::array<float, 0x84 / sizeof(float)> animation_state{};
    auto& animation_yaw = animation_state.back();

    void* null = nullptr;
    void* const* local_time = nullptr;
    void* const* filter = nullptr;
    const std::int32_t* command = nullptr;
    const std::int32_t frame = 0, selected = -1;
    const std::uint8_t enabled = 1, shot_angles = 1;
    const float now = 0.0f;
    float animation_time = 0.0f;
    const EntityNetvars offsets{.eye_angles = offsetof(Player, angles),
                                .field_a2a8247f = offsetof(Player, lower_body_yaw),
                                .velocity = offsetof(Player, velocity)};
    const EntityStateRuntime entity{offsets, null,    null,    interval, interval, frame,  frame,
                                    command, command, nullptr, nullptr,  nullptr,  nullptr};
    const HistoryRecordingConfiguration configuration{nullptr, nullptr, &enabled, 0, nullptr};
    client::PlayerStateCache players;
    EngineMovementCollision collision({null, null, filter});
    std::uint32_t update_flags = 0;
    const HistoryVelocityReconstructionBindings velocity{
        players, collision, null,        interval, {},      {null, null, null, null, null, null},
        nullptr, nullptr,   nullptr,     nullptr,  nullptr, nullptr,
        nullptr, nullptr,   update_flags};
    const engine::NativeOffsetGlobals offset_globals{};
    const players::State adjustments{};
    const EngineBreakableFunction breakable = nullptr;
    EngineBallistics penetration({null, null, null, null, null, null, command, filter, filter,
                                  offset_globals, adjustments, null, null, breakable, null, null});
    const resolver_runtime::EnvironmentEngine environment{nullptr, nullptr,     nullptr,
                                                          nullptr, penetration, {}};
    const animation::AnimationUpdateEngine animation{};
    const std::vector<HistoryEvaluation> pending_shots;
    HistoryResolverScratch scratch{};
    std::array<std::uint8_t, 0x40> table{};
    const HistoryResolverUpdateBindings bindings{
        entity,   configuration, table.data(), selected, local_time,    now, animation_time,
        frame,    shot_angles,   nullptr,      {},       pending_shots, {},  null,
        velocity, animation,     environment};
    LagTimeline timeline{};
    timeline.packet_count = 2;
    timeline.packets[1].field_00 = 150;
    timeline.packets[0].field_18 = 160;

    const auto update = [&](std::int32_t tick) {
        timeline.packets[0].field_00 = tick;
        return update_history_resolver(
            owner, &player, animation_state.data(), {}, {tick, tick, 0}, -1, update_flags,
            {0, 20.0f, 1.0f, 0x20, newest_packet_simulation_rollback(timeline)}, scratch, bindings);
    };
    assert(!update(151).defensive_flick); // A delayed packet still advanced simulation.
    assert(newest_packet_timing_discontinuity(timeline));
    assert(native.flags == client::inline_feedback_active && animation_yaw == 0.0f);
    assert(!update(149).defensive_flick);
    assert(native.flags == client::inline_feedback_active && animation_yaw == 0.0f);
    native.reference_yaw = 164.0f;
    assert(!update(148).defensive_flick); // The 15-degree boundary belongs to ordinary selection.
    native.reference_yaw = -179.0f;
    assert(update(148).defensive_flick);
    assert(native.flags == (client::inline_feedback_active | client::resolver_yaw_side_flag));
    assert(native.resolver_index == 1 && animation_yaw == 161.0f);
    assert(owner.resolver_detection.last_applied_angle == std::uint16_t(161 * 65536 / 360));
    assert(native.resolver_slots[1].attempt == 1 && native.resolver_slots[2].attempt == 2);

    timeline.packets[1].field_00 = 148;
    assert(!update(148).defensive_flick);
    assert(native.flags & client::resolver_yaw_side_flag);
    update_flags = 4u;
    assert(!update(146).defensive_flick);
    assert(native.flags & client::resolver_yaw_side_flag);
    update_flags = 0;
    native.reference_yaw = std::numeric_limits<float>::quiet_NaN();
    assert(!update(146).defensive_flick);
    assert(native.flags & client::resolver_yaw_side_flag);
    native.reference_yaw = -179.0f;
    assert(update(146).defensive_flick);
    assert(native.flags == client::inline_feedback_active);
    assert(native.resolver_index == 2 && animation_yaw == -159.0f);

    table[0x26] = 1;
    native.flags = client::resolver_yaw_side_flag;
    native.shared_yaw = native.reference_yaw;
    assert(!update(149).defensive_flick);
    assert(native.flags == (client::inline_feedback_active | client::resolver_yaw_side_flag));
    assert(native.resolver_status == 3 && animation_yaw == -179.0f);
}
} // namespace

int main() {
    duration_requires_consecutive_samples();
    sustained_detection_seeds_attempts(60.0f, 0.0f, 0);
    sustained_detection_seeds_attempts(-61.0f, 0.0f, 1);
    sustained_detection_seeds_attempts(90.0f, 0.0f, 1);
    sustained_detection_seeds_attempts(91.0f, 0.0f, 2);
    sustained_detection_seeds_attempts(-91.0f, 0.0f, 2);
    sustained_detection_seeds_attempts(5.0f, -80.0f, 0);
    sustained_detection_seeds_attempts(91.0f, 0.0f, 0, true);
    history_resolver_applies_flick_side();
}
