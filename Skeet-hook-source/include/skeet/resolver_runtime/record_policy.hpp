#pragma once
#include "policy.hpp"
#include "attempts.hpp"
#include "build_validation.hpp"
#include "skeet/lagcomp/records.hpp"
#include <bit>

namespace skeet::resolver_runtime {
// Commit yaw, body pose and matrices together after the engine has built every
// hypothesis. Animation publication may have changed the native movement pose.
inline bool apply_record_decision(RecordedDecision& cached, lagcomp::LagRecord& record) noexcept {
    auto& d = cached.decision;
    if (!cached.settings.active() || !d.applied || cached.tick != record.header.simulation_tick ||
        cached.receive_tick != record.header.receive_tick) return false;
    const auto reject = [&] {
        d.applied = d.trackable = false; d.reason = "hypothesis-build-failed";
        return false;
    };
    if (d.attempt >= 3 || record.header.resolver_index < 1 || record.header.resolver_index > 2 ||
        (record.header.flags & 0x84u) != 0x84u) return reject();
    const auto& variant = record.alternatives[yaw_variant_index(std::uint8_t(d.attempt))];
    if (!std::isfinite(std::bit_cast<float>(variant.state[0])) ||
        !std::isfinite(std::bit_cast<float>(variant.state[1])) ||
        !complete_hitbox_matrices(19, variant.matrices)) return reject();
    select_yaw_variant(record, std::uint8_t(d.attempt));
    d.yaw = record.header.animation_yaw;
    return true;
}
} // namespace skeet::resolver_runtime
