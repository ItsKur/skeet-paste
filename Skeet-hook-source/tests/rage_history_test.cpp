#include "skeet/lagcomp/matrix_interpolation.hpp"
#include "skeet/lagcomp/record_validity.hpp"
#include "skeet/rage/acquisition.hpp"
#include "skeet/rage/record_candidates.hpp"
#include "skeet/rage/targeting.hpp"
#include "skeet/lagcomp/history.hpp"
#include <cassert>
#include <cmath>
#include <cstring>

namespace {
using namespace skeet;
using namespace skeet::lagcomp;

constexpr float interval = 1.0f / 64.0f;

std::int32_t __thiscall target_index(void*) {
    return 1;
}

void history_candidates_and_lookup() {
    client::NativePlayerStateLayout native{};
    client::PlayerState target(native);
    LagRecord duplicate{}, newest{}, boundary{}, older{};
    duplicate.header.simulation_tick = newest.header.simulation_tick = 155;
    duplicate.header.flags = 0x104;
    newest.header.flags = 4;
    boundary.header.simulation_tick = 153;
    boundary.header.flags = 0x204;
    older.header.simulation_tick = 151;
    older.header.flags = 4;
    target.history = {31, 4, {&newest, &boundary, &older}};
    target.history.records[31] = &duplicate;

    client::CommandFrame frame{};
    frame.weapon_kind_124 = 1;
    frame.field_d4 = 160;
    const std::int32_t command_tick = 160;
    std::memcpy(frame.fields_144.data(), &command_tick, sizeof command_tick);
    std::array<void*, 11> network_table{};
    network_table[10] = reinterpret_cast<void*>(target_index);
    std::array<void*, 3> player{};
    player[2] = network_table.data();
    std::array<std::byte, 0x34> convar{};
    auto* parent = convar.data();
    const auto enabled = std::uint32_t(reinterpret_cast<std::uintptr_t>(parent)) ^ 1U;
    std::memcpy(convar.data() + 0x1c, &parent, sizeof parent);
    std::memcpy(convar.data() + 0x30, &enabled, sizeof enabled);
    const rage::RecordCandidateBindings bindings{convar.data(), nullptr, 2.5f, interval,
                                                 interval,      0.0f,    200,  std::nullopt};
    const auto candidates =
        rage::collect_target_record_ticks(frame, player.data(), target, 5, bindings);
    assert((candidates == std::vector<std::int32_t>{155, 153}));
    assert(!record_precedes_discontinuity(target.history, 153));
    assert(record_precedes_discontinuity(target.history, 151));

    rage::TargetLagRecordHistory view{
        {}, target.history.first, target.history.count, target.history.records};
    LagRecord selected{};
    std::uint32_t flags = 0;
    assert(rage::prepare_target_record_copy(view, 155, interval, 0, selected, flags).source ==
           &newest);
    assert(rage::prepare_target_record_copy(view, 151, interval, 0, selected, flags).source ==
           &boundary);
}

void retains_flick_endpoint() {
    LagRecord old{}, received{};
    old.header.simulation_tick = 150;
    old.header.eye_pitch = -89.0f;
    old.header.flags = received.header.flags = 0x84;
    received.header.simulation_tick = 155;
    received.header.eye_pitch = 89.0f;
    received.header.field_00 = 1;
    received.matrices[0].rows[2][3] = 65.0f;
    received.alternatives[0].matrices[0].rows[2][3] = 66.0f;
    auto selected = received;
    std::uint32_t flags = 0;
    const RotationMath rotation{std::sin, std::cos, std::acos, std::atan2};
    assert(interpolate_history_record(selected, received, old, 155 * interval, interval, {}, flags,
                                      rotation) == 1.0f);
    assert(!flags && selected.header.field_00 == 1);
    assert(selected.matrices[0].rows[2][3] == 65.0f);
    assert(selected.alternatives[0].matrices[0].rows[2][3] == 66.0f);

    old.header.eye_pitch = received.header.eye_pitch;
    old.header.player_history_1ac = std::bit_cast<std::uint32_t>(-90.0f);
    assert(interpolate_history_record(selected, received, old, 155 * interval, interval, {}, flags,
                                      rotation) == 1.0f);
    assert(!flags && selected.header.field_00 == 1);
}

void replays_only_from_matching_sample() {
    LagRecord previous{};
    previous.header.flags = 4;
    previous.header.simulation_tick = 150;
    previous.header.eye_pitch = -89.0f;
    previous.header.player_history_1ac = std::bit_cast<std::uint32_t>(179.0f);
    const RecordRing history{0, 1, {&previous}};
    const Vector pitch_flick{89.0f, -179.0f, 0.0f};
    const Vector yaw_flick{-89.0f, 0.0f, 0.0f};
    const Vector yaw_wrap{-89.0f, -179.0f, 0.0f};
    assert(history_replay_angles(history, 150, pitch_flick) == record_eye_angles(previous.header));
    assert(history_replay_angles(history, 150, yaw_flick) == record_eye_angles(previous.header));
    assert(history_replay_angles(history, 150, yaw_wrap) == yaw_wrap);
    assert(history_replay_angles(history, 149, pitch_flick) == pitch_flick);
    previous.header.flags = 0x200;
    assert(history_replay_angles(history, 150, pitch_flick) == pitch_flick);
}

void rejects_history_during_observed_rollback() {
    client::NativePlayerStateLayout native{};
    client::CommandFrame frame{};
    LagRecord newest{};
    newest.header.simulation_tick = 155;
    const RecordRing history{0, 1, {&newest}};
    const std::int32_t last_update = 160;
    auto* bytes = reinterpret_cast<std::byte*>(&native);
    float simulation = 151 * interval;
    std::memcpy(bytes + 0x168, &last_update, sizeof last_update);
    std::memcpy(bytes + 0x110, &simulation, sizeof simulation);
    assert(rage::target_history_is_usable(native, history, frame, 1, interval));
    native.flags = 0x200;
    assert(!rage::target_history_is_usable(native, history, frame, 1, interval));
    simulation = 155 * interval;
    std::memcpy(bytes + 0x110, &simulation, sizeof simulation);
    assert(rage::target_history_is_usable(native, history, frame, 1, interval));
}

void rewinds_to_scanned_capture() {
    const HistoryTickTiming timing{2.5f, 0.05f, interval, interval, 200, 160, 0};
    LagRecord selected{};
    selected.header.flags = 4;
    selected.header.simulation_tick = 153;
    assert(captured_rewind_tick(selected, 155, 157, timing) == 153);
    assert(captured_rewind_tick(selected, 151, 157, timing) == 153);
    assert(captured_rewind_tick(selected, 155, 153, timing) == 153);
    selected.header.simulation_tick = 139;
    assert(!captured_rewind_tick(selected, 155, 157, timing));
    assert(captured_rewind_tick(selected, 155, 139, timing) == 155);
}
} // namespace

