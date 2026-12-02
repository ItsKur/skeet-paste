#include "skeet/anti_aim/angles.hpp"

#include <cmath>
#include <algorithm>

namespace skeet::anti_aim {
namespace {
float lerp_angle(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}
float wrap_yaw(float value) noexcept {
    return std::remainder(value, 360.0f);
}
// Range / manual-way modifiers replace the stock centered offset.
bool extras_modifier_applies(const BuilderExtras& e, std::int32_t mode) noexcept {
    if (mode == 5 && e.manual_ways)
        return true;
    return e.range && (mode == 1 || mode == 2 || mode == 3 || mode == 5 || mode == 6);
}
float extras_modifier(const BuilderExtras& e, std::int32_t mode, std::int32_t ways,
                      std::uint32_t phase, std::int32_t command_number,
                      const JitterRandom& random) {
    const auto n = std::uint32_t(std::clamp(ways, 2, 8));
    if (mode == 5 && e.manual_ways)
        return float(e.ways[phase % n]);
    const float low = float(e.range_min), high = float(e.range_max);
    switch (mode) {
    case 1:
    case 2:
        return (phase & 1u) ? high : low;
    case 3:
        random.seed(random.context, command_number);
        return random.range(random.context, (std::min)(low, high), (std::max)(low, high));
    case 5:
        return lerp_angle(low, high, float(phase % n) / float(n - 1));
    case 6:
        return lerp_angle(high, low, float(phase % 5u) / 4.0f);
    default:
        return 0.0f;
    }
}
// Body side modes. `offset` is the stock solver result (sign = side).
float extras_body(const BuilderExtras& e, std::int32_t jitter_mode, float offset, float modifier,
                  float feet_yaw, float base_yaw, float maximum, std::int32_t choke_limit,
                  std::uint32_t phase) {
    const bool relative = e.relative_xway && jitter_mode == 5;
    int side = offset > 0.0f ? 1 : offset < 0.0f ? -1 : ((phase & 1u) ? 1 : -1);
    if (relative)
        side = modifier > 0.0f ? 1 : modifier < 0.0f ? -1 : 0;
    if (side == 0)
        return 0.0f;
    switch (e.body_side) {
    case 1:
        return float(side > 0 ? e.body_left : e.body_right);
    case 2: {
        if (relative)
            return 0.0f;
        const float limit = maximum > 1.0f ? maximum : 58.0f;
        const float overlap =
            std::clamp(1.0f - std::abs(wrap_yaw(feet_yaw - base_yaw)) / limit, 0.0f, 1.0f);
        const float spread = overlap * (choke_limit < 2 ? 30.0f : 60.0f);
        constexpr float golden = 1.6180339887f;
        return side > 0 ? modifier * golden - spread : modifier * golden + spread;
    }
    default:
        return relative ? float(side) * std::abs(offset) : offset;
    }
}
}
template <class Bindings>
bool angle_stage(const GlobalConfig& global, const Config& config,
                 const AngleParameters& parameters, AngleStageState& state, AngleFrame& frame,
                 const AnglePlayer& player, ActionGateGlobals& globals, client::Command& command,
                 std::uint8_t& send_packet, const Bindings& bindings) {
    ActionGateState gates{state.flags_130, state.value_158};
    const auto path = evaluate_action_gates(
        {global.enabled.value != 0, global.pitch.value, config.yaw_base.value}, frame.gates,
        player.gates, globals, gates, command, send_packet, bindings.proximity);
    state.flags_130 = gates.flags_130;
    state.value_158 = gates.sequence_158;
    if (path == ActionGatePath::stop)
        return false;
    if (path == ActionGatePath::cached_yaw) {
        CommandYawState tail{state.flags_130, state.cached_yaw_18c};
        apply_cached_command_yaw(command.angles[1], tail);
        state.cached_yaw_18c = tail.cached_yaw_18c;
        return false;
    }
    apply_pitch(
        command.angles[0],
        {global.pitch.value, config.custom_pitch.value, parameters.value_138, parameters.value_150},
        {frame.gates.flags, command.movement.buttons, player.gates.movement_type_8b5586f6,
         command.number, frame.angle_9c, player.gates.has_weapon_3d52a1a7, player.weapon_pitch_340},
        bindings.pitch);
    const auto* override = bindings.override;
    const auto* extras = bindings.extras;
    if (override && override->pitch)
        command.angles[0] = override->pitch_value;
    if ((!config.freestanding.value || (state.value_1ac & 0x618u)) && !(state.flags_130 & 8u)) {
        state.value_1ac = 0;
        state.value_1a8 = std::numeric_limits<float>::max();
    }
    const bool edge = solve_edge_yaw({config.edge_yaw.value, frame.scalar_c0,
                                      player.edge_scalar_3eb71843, player.state_7501cb91},
                                     {parameters.value_148, parameters.value_14c}, bindings.edge,
                                     bindings.trace_flag, command.angles[1]);
    if (edge) {
        state.value_1a8 = std::numeric_limits<float>::max();
        frame.gates.flags |= 0x80000u;
    } else if (global.yaw.value != 0 || global.body_yaw.value != 0) {
        if (global.yaw.value != 0)
            apply_target_yaw_base(config.yaw_base.value,
                                  {globals.target_handle, bindings.freestanding.target[0],
                                   bindings.freestanding.target[1]},
                                  frame.origin_dc[0], frame.origin_dc[1], globals.entities,
                                  command.angles[1]);
        auto free_context = bindings.freestanding;
        free_context.flags = globals.command_flags;
        free_context.target_handle = globals.target_handle;
        free_context.entities = globals.entities;
        FreestandingState free_state{state.flags_130, state.value_1a8, state.value_1ac};
        const auto free = apply_freestanding(
            {config.freestanding.value != 0, config.freestanding_hotkey.value.binding},
            {frame.scalar_c0, frame.scalar_38, frame.height_164, command.movement.forward_move,
             frame.origin_10c, frame.origin_168},
            free_context, free_state, command.angles[1], bindings.ballistics,
            bindings.body.workspace.freestanding);
        state.value_1a8 = free_state.yaw_1a8;
        state.value_1ac = free_state.value_1ac;
        if (!free)
            command.angles[1] = transform_yaw(
                command.angles[1], float(config.yaw_offsets.value[global.yaw.value]),
                global.yaw.value, state.saved_yaw_198, {parameters.value_138, parameters.value_148},
                {frame.angle_b8, frame.origin_dc[0], frame.origin_dc[1], frame.interpolation_158},
                {globals.target_handle, free_context.target[0], free_context.target[1]},
                globals.entities);
    }
    if (override && override->yaw && (!edge || override->over_edge))
        command.angles[1] = override->yaw_value;
    if (frame.gates.choked_15c == 0)
        send_packet = 0;
    if (!(state.flags_130 & 8u)) {
        const float unmodified = command.angles[1];
        if (!(override && override->skip_modifier)) {
            if (extras && global.yaw.value != 0 &&
                extras_modifier_applies(*extras, config.yaw_jitter.value))
                command.angles[1] += extras_modifier(*extras, config.yaw_jitter.value,
                                                     bindings.jitter_ways, state.value_190,
                                                     command.number, bindings.random);
            else
                apply_yaw_jitter(command.angles[1], global.yaw.value,
                                 {config.yaw_jitter.value, config.yaw_jitter_offset.value,
                                  parameters.value_14c, parameters.value_148,
                                  parameters.pattern_15c, bindings.jitter_ways},
                                 state.value_190, command.number, bindings.random);
            if (extras && global.yaw.value != 0) {
                if (extras->add_yaw && config.yaw_jitter.value != 0) {
                    // The modifier's own sign picks the side. Body yaw may be Off, in
                    // which case no body offset is ever solved; phase parity breaks the
                    // tie so the offsets still alternate on a centred modifier.
                    const float delta = command.angles[1] - unmodified;
                    const bool right = delta > 0.0f ||
                                       (delta == 0.0f && (state.value_190 & 1u) != 0);
                    command.angles[1] += float(right ? extras->add_right : extras->add_left);
                }
                if (extras->irregularity > 0) {
                    const float half = float(extras->irregularity) * 0.5f;
                    bindings.random.seed(bindings.random.context, command.number * 31 + 7);
                    command.angles[1] += std::round(
                        bindings.random.range(bindings.random.context, -half, half));
                }
            }
        }
        const float modifier = command.angles[1] - unmodified;
        if (!(frame.gates.flags & 0x40u) &&
            lag_step_pending(frame.gates.flags, frame.gates.choke_limit_fc,
                             frame.gates.choked_15c) &&
            command.number != bindings.last_sent_command && global.body_yaw.value != 0) {
            // Working 4332E8C3 skips the shot-position correction.
            const auto base_yaw = command.angles[1];
            float minimum, maximum;
            animation_yaw_limits(player.animation, minimum, maximum);
            BodyYawState body_state{state.value_190, state.value_1a0, state.reference_yaw_258};
            auto offset =
                solve_body_yaw({global.body_yaw.value, config.yaw_jitter.value,
                                config.body_yaw_offsets.value[2], config.body_yaw_offsets.value[3],
                                parameters.value_134, parameters.value_144, parameters.pattern_15c},
                               body_state,
                               {config.freestanding_body_yaw.value != 0, frame.command_ac,
                                bindings.last_body_command, bindings.shot_command, frame.origin_dc,
                                command.angles[0], base_yaw, maximum},
                               bindings.body, bindings.random);
            state.value_1a0 = body_state.cached_opposite_1a0;
            if (bindings.inverter) offset = -offset;
            if (extras)
                offset = extras_body(*extras, config.yaw_jitter.value, offset, modifier,
                                     player.feet_yaw_80, base_yaw, maximum,
                                     frame.gates.choke_limit_fc, state.value_190);
            if (override && override->static_body)
                offset = std::abs(offset);
            if (override && override->body)
                offset = override->body_value;
            blend_body_yaw({parameters.value_134, parameters.value_138, parameters.value_13c,
                            parameters.value_144, parameters.value_154},
                           {offset, minimum, maximum, base_yaw, player.feet_yaw_80,
                            frame.gates.choked_15c, frame.gates.choke_limit_fc},
                           command.angles[1], send_packet);
        }
    }
    CommandYawState tail{state.flags_130, state.cached_yaw_18c};
    finalize_command_yaw(command.angles[1], frame.gates.yaw_24, tail);
    state.cached_yaw_18c = tail.cached_yaw_18c;
    return true;
}
bool process_angle_stage(const GlobalConfig& global, const Config& config,
                         const AngleParameters& parameters, AngleStageState& state,
                         AngleFrame& frame, const AnglePlayer& player, ActionGateGlobals& globals,
                         client::Command& command, std::uint8_t& send_packet,
                         const AngleStageBindings& bindings) {
    return angle_stage(global, config, parameters, state, frame, player, globals, command, send_packet,
                bindings);
}
bool process_angle_stage(const GlobalConfig& global, const Config& config,
                         const AngleParameters& parameters, AngleStageState& state,
                         AngleFrame& frame, const AnglePlayer& player, ActionGateGlobals& globals,
                         client::Command& command, std::uint8_t& send_packet,
                         const LiveAngleStageBindings& bindings) {
    return angle_stage(global, config, parameters, state, frame, player, globals, command, send_packet,
                bindings);
}
} // namespace skeet::anti_aim
