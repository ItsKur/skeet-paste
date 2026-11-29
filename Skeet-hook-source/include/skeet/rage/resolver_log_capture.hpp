#pragma once
#include "skeet/rage/resolver_log.hpp"
#include "skeet/rage/resolver_diagnostics.hpp"
#include "skeet/rage/shot_feedback.hpp"
#include <bit>

namespace skeet::rage {
inline void emit_resolver_log(const ResolverLogEntry& entry) noexcept {
    if (!diagnostic_active()) return;
    try {
        auto line = format_resolver_log(entry);
        if (line.empty()) { diagnostic("CAPTURE_ERROR",true,"stage=%s cause=format_failed",entry.stage); return; }
        if (!line.empty()) line.pop_back();
        diagnostic(entry.stage, true, "%s", line.c_str());
    } catch (...) { diagnostic("CAPTURE_ERROR", true, "stage=%s", entry.stage); }
}
inline ResolverLogEntry capture_resolver_log(const ShotRecordView& shot, const char* stage) noexcept {
    ResolverLogEntry e;
    e.stage = stage;
    e.id = std::bit_cast<std::int32_t>(shot.record.words[5]);
    e.original_command = std::bit_cast<std::int32_t>(shot.record.words[1]);
    e.command = shot.command(); e.target = shot.target();
    e.shot_time = shot.time(); e.now = e.shot_time;
    e.shot_tick = shot.shot_tick(); e.record_tick = shot.record_tick();
    e.flags = shot.flags(); e.shot_flags = shot.shot_flags();
    e.origin = shot.origin();
    e.chance = std::bit_cast<float>(shot.record.state.words[14]);
    e.inaccuracy = std::bit_cast<float>(shot.record.words[22]);
    e.spread = std::bit_cast<float>(shot.record.words[23]);
    const auto& header = shot.record.state.record.header;
    e.simulation_tick = header.simulation_tick; e.receive_tick = header.receive_tick;
    e.record_flags = header.flags; e.resolver_index = header.resolver_index;
    e.resolver_attempt = header.resolver_mode; e.resolver_state = header.resolver_state;
    e.target_origin = header.origin; e.velocity = header.velocity;

    return e;
}
} // namespace skeet::rage
