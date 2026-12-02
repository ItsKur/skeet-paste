#pragma once
#include "skeet/config.hpp"
#include "skeet/client/commands.hpp"
#include <limits>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace skeet::misc {
inline constexpr std::uint32_t restriction_test_hash = 0x9A020101u;
enum class RestrictionTest : std::int32_t {
    off,
    roll_45,
    nan_pitch,
    nan_yaw,
    duck_without_bullrush,
};
struct RestrictionTestConfig {
    IntegerConfig mode;
};
inline const char* restriction_test_name(int mode) noexcept {
    switch (static_cast<RestrictionTest>(mode)) {
    case RestrictionTest::off: return "off";
    case RestrictionTest::roll_45: return "roll_45_control";
    case RestrictionTest::nan_pitch: return "nan_pitch";
    case RestrictionTest::nan_yaw: return "nan_yaw";
    case RestrictionTest::duck_without_bullrush: return "duck_cycle_no_bullrush";
    default: return "unknown";
    }
}
struct RestrictionTestLogState {
    int mode = 0, last_command = 0;
    std::string_view status;
    bool sample(int current_mode, int command, std::string_view current_status) noexcept {
        if (!current_mode || command <= 0) {
            mode = 0;
            status = {};
            return false;
        }
        const bool emit = mode != current_mode || status != current_status ||
                          command < last_command ||
                          std::uint32_t(command) - std::uint32_t(last_command) >= 32u;
        if (emit) {
            mode = current_mode;
            status = current_status;
            last_command = command;
        }
        return emit;
    }
};
void initialize_restriction_test_config(ConfigRegistries&, RestrictionTestConfig&) noexcept;

// A deliberately slow standalone cycle lets ordinary duck cooldown recover.
// This exercises ducking/choke without IN_BULLRUSH; it is not a proven fake-duck bypass.
inline bool prepare_restriction_duck(const RestrictionTestConfig& settings,
                                     client::Command& command, bool grounded, float interval,
                                     int choked, int choke_limit, std::uint8_t& send) noexcept {
    if (settings.mode.value != static_cast<int>(RestrictionTest::duck_without_bullrush) ||
        command.number <= 0 || !grounded ||
        (command.movement.buttons & (1u | 2u | 32u | 2048u)) ||
        !std::isfinite(interval) || interval <= 0.0f || choked < 0 || choke_limit < 1)
        return false;
    const int half_cycle = static_cast<int>(std::clamp(std::ceil(0.5f / interval), 2.0f, 128.0f));
    const bool crouch = (command.number % (half_cycle * 2)) < half_cycle;
    command.movement.buttons = (command.movement.buttons & ~(4u | 0x400000u)) |
                               (crouch ? 4u : 0u);
    send = choked >= std::min(choke_limit, 14) ? 1 : 0;
    return true;
}

// Manual probes, not detected/confirmed bypasses. Run only after local angle
// math/prediction: non-finite test angles must not enter those calculations.
inline void apply_restriction_test(const RestrictionTestConfig& settings,
                                   client::Command& command) noexcept {
    if (command.number <= 0)
        return;
    const auto test = static_cast<RestrictionTest>(settings.mode.value);
    if (test == RestrictionTest::duck_without_bullrush) {
        // Reassert after later owners; the standalone cycle is prepared before prediction.
        command.movement.buttons &= ~0x400000u;
        return;
    }
    // Leave firing and use commands to their existing owners.
    if (command.movement.buttons & (1u | 32u | 2048u))
        return;
    switch (test) {
    case RestrictionTest::roll_45:
        command.angles[2] = 45.0f;
        break;
    case RestrictionTest::nan_pitch:
        command.angles[0] = std::numeric_limits<float>::quiet_NaN();
        break;
    case RestrictionTest::nan_yaw:
        command.angles[1] = std::numeric_limits<float>::quiet_NaN();
        break;
    default:
        break;
    }
}
} // namespace skeet::misc
