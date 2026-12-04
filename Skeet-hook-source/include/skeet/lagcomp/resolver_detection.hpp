#pragma once
#include "timeline.hpp"
#include "skeet/resolver_runtime/attempts.hpp"

namespace skeet::lagcomp {
struct ResolverDetectionState {
    bool enabled; // per-player table+6
    float yaw_duration_1c0;
    float pitch_duration_178;
    std::uint16_t field_a6;
    resolver_runtime::SelectionState selection;
    std::int8_t yaw_direction = 0;
    std::int8_t pitch_direction = 0;
    std::uint16_t last_applied_angle = 0; // yaw in 16-bit turn units
};
struct ResolverDetectionInput {
    std::int32_t simulation_ticks;
    float interval;
    float previous_yaw_118;
    float observed_yaw_1ac;
    float pitch;
    const LagTimeline& packets;
};
// Complete4334D33C. Only the most recent packet is inspected.
bool newest_packet_timing_discontinuity(const LagTimeline&) noexcept;
bool newest_packet_simulation_rollback(const LagTimeline&) noexcept;
// Same-direction yaw or pitch evidence must repeat before timing starts.
// Packet timing can still enable the resolver without seeding an attempt.
bool update_resolver_detection(ResolverDetectionState&, const ResolverDetectionInput&) noexcept;
} // namespace skeet::lagcomp
