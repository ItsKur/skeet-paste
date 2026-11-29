#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace skeet::rage {
// Diagnostic snapshots only: never feed these values back into combat state.
struct ResolverLogEntry {
    const char* stage = "UNKNOWN";
    const char* source = "none";
    std::int32_t id = 0, original_command = 0, command = 0, target = 0;
    std::int32_t shot_tick = 0, record_tick = 0, simulation_tick = 0, receive_tick = 0;
    std::uint32_t flags = 0, shot_flags = 0, record_flags = 0, reason = UINT32_MAX;
    unsigned resolver_index = 0, resolver_attempt = 0, resolver_state = 0;
    int damage = 0, hitgroup = 0, impacts = 0, extrapolation_ticks = -1; // -1: not captured
    float now = 0, shot_time = 0, interval = 0, chance = 0, inaccuracy = 0, spread = 0;
    float lerp = 0;
    float correction_minimum = 0, correction_extra = 0;
    int maximum_unlag_ms = 0;
    std::array<float, 3> origin{}, actual_origin{}, direction{}, target_origin{}, velocity{};
    bool has_origin = false, has_direction = false, ray_tests_disabled = false, reworked = false;
    bool feedback_timing = false;
};
inline const char* resolver_log_reason(std::uint32_t reason) noexcept {
    constexpr const char* names[]{"unknown_or_resolver", "spread_or_obstruction", "prediction_error",
                                  "death", "weapon_state_changed", "lag_compensation"};
    return reason < 6 ? names[reason] : "none";
}
inline std::string format_resolver_log(const ResolverLogEntry& e) {
    std::array<char, 256> delta{};
    if (e.has_origin) {
        const float x = e.actual_origin[0] - e.origin[0];
        const float y = e.actual_origin[1] - e.origin[1];
        const float z = e.actual_origin[2] - e.origin[2];
        std::snprintf(delta.data(), delta.size(), "delta=%.3f,%.3f,%.3f dist=%.3f", x, y, z,
                      std::sqrt(x*x + y*y + z*z));
    } else
        std::snprintf(delta.data(), delta.size(), "delta=NA dist=NA");
    std::array<char, 3072> text{};
    const int count = std::snprintf(text.data(), text.size(),
        "[resolver-v1] %s id=%d orig_cmd=%d cmd=%d target=%d reason=%s reason_id=%u "
        "time=%.6f shot_time=%.6f age_ms=%.3f interval=%.6f "
        "shot_tick=%d record_tick=%d sim_tick=%d recv_tick=%d "
        "flags=%x shot_flags=%x record_flags=%x resolver=%u/%u state=%u "
        "source=%s impacts=%d origin_present=%d dir_present=%d extrap_ticks=%d "
        "origin=%.3f,%.3f,%.3f actual=%.3f,%.3f,%.3f %s "
        "dir=%.6f,%.6f,%.6f target_origin=%.3f,%.3f,%.3f vel=%.3f,%.3f,%.3f "
        "chance=%.6f inaccuracy=%.6f spread=%.6f "
        "feedback_timing=%d lerp=%.6f corr_min=%.6f corr_extra=%.6f unlag_ms=%d "
        "ray_disabled=%d rework=%d damage=%d hitgroup=%d\n",
        e.stage, e.id, e.original_command, e.command, e.target, resolver_log_reason(e.reason), e.reason,
        e.now, e.shot_time, (e.now-e.shot_time)*1000.0f, e.interval,
        e.shot_tick, e.record_tick, e.simulation_tick, e.receive_tick,
        e.flags, e.shot_flags, e.record_flags, e.resolver_index, e.resolver_attempt, e.resolver_state,
        e.source, e.impacts, int(e.has_origin), int(e.has_direction), e.extrapolation_ticks,
        e.origin[0], e.origin[1], e.origin[2], e.actual_origin[0], e.actual_origin[1], e.actual_origin[2], delta.data(),
        e.direction[0], e.direction[1], e.direction[2],
        e.target_origin[0], e.target_origin[1], e.target_origin[2], e.velocity[0], e.velocity[1], e.velocity[2],
        e.chance, e.inaccuracy, e.spread, int(e.feedback_timing), e.lerp,
        e.correction_minimum, e.correction_extra, e.maximum_unlag_ms,
        int(e.ray_tests_disabled), int(e.reworked), e.damage, e.hitgroup);
    return count > 0 && std::size_t(count) < text.size() ? std::string(text.data(), std::size_t(count)) : std::string{};
}
inline bool append_resolver_log(const ResolverLogEntry& entry,
                                const char* path = "skeet-resolver.log",
                                long limit = 8L * 1024L * 1024L) noexcept {
    // Per-event close flushes diagnostics even if the game subsequently exits.
    // Keep one previous segment; no per-frame IO or unbounded file growth.
    try {
        const auto line = format_resolver_log(entry);
        if (line.empty()) return false;
        auto* file = std::fopen(path, "ab");
        if (!file) return false;
        if (std::fseek(file, 0, SEEK_END) != 0) { std::fclose(file); return false; }
        const auto size = std::ftell(file);
        if (size < 0) { std::fclose(file); return false; }
        if (size > 0 && size >= limit) {
            std::fclose(file);
            const auto previous = std::string(path) + ".previous";
            std::remove(previous.c_str());
            if (std::rename(path, previous.c_str()) != 0) return false;
            file = std::fopen(path, "ab");
            if (!file) return false;
        }
        const bool written = std::fwrite(line.data(), 1, line.size(), file) == line.size();
        const bool closed = std::fclose(file) == 0;
        return written && closed;
    } catch (...) { return false; }
}
} // namespace skeet::rage
