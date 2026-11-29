#pragma once
#include "simulation.hpp"
#include "skeet/lagcomp/history.hpp"
#include <optional>

namespace skeet {

inline constexpr std::int32_t maximum_pose_extrapolation_ticks = 4;
// Airborne motion is ballistic (gravity is exact, air strafe is bounded), so a
// fakelagging jumper can be carried across a whole choke cycle. Callers still
// bound the result by query_command_budget.
inline constexpr std::int32_t maximum_airborne_pose_extrapolation_ticks = 16;

inline std::int32_t pose_extrapolation_limit(const lagcomp::LagRecordHeader& record) noexcept {
    return (record.player_flags & 1u) ? maximum_pose_extrapolation_ticks
                                      : maximum_airborne_pose_extrapolation_ticks;
}

// Largest recent simulation-tick gap between consecutive records (the target's
// choke step), clamped to [1, limit]. limit < 1 disables the clamp to 1.
inline std::int32_t predicted_choke_step(const lagcomp::RecordRing& ring, std::int32_t limit) noexcept {
    std::int64_t step = 1;
    for (std::uint32_t age = 1; age < ring.count && age <= 4; ++age) {
        const auto& newer = ring.at(age - 1).header;
        const auto& older = ring.at(age).header;
        const auto gap = std::int64_t(newer.simulation_tick) - older.simulation_tick;
        if (gap > step && gap < 64)
            step = gap;
        if (older.flags & 0x200u)
            break;
    }
    if (limit >= 1 && step > limit)
        step = limit;
    return std::int32_t(step);
}

// Receive-age allowance for shooting the newest (or a forecast of it) record:
// one choke step plus one tick of slack, clamped by the command budget. A
// non-choking target keeps the original allowance of 2.
inline std::int32_t record_freshness_allowance(const lagcomp::RecordRing& ring,
                                               std::int32_t limit) noexcept {
    const auto allowance = predicted_choke_step(ring, limit) + 1;
    const auto upper = limit > 2 ? limit : 2;
    return allowance < 2 ? 2 : allowance > upper ? upper : allowance;
}

std::optional<int> pose_receive_age(std::int32_t now, std::int32_t received,
                                    float receive_interval, float simulation_interval,
                                    std::int32_t limit = maximum_pose_extrapolation_ticks) noexcept;

struct ExtrapolatedMotion {
    MovementVector velocity_step;
    bool coast;
    bool braking = false;
};

std::optional<ExtrapolatedMotion> fit_extrapolated_motion(
    const lagcomp::RecordRing&, const MovementSimulationRules&, std::int32_t ticks) noexcept;

// Infer a command whose velocity change agrees with the recorded motion.
// Collision resolution takes place in the full movement tick afterwards.
bool extrapolated_motion_command(const MovementSimulation&, const ExtrapolatedMotion&,
                                const MovementPhysics&, UserCommand&, MovementAngles&) noexcept;

} // namespace skeet
