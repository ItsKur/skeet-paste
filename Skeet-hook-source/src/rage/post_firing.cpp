#include "post_firing_detail.hpp"
#include "skeet/rage/preamble_tail.hpp"
#include "skeet/rage/final_target_context.hpp"
#include "skeet/rage/acquisition_frame.hpp"
#include "skeet/rage/aim_fire_event.hpp"
#include "skeet/rage/pending_shot_publication.hpp"
#include "skeet/rage/shot_diagnostics.hpp"
#include "skeet/rage/jitter_log.hpp"
#include "skeet/rage/shot_log.hpp"
#include "skeet/rage/feedback_owner.hpp"
#include "skeet/rage/resolver_diagnostics.hpp"
#include "skeet/misc/logs.hpp"
#include "skeet/engine/interface_call.hpp"
#include <bit>
#include <cmath>
#include <cstring>
#include <immintrin.h>
#include <limits>

namespace skeet::rage {
namespace {
template <class T> T read(const void* object, std::ptrdiff_t offset) noexcept {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}
template <class T> void write(void* object, std::ptrdiff_t offset, const T& value) noexcept {
    std::memcpy(static_cast<std::byte*>(object) + offset, &value, sizeof value);
}
std::int32_t sum(std::int32_t a, std::int32_t b) noexcept {
    return std::bit_cast<std::int32_t>(std::uint32_t(a) + std::uint32_t(b));
}
float ray_distance(const RageVector& center, const RageVector& origin, const RageVector& axis,
                   float bound) noexcept {
    const auto projection =
        ((center[1] - origin[1]) * axis[1] + (center[0] - origin[0]) * axis[0]) +
        (center[2] - origin[2]) * axis[2];
    if (projection < 0.0f || projection > bound)
        return std::numeric_limits<float>::max();
    const auto x = center[0] - (axis[0] * projection + origin[0]);
    const auto y = center[1] - (axis[1] * projection + origin[1]);
    const auto z = center[2] - (axis[2] * projection + origin[2]);
    return std::sqrt((x * x + y * y) + z * z);
}
void publish_shot(PreambleState&, PreambleResult& preamble, AcquisitionStorage& storage,
                  TargetCandidate& selected, void* local, const PostFiringBindings& b) {
    auto& frame = *preamble.frame;
    auto& command = *preamble.command;
    auto& evaluation = storage.evaluations[std::size_t(&selected - storage.candidates.data())];
    auto* target =
        engine::invoke<void*>(b.movement.targeting.entity_list, 3, selected.entity_index);
    std::int32_t diagnostic_id = 0;
    bool pending = false;
    if (target) {
        if (!frame.field_1a0)
            capture_shot_diagnostics(frame, local, target, evaluation.record.header.receive_tick,
                                     b.diagnostics);
        const auto index = b.shot_index;
        diagnostic_id = index;
        b.shot_index = sum(b.shot_index, 1);
        dispatch_aim_fire_event(b.scripts, b.players, frame, selected, evaluation, index);
        pending = publish_pending_shot(
            frame, synchronize_evaluation_state(selected, evaluation), index, b.pending_shots);
        auto& policy = b.players.get(selected.entity_index)->resolver_policy;
        if (pending && policy.settings.active()) {
            const auto* tracked = resolver_runtime::remember_shot(policy, index, frame.command_number_ac,
                evaluation.requested_tick, evaluation.record.header.simulation_tick,
                evaluation.record.header.resolver_mode, selected.primary.damage, selected.primary.hitgroup,
                evaluation.record.header.receive_tick);
            // Was a registered-but-never-emitted category: without it the receive_tick
            // clock mismatch that silently dropped every shot was invisible in captures.
            if (!tracked)
                diagnostic("RESOLVER_NO_LEARN", false,
                           "target=%u id=%d cmd=%d record_tick=%d sim=%d recv=%d attempt=%u "
                           "resolver_mode=%u extrapolated=%d",
                           selected.entity_index, index, frame.command_number_ac,
                           evaluation.requested_tick, evaluation.record.header.simulation_tick,
                           evaluation.record.header.receive_tick,
                           unsigned(evaluation.record.header.resolver_mode % 3),
                           unsigned(evaluation.record.header.resolver_mode),
                           int(evaluation.extrapolated));
            const auto& decision = tracked ? tracked->decision : policy.decision;
            using resolver_runtime::Setting;
            if (const auto* feedback = feedback_owner_runtime(b.pending_shots.active))
                if (policy.settings[Setting::logs])
                    feedback->normal_log.console_status(tracked && decision.applied,
                        "[resolver] FIRE id=%d target=%u mode=%d state=%s attempt=%u support=%.0f%% reason=%s",
                        index, selected.entity_index, tracked ? int(tracked->settings.mode()) : -1,
                        resolver_runtime::movement_name(decision.movement),
                        unsigned(evaluation.record.header.resolver_mode),
                        tracked ? decision.confidence * 100 : 0,
                        tracked ? decision.reason : "record-evidence-unavailable");
        }
        if (b.pending_shots.jitter_fix) {
            if (const auto* feedback = feedback_owner_runtime(b.pending_shots.active))
                log_jitter_fire(*b.players.get(selected.entity_index), feedback->normal_log,
                                selected, evaluation, index, frame.command_number_ac, pending);
        }
        publish_accepted_shot_model(frame, selected, evaluation.record, b.shot_models);
        if (frame.field_1d4 == 1 && selected.primary.damage < selected.health) {
            const RageVector delta{selected.primary.position[0] - frame.origin_dc[0],
                                   selected.primary.position[1] - frame.origin_dc[1],
                                   selected.primary.position[2] - frame.origin_dc[2]};
            const auto inverse =
                1.0f /
                (std::sqrt((delta[0] * delta[0] + delta[1] * delta[1]) + delta[2] * delta[2]) +
                 std::numeric_limits<float>::epsilon());
            const RageVector direction{inverse * delta[0], inverse * delta[1], inverse * delta[2]};
            const auto limit = b.entity_limit;
            for (std::int32_t index = 1; index < limit; ++index) {
                auto* other = engine::invoke<void*>(b.movement.targeting.entity_list, 3, index);
                if (std::uint32_t(index) == selected.entity_index ||
                    !target_is_eligible(b.movement.targeting, other))
                    continue;
                auto center = read<RageVector>(other, b.movement.offsets.network_origin);
                auto* collideable = engine::invoke<void*>(other, 3);
                center[2] =
                    engine::invoke<const RageVector*>(collideable, 2)->at(2) * 0.5f + center[2];
                if (100.0f >
                    ray_distance(center, frame.origin_dc, direction, read<float>(&frame, 0x130))) {
                    frame.field_1dc = 12;
                    break;
                }
            }
        }
    }
    if (evaluation.requested_tick > 0) {
        const auto time = maximum_number(read<float>(&frame, 0x198), b.tick_correction);
        const auto ticks = _mm_cvtt_ss2si(_mm_set_ss(time / b.preamble.interval + 0.5f));
        const auto corrected = sum(evaluation.requested_tick, ticks);
        if (corrected <=
            sum(std::bit_cast<std::int32_t>(frame.field_18c), read<std::int32_t>(&frame, 0x144)))
            command.tick = corrected;
    }
    if (target)
        if (const auto* feedback = feedback_owner_runtime(b.pending_shots.active))
            log_shot_fire(feedback->spread_log_settings, feedback->normal_log, frame, command,
                          selected, evaluation, diagnostic_id, pending);
    diagnostic("RAGE_SHOT_POINT", false,
               "orig_cmd=%d target=%u weapon_id=%d hitbox=%d hitgroup=%d dmg=%d min_dmg=%d "
               "chance=%.3f min_chance=%.3f safe=%d prefer_body=%d damage_override=%d unshifted=%d",
               frame.command_number_ac, selected.entity_index, frame.weapon_id_d8,
               selected.primary.hitbox, selected.primary.hitgroup, selected.primary.damage,
               std::bit_cast<std::int32_t>(evaluation.settings.words[5]), selected.primary.chance,
               std::bit_cast<float>(evaluation.settings.words[6]), int(selected.primary.flags & 1U),
               int(selected.prefer_body), int(evaluation.settings.option(0xE0) != 0),
               int((frame.flags & 0x20000000U) != 0));
    auto& cached = *b.players.get(selected.entity_index);
    const auto& rollback = cached.airborne_rollback;
    if (rollback.boundary_receive_tick) {
        const auto& record = evaluation.record.header;
        diagnostic("AIRBORNE_ROLLBACK_SHOT", false,
                   "orig_cmd=%d target=%u raw_sim=%d newest_recv=%d record_sim=%d record_recv=%d committed_tick=%d",
                   frame.command_number_ac, selected.entity_index, rollback.raw_simulation_tick,
                   rollback.last_receive_tick.value_or(-1), record.simulation_tick,
                   record.receive_tick, command.tick);
    }
    auto& player = cached.native;
    write(&player, 0xA6, std::uint16_t(read<std::uint16_t>(&player, 0xA6) + 1u));
}
}
PreambleTailEntry continue_after_target_firing(PreambleState& state, PreambleResult& preamble,
                                               AcquisitionStorage& storage, TargetBatch& batch,
                                               const TargetFiringResult& firing, void* local,
                                               const PostFiringBindings& b) {
    auto& frame = *preamble.frame;
    auto& command = *preamble.command;
    const auto status = firing.status;
    if (status == TargetFiringStatus::recorded)
        publish_shot(state, preamble, storage, *firing.choice.candidate, local, b);
    const bool cleanup = status == TargetFiringStatus::recorded ||
                         status == TargetFiringStatus::post_angles_stopped ||
                         status == TargetFiringStatus::attack_button_only;
    if (cleanup && !b.preamble.settings.silent_aim.value)
        client::set_command_view_angles(b.command_angles, command.angles);
    if (status == TargetFiringStatus::recorded || status == TargetFiringStatus::retained_target ||
        status == TargetFiringStatus::readiness_stopped ||
        status == TargetFiringStatus::post_angles_stopped ||
        status == TargetFiringStatus::attack_button_only) {
        state.flags |= 0x80U;
        if (firing.choice.candidate->primary.chance != 1.0f)
            state.flags |= 0x100U;
    } else if (status == TargetFiringStatus::rejected_batch)
        state.flags |= 0x100U;
    const auto* leading =
        status == TargetFiringStatus::empty_batch ? b.prior_leading : batch.candidates[0];
    const auto* evaluation =
        leading ? &storage.evaluations[std::size_t(leading - storage.candidates.data())] : nullptr;
    if (b.preamble.settings.quick_stop.value &&
        hotkey_active(b.preamble.settings.quick_stop_key.value.binding, b.preamble.input) &&
        !(state.flags & 0x80U) && leading) {
        state.flags |= 8U;
        float chance = 0.0f;
        TargetFrameBindings current(b.prediction, b.scanner, frame, b.preamble.prediction_time,
                                    b.preamble.scheduler_flags);
        const auto final = b.final_target.with_scan(current.scanner);
        if (evaluate_final_target(frame, state, *leading, *evaluation, state.flags, final, chance))
            state.flags |= 0x180U;
        state.flags &= ~8U;
    }
    post_firing_detail::predict_stop(state, preamble, storage, local, b);
    finish_post_firing_movement(frame, command, leading, evaluation, true,
                                preamble.original_firing_bit, b.movement);
    return PreambleTailEntry::after_firing;
}
} // namespace skeet::rage
