#pragma once
#include "skeet/anti_aim/config.hpp"
#include "skeet/anti_aim/extra_settings.hpp"

namespace skeet::anti_aim {
// Values match the condition selector. Speed uses horizontal velocity, before
// anti-aim micro movement; crouching takes priority over slow walk.
std::size_t builder_condition(bool grounded, bool crouching, bool slow_walk,
                              float horizontal_speed) noexcept;
// Modifier/body extras layered on the stock jitter and body solvers.
struct BuilderExtras {
    bool manual_ways = false, range = false, add_yaw = false, relative_xway = false;
    std::array<std::int32_t, 8> ways{};
    std::int32_t range_min = 0, range_max = 0, add_left = 0, add_right = 0;
    std::int32_t irregularity = 0, delay = 1;
    std::int32_t body_side = 0, body_left = 0, body_right = 0; // 0 Default, 1 Side-based, 2 Auto
};
struct BuilderConfig {
    GlobalConfig global;
    Config config;
    std::int32_t jitter_ways = 3;
    BuilderExtras extras;
};
// Slot whose builder values apply: the condition when its override is set, else Global (0).
std::size_t builder_slot(const AntiAimExtraSettings&, std::size_t condition) noexcept;
BuilderExtras resolve_builder_extras(const AntiAimExtraSettings&, std::size_t slot) noexcept;
BuilderConfig resolve_builder_config(const GlobalConfig&, const Config&,
                                     const AntiAimExtraSettings&, std::size_t condition) noexcept;
// Defensive snap settings for the active condition, independent of Override
// global. A condition set to Default uses Global's snap (Air-crouching Default
// tries In-air first); Off/Custom on a condition always apply.
struct DefensiveSnapConfig {
    bool enabled = false;
    std::int32_t pitch_mode = 0, pitch_min = -45, pitch_max = -45; // None/Switch/Random/Spin
    std::int32_t yaw_mode = 0, yaw_degree = 180;                    // None/Switch/Random/Spin
};
DefensiveSnapConfig resolve_defensive_snap(const AntiAimExtraSettings&,
                                           std::size_t condition) noexcept;
struct DefensiveTriggerInputs {
    bool peek_assist = false;
    bool reload_pressed = false;
    bool recently_hit = false;
    float height_delta = 0.0f;
    bool on_shot = false;
};
bool defensive_triggers_met(std::uint32_t mask, const DefensiveTriggerInputs&) noexcept;
} // namespace skeet::anti_aim