// Server admits tick*interval within +-0.2s of (now - delay). Generation (record_candidates.cpp
// candidate_window: ceil+1/floor-1) must stay inside the history window, which stays inside it.
void window_boundaries_stay_server_valid() {
    for (const float interval : {1.0f / 64.0f, 1.0f / 128.0f})
        for (const float offset : {-0.5f, 0.0f, 0.5f}) {
            const float delay = 0.05f;
            const float now = (1000.0f + offset) * interval + 0.2f + delay;
            const auto window = skeet::lagcomp::history_tick_window(
                {now, delay, 0.0f, interval, 1000, 100000, 0});
            const float low = (now - delay - 0.2f) / interval, high = (now - delay + 0.2f) / interval;
            const auto valid_first = std::int32_t(std::ceil(low)), valid_last = std::int32_t(std::floor(high));
            const auto proposed_first = valid_first + 1, proposed_last = valid_last - 1;
            assert(valid_first <= window.first && window.first <= proposed_first);
            assert(proposed_last <= window.last && window.last <= valid_last);
        }
}

int main() {
    window_boundaries_stay_server_valid();
    history_candidates_and_lookup();
    retains_flick_endpoint();
    replays_only_from_matching_sample();
    rejects_history_during_observed_rollback();
    rewinds_to_scanned_capture();
}
