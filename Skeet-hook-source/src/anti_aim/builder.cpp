#include "skeet/anti_aim/builder.hpp"
#include <algorithm>

namespace skeet::anti_aim {
std::size_t builder_condition(bool grounded, bool crouching, bool slow_walk,
                              float speed) noexcept {
    if (!grounded) return crouching ? 5 : 4;
    if (crouching) return speed > 5.0f ? 7 : 6;
    if (speed <= 5.0f) return 1;
    return slow_walk ? 3 : 2;
}
BuilderConfig resolve_builder_config(const GlobalConfig& global, const Config& config,
                                     const AntiAimExtraSettings& settings,
                                     std::size_t condition) noexcept {
    BuilderConfig result{global, config, std::clamp(settings.jitter_ways.value, 2, 8),
                         resolve_builder_extras(settings, builder_slot(settings, condition))};
    if (condition == 0 || condition > 7)
        return result;
    // Edge yaw and freestanding stay global; the per-state flags only disable them,
    // independent of Override global.
    if (settings.builder_flags[0].value[condition] != 0)
        result.config.edge_yaw.value = 0;
    if (settings.builder_flags[1].value[condition] != 0)
        result.config.freestanding.value = 0;
    if (!settings.override_global.value[condition])
        return result;
    result.jitter_ways = std::clamp(settings.builder_values[8].value[condition], 2, 8);
    auto& g = result.global;
    auto& c = result.config;
    const auto number = [&](std::size_t i, int low, int high) {
        return std::clamp(settings.builder_values[i].value[condition], low, high);
    };
    g.pitch.value = number(0, 0, 6);
    c.custom_pitch.value = number(1, -89, 89);
    c.yaw_base.value = number(2, 0, 1);
    g.yaw.value = number(3, 0, 5);
    c.yaw_jitter.value = number(4, 0, 6);
    c.yaw_jitter_offset.value = number(5, -180, 180);
    g.body_yaw.value = number(6, 0, 3);
    c.roll.value = number(7, -45, 45);
    c.freestanding_body_yaw.value = settings.builder_flags[2].value[condition] != 0;
    for (std::size_t i = 0; i < c.yaw_offsets.value.size(); ++i)
        c.yaw_offsets.value[i] = std::clamp(settings.builder_yaw_offsets[i].value[condition], -180, 180);
    for (std::size_t i = 0; i < c.body_yaw_offsets.value.size(); ++i)
        c.body_yaw_offsets.value[i] = std::clamp(settings.builder_body_offsets[i].value[condition], -180, 180);
    return result;
}
std::size_t builder_slot(const AntiAimExtraSettings& settings, std::size_t condition) noexcept {
    return condition >= 1 && condition <= 7 && settings.override_global.value[condition]
               ? condition
               : 0;
}
BuilderExtras resolve_builder_extras(const AntiAimExtraSettings& settings,
                                     std::size_t slot) noexcept {
    BuilderExtras e;
    if (slot > 8)
        slot = 0;
    const auto flag = [&](std::size_t i) { return settings.builder_extra_flags[i].value[slot] != 0; };
    const auto number = [&](std::size_t i, int low, int high) {
        return std::clamp(settings.builder_extra_values[i].value[slot], low, high);
    };
    e.manual_ways = flag(0);
    e.range = flag(1);
    e.add_yaw = flag(2);
    e.relative_xway = flag(3);
    for (std::size_t i = 0; i < e.ways.size(); ++i)
        e.ways[i] = std::clamp(settings.builder_way_values[i].value[slot], -180, 180);
    e.range_min = number(0, -180, 180);
    e.range_max = number(1, -180, 180);
    e.add_left = number(2, -180, 180);
    e.add_right = number(3, -180, 180);
    e.irregularity = number(4, 0, 100);
    e.delay = number(5, 1, 17);
    e.body_side = number(6, 0, 2);
    e.body_left = number(7, -180, 180);
    e.body_right = number(8, -180, 180);
    return e;
}
DefensiveSnapConfig resolve_defensive_snap(const AntiAimExtraSettings& settings,
                                           std::size_t condition) noexcept {
    const auto& v = settings.defensive_values;
    // The snap combo is edited per condition independently of Override global:
    // Default (0) falls back to Global; Air-crouching Default uses In-air first
    // (jump-duck is the normal HvH jump).
    std::size_t slot = 0;
    if (condition >= 1 && condition <= 7) {
        if (v[0].value[condition] != 0)
            slot = condition;
        else if (condition == 5 && v[0].value[4] != 0)
            slot = 4;
    }
    DefensiveSnapConfig result;
    result.enabled = v[0].value[slot] == 2;
    if (!result.enabled)
        return result;
    result.pitch_mode = std::clamp(v[1].value[slot], 0, 3);
    result.pitch_min = std::clamp(v[2].value[slot], -89, 89);
    result.pitch_max = std::clamp(v[3].value[slot], -89, 89);
    result.yaw_mode = std::clamp(v[4].value[slot], 0, 3);
    result.yaw_degree = std::clamp(v[5].value[slot], 0, 360);
    return result;
}

bool defensive_triggers_met(std::uint32_t mask, const DefensiveTriggerInputs& input) noexcept {
    return mask == 0 || ((mask & 1u) && input.peek_assist) ||
           ((mask & 2u) && input.reload_pressed) || ((mask & 4u) && input.recently_hit) ||
           ((mask & 8u) && input.height_delta < -18.0f) ||
           ((mask & 16u) && input.height_delta > 18.0f) || ((mask & 32u) && input.on_shot);
}
} // namespace skeet::anti_aim
