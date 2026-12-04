#include "skeet/lagcomp/resolver_detection.hpp"
#include "skeet/resolver.hpp"
#include <bit>
#include <cmath>

namespace skeet::lagcomp {
namespace {
float normalize(float value) noexcept {
    if (std::isnan(value))
        return 0.0f;
    if (std::fabs(value) > 180.0f) {
        const float turns = round_half_away_from_zero(std::fabs(value / 360.0f)) * 360.0f;
        value = value < 0.0f ? value + turns : value - turns;
    }
    return value;
}

void update_duration(float angle, float threshold, float elapsed, std::int8_t& direction,
                     float& duration) noexcept {
    std::int8_t current = 0;
    if (std::isfinite(angle) && std::fabs(angle) > threshold)
        current = angle > 0.0f ? 1 : -1;
    if (current && current == direction)
        duration += elapsed;
    else
        duration = 0.0f;
    direction = current;
}
}
bool newest_packet_timing_discontinuity(const LagTimeline& timeline) noexcept {
    if (!timeline.packet_count)
        return false;
    const auto& packet = timeline.packets[timeline.packet_head % 6u];
    const auto last = std::bit_cast<std::int32_t>(std::uint32_t(packet.field_18) - 1u);
    return packet.field_00 < last;
}
bool newest_packet_simulation_rollback(const LagTimeline& timeline) noexcept {
    if (timeline.packet_count < 2)
        return false;
    const auto head = timeline.packet_head % timeline.packets.size();
    const auto previous = (head + 1) % timeline.packets.size();
    return std::int64_t(timeline.packets[previous].field_00) - timeline.packets[head].field_00 > 1;
}
bool update_resolver_detection(ResolverDetectionState& state,
                               const ResolverDetectionInput& input) noexcept {
    const auto delta = normalize(input.previous_yaw_118 - input.observed_yaw_1ac);
    const float elapsed = float(input.simulation_ticks) * input.interval;
    if (input.simulation_ticks > 1 && std::isfinite(elapsed) && elapsed > 0.0f) {
        update_duration(delta, 40.0f, elapsed, state.yaw_direction, state.yaw_duration_1c0);
        update_duration(input.pitch, 70.0f, elapsed, state.pitch_direction,
                        state.pitch_duration_178);
    } else {
        state.yaw_duration_1c0 = state.pitch_duration_178 = 0.0f;
        state.yaw_direction = state.pitch_direction = 0;
    }
    if (state.yaw_duration_1c0 > 1.2f || state.pitch_duration_178 > 1.2f) {
        state.yaw_duration_1c0 = state.pitch_duration_178 = 0.0f;
        state.enabled = true;
        const auto magnitude = std::fabs(delta);
        if (!state.field_a6 && magnitude > 60.0f) {
            const std::uint8_t attempt = magnitude > 90.0f ? 2 : 1;
            state.selection.attempt_by_mode[1] = state.selection.attempt_by_mode[2] = attempt;
            state.selection.status = 0;
        }
    }
    if (input.simulation_ticks > 0 && newest_packet_timing_discontinuity(input.packets))
        state.enabled = true;
    if (!state.enabled)
        state.field_a6 = 0;
    return state.enabled;
}
} // namespace skeet::lagcomp
