#include "skeet/rage/command_owner.hpp"
#include "skeet/rage/acquisition_frame.hpp"
#include "skeet/rage/final_target_context.hpp"
#include "skeet/rage/post_firing.hpp"
#include "skeet/rage/peek_profile.hpp"
#include "skeet/rage/dormant_aim.hpp"
#include "skeet/rage/feedback_owner.hpp"
#include "skeet/rage/pending_shot_publication.hpp"
#include "skeet/engine/interface_call.hpp"
#include "skeet/legit/runtime.hpp"
#include "skeet/rage/resolver_diagnostics.hpp"
#include "skeet/misc/logs.hpp"
#include <algorithm>
#include "targeting_pipeline_detail.hpp"
#include <bit>
#include <cmath>
#include <cstring>

namespace skeet::rage {
namespace {
void finish_hold(PreambleState::Hold& hold, misc::NormalLog* log, const char* outcome) {
    if (!hold.reason)
        return;
    if (log)
        log->console_format("HOLD END target=%u duration=%u commands reason=%s outcome=%s",
                            hold.target, hold.commands, hold.reason, outcome);
    hold = {};
}
void track_hold(PreambleState::Hold& hold, misc::NormalLog* log, const char* reason,
                const TargetCandidate& candidate, const AcquisitionEvaluation& evaluation,
                std::int32_t command) {
    if (hold.target == candidate.entity_index && hold.reason && std::strcmp(hold.reason, reason) == 0) {
        if (hold.last_command != command) {
            ++hold.commands;
            hold.last_command = command;
        }
        return;
    }
    finish_hold(hold, log, "reason changed");
    hold = {reason, candidate.entity_index, 1, command};
    if (log)
        log->console_format("HOLD target=%u reason=%s predicted=%d required=%d source=%s tick=%d",
                            hold.target, reason, candidate.primary.damage,
                            evaluation.settings.scan_policy().minimum_damage,
                            evaluation.extrapolated ? "forecast" : evaluation.held ? "held" : "recorded",
                            evaluation.record.header.simulation_tick);
}
template <class T> T field(const void* object, std::ptrdiff_t offset) noexcept {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}
FiringState firing_state(const client::CommandFrame& frame, std::uint8_t& send_packet) noexcept {
    FiringState result;
    result.flags = frame.flags;
    result.weapon_id = frame.weapon_id_d8;
    result.marker = frame.command_number_ac;
    result.previous_tick = frame.tick_base_c8;
    result.current_tick = std::bit_cast<std::int32_t>(frame.field_1d8);
    result.field_fc = frame.choke_limit_fc;
    result.field_15c = frame.choked_15c;
    result.field_1d4 = std::bit_cast<std::int32_t>(frame.field_1d4);
    result.field_198 = field<float>(&frame, 0x198);
    result.reference_angles = {frame.previous_command.angles[0], frame.previous_command.angles[1],
                               frame.previous_command.angles[2]};
    result.recoil = frame.recoil_angles_9c;
    result.origin = frame.origin_dc;
    result.bone_origin = frame.origin_10c;
    result.field_84 = frame.view_height_84;
    result.field_a8 = frame.player_field_a8;
    result.field_164 = frame.height_164;
    result.special_threshold = frame.postpone_fire_1e4;
    result.angle_step = frame.maximum_angle_step_1e8;
    result.send_packet = &send_packet;
    return result;
}
void publish_firing_state(client::CommandFrame& frame, const FiringState& state) noexcept {
    // These are the frame members written by readiness/angles/commit. The
    // remaining projection fields are inputs and retain their native bytes.
    frame.flags = state.flags;
    frame.tick_base_c8 = state.previous_tick;
    frame.origin_dc = state.origin;
    frame.view_height_84 = state.field_84;
}
// Native addition: fire at a dormant enemy when the stock pipeline produced no
// live candidate. While a dormant point is found the command is slowed to a
// third of the weapon's speed and snipers scope; the attack itself waits for
// the weapon to settle near its resting (stand/crouch) inaccuracy.
void limit_dormant_speed(client::Command& command, float maximum) noexcept {
    auto& movement = command.movement;
    const auto length =
        std::sqrt(movement.forward_move * movement.forward_move +
                  movement.side_move * movement.side_move);
    if (maximum <= 0.0f || length <= 0.0f)
        return;
    if (movement.buttons & 4U) // ducking moves at a third of the input speed
        maximum *= 2.94117647f;
    if (length <= maximum)
        return;
    const auto scale = maximum / length;
    movement.forward_move *= scale;
    movement.side_move *= scale;
}
void fire_dormant_target(CommandOwner& owner, PreambleResult& preamble, const TargetBatch& batch,
                         const TargetShotChoice& choice, const ScanContext& scanner,
                         std::uint8_t* trace_flag, std::ptrdiff_t local_maximum_speed) {
    const auto& settings = owner.preamble.settings;
    if (!settings.dormant_aimbot.value ||
        !hotkey_active(settings.dormant_aimbot_key.value.binding, owner.preamble.input)) {
        set_dormant_aim_target(0);
        return;
    }
    auto& frame = *preamble.frame;
    auto& command = *preamble.command;
    const auto kind = frame.weapon_kind_124; // 0 knife, 9 grenade
    const bool on_ground = (frame.flags & 0x40000U) != 0;
    if (!frame.weapon_address) {
        set_dormant_aim_target(0);
        return;
    }
    // One dormant enemy per tick (cycled), whether or not anything is fired.
    const auto target = update_dormant_targets(scanner, std::int32_t(frame.command_number_ac));
    // Native addition: the stock aimbot owns every tick it found a live candidate on.
    if (choice.candidate || batch.count != 0 || !target || dormant_round_blocked() || kind == 0 ||
        kind == 9 || ((command.movement.buttons & 2U) && !on_ground)) {
        set_dormant_aim_target(0);
        return;
    }
    // Revolver: only once the hammer is fully cocked (primary fire ready).
    const bool ready =
        frame.weapon_id_d8 == 64 ? (frame.flags & 0x400U) != 0 : preamble.firing.timing_ready;
    if (!ready)
        return;
    auto* weapon = reinterpret_cast<void*>(std::uintptr_t(frame.weapon_address));
    const auto shot = find_dormant_shot({scanner, weapon, trace_flag}, target);
    if (!shot) {
        set_dormant_aim_target(0);
        return;
    }
    set_dormant_aim_target(shot->index);
    auto* local = scanner.targeting.local_player;
    const bool scoped =
        field<std::uint8_t>(local, owner.post_firing.movement.offsets.scope_guard_cacaeecc) != 0;
    const auto maximum_speed = std::min(field<float>(local, local_maximum_speed),
                                        engine::invoke<float>(local, 276));
    limit_dormant_speed(command, maximum_speed * 0.33f);
    if (!scoped && kind == 5 && !(command.movement.buttons & 2U) && on_ground)
        command.movement.buttons |= 0x800U;
    {
        // Fire once inaccuracy has settled to (about) the stance's resting value
        // (slots 435 stand / 436 crouch, as in post-firing movement) rather than
        // demanding an absolute 0.01 that many weapons never reach.
        const auto standing = (frame.player_flags_7c & 2U)
                                  ? engine::invoke<float>(weapon, 436, frame.field_b0)
                                  : engine::invoke<float>(weapon, 435, frame.field_b0);
        const auto threshold = std::isfinite(standing) && standing > 0.0f
                                   ? std::max(standing * 1.05f, 0.01f)
                                   : 0.02f;
        if (!(frame.inaccuracy_c4 < threshold))
            return;
    }
    const bool compensate =
        legit::recoil_compensation_enabled(
            owner.tail.legit_settings,
            std::uint32_t(std::int32_t(std::int8_t(frame.weapon_kind_124))),
            owner.preamble.input) ||
        settings.remove_recoil.value == 0;
    auto flags = frame.flags;
    const auto angles = target_aim_angles(shot->point, frame.origin_dc, frame.recoil_angles_9c,
                                          compensate, flags, owner.post_angles.angle_math);
    frame.flags = flags;
    command.angles = {angles.pitch, angles.yaw, angles.roll};
    command.movement.buttons |= 1U;
    note_dormant_shot(*shot, settings.dormant_logs.value != 0);
}

}
void process_rage_command_phase2(CommandOwner& owner, void* player, void* weapon,
                                 client::Command& command, std::array<float, 3>& incoming,
                                 std::uint8_t& send_packet) {
    process_rage_command_phase2(owner.state, player, weapon, command, incoming, send_packet,
                                owner.phase2);
}
void process_rage_phase6(CommandOwner& owner, const client::CommandFrame& frame,
                         const client::Command& command) {
    process_rage_phase6(frame, command, owner.phase6);
}
void capture_rage_command_frame(CommandOwner& owner, const client::CommandFrame& frame) noexcept {
    capture_rage_command_frame(owner.state, frame);
}
void process_rage_command(CommandOwner& owner, client::CommandFrame& original, void* player,
                          client::Command& command, std::uint8_t& send_packet) {
    SKEET_PROFILE_SCOPE(process_command);
    set_dormant_tracking(owner.preamble.settings.enabled.value != 0 &&
                         owner.preamble.settings.dormant_aimbot.value != 0);
    poll_dormant_shot_log();
    auto& state = owner.state;
    auto& storage = owner.acquisition;
    const auto* feedback = feedback_owner_runtime(owner.post_firing.pending_shots.active);
    auto* log = feedback ? &feedback->normal_log : nullptr;
    auto preamble = prepare_rage_command(state, original, command, player, storage, owner.preamble);
    switch (preamble.continuation) {
    case PreambleContinuation::no_weapon:
        finish_hold(state.hold, log, "opportunity ended");
        finish_rage_command(state, preamble, original, player, owner.tail,
                            PreambleTailEntry::return_only);
        return;
    case PreambleContinuation::inactive:
        finish_hold(state.hold, log, "opportunity ended");
        finish_rage_command(state, preamble, original, player, owner.tail,
                            PreambleTailEntry::actions);
        return;
    case PreambleContinuation::ammunition:
        finish_hold(state.hold, log, "opportunity ended");
        finish_rage_command(state, preamble, original, player, owner.tail,
                            PreambleTailEntry::after_firing);
        return;
    case PreambleContinuation::single_target:
    case PreambleContinuation::multiple_targets:
        break;
    }
    auto& frame = *preamble.frame;
    auto& selected_command = *preamble.command;
    AcquisitionFrameBindings current(state, preamble, owner.preamble.prediction_time,
                                     owner.preamble.yaw_target.handle,
                                     owner.preamble.scheduler_flags, owner.single_target,
                                     owner.multiple_targets, owner.settings_menu);
    const bool single = preamble.continuation == PreambleContinuation::single_target;
    bool acquired = true;
    if (single)
        acquired = acquire_single_target(state, preamble, storage, current.single);
    else
        acquire_multiple_targets(state, preamble, storage, current.multiple);
    auto& scanner = single ? current.single.records.scanner : current.multiple.records.scanner;
    TargetBatch batch;
    // A missing single selection jumps directly to54908, bypassing the
    // completion traversal, job drain and per-player cleanup.
    if (acquired)
        batch = rank_completed_target_candidates(storage.candidates, state.completed, state.flags,
                                                 state.target_mask, scanner.targeting);
    const auto final_target = owner.final_target.with_scan(scanner);
    auto choice = select_acquired_target_for_shot(batch, storage, frame, state, final_target);
    RageShotCommitState commit{state.flags, owner.preamble.scheduler_flags,
                               owner.preamble.selected_marker, send_packet};
    TargetFiringResult firing{
        batch.count ? TargetFiringStatus::rejected_batch : TargetFiringStatus::empty_batch, choice};
    auto readiness_reason = FiringReadinessReason::unchecked;
    if (choice.candidate) {
        const auto& evaluation = acquisition_evaluation_for(storage, *choice.candidate);
        const TargetFiringTiming timing{evaluation.requested_tick,
                                        evaluation.record.header.simulation_tick};
        auto firing_frame = firing_state(frame, send_packet);
        RageShotState shot{
            frame.flags, frame.weapon_id_d8, frame.postpone_fire_1e4, {}, frame.command_number_ac};
        auto readiness = owner.readiness;
        readiness.tick_interval = owner.preamble.interval;
        readiness.correction_time = 0.5f;
        readiness.enabled = owner.preamble.settings.automatic_fire.value != 0;
        // The scan has admitted the configured damage and hitchance on this command.
        readiness.delay_option = 0;
        readiness.mode_enabled = owner.preamble.settings.silent_aim.value != 0;
        readiness.send_mode = owner.preamble.send_mode;
        readiness.committed_marker = owner.preamble.selected_marker;
        readiness.command_marker = owner.preamble.current_sequence;
        if (frame.weapon_id_d8 == 64)
            readiness.revolver_gate =
                field<float>(reinterpret_cast<const void*>(std::uintptr_t(frame.weapon_address)),
                             owner.phase2.offsets.fire_state.next_secondary);
        readiness.scheduler_flags = commit.context_flags;
        // The damage override may skip the on-shot hold after the preamble's
        // buffered-command gate has admitted this sequence.
        const auto& preamble_bindings = owner.preamble;
        const bool buffered_command_wait = preamble_bindings.command_sequence_gate &&
            frame.choked_15c != 0 && preamble_bindings.selected_marker > preamble_bindings.current_sequence &&
            preamble_bindings.selected_marker < frame.command_number_ac;
        const FiringTargetData target{*choice.candidate, timing.field_b4, timing.field_13c,
                                      evaluation.held || evaluation.rebuild_usage.extrapolated_pose,
                                      evaluation.settings.option(0xE0) != 0 && !buffered_command_wait};
        const auto ready =
            evaluate_firing_readiness(firing_frame, target, preamble.firing, owner.firing_shared,
                                      selected_command, readiness, &readiness_reason);
        if (ready == FiringReadiness::retained_target)
            firing = {TargetFiringStatus::retained_target, choice};
        else if (ready == FiringReadiness::stopped)
            firing = {TargetFiringStatus::readiness_stopped, choice};
        else {
            auto post = owner.post_angles;
            post.player = player;
            post.enabled = owner.preamble.settings.automatic_fire.value != 0;
            post.send_mode = owner.preamble.send_mode;
            post.recoil_option = owner.preamble.settings.remove_recoil.value != 0;
            post.compensate_recoil =
                legit::recoil_compensation_enabled(
                    owner.tail.legit_settings,
                    std::uint32_t(std::int32_t(std::int8_t(frame.weapon_kind_124))),
                    owner.preamble.input) ||
                !post.recoil_option;
            commit.command_flags = owner.preamble.scheduler_flags;
            firing = targeting_detail::aim_and_commit_target(
                choice, firing_frame, preamble.firing, selected_command, shot, commit, readiness,
                post,
                single ? current.single.records.bone_runtime
                       : current.multiple.records.bone_runtime);
        }
        publish_firing_state(frame, firing_frame);
        state.flags = commit.context_flags;
        if (firing.status == TargetFiringStatus::recorded) {
            std::memcpy(reinterpret_cast<std::byte*>(&frame) + 0xE8, shot.selected_aim_point.data(),
                        sizeof shot.selected_aim_point);
            owner.preamble.selected_marker = commit.last_committed_marker;
            owner.preamble.scheduler_flags = commit.command_flags;
        }
    }
    if (firing.status == TargetFiringStatus::recorded || firing.status == TargetFiringStatus::attack_button_only) {
        finish_hold(state.hold, log, "fired");
    } else if (const auto* reported = choice.candidate ? choice.candidate
                   : batch.count ? batch.candidates[0]
                   : state.evaluation_count ? &storage.candidates[0] : nullptr) {
        const char* reason = firing.status == TargetFiringStatus::post_angles_stopped
                                 ? "post-angle gate"
                             : choice.candidate ? firing_readiness_reason_name(readiness_reason)
                             : batch.count ? "final damage or hitchance" : "no qualifying point";
        track_hold(state.hold, log, reason, *reported, acquisition_evaluation_for(storage, *reported),
                   frame.command_number_ac);
    } else {
        finish_hold(state.hold, log, "opportunity ended");
    }
    // RAGE_NOFIRE: one line per command where the ragebot had something to
    // consider but did not record a shot. Opt-in via SKEET_DIAGNOSTICS.
    if (diagnostic_active() && firing.status != TargetFiringStatus::recorded &&
        (batch.count || state.evaluation_count)) {
        const TargetCandidate* reported =
            choice.candidate ? choice.candidate : (batch.count ? batch.candidates[0] : nullptr);
        if (reported) {
            const auto& evaluation = acquisition_evaluation_for(storage, *reported);
            const auto policy = evaluation.settings.scan_policy();
            const auto& header = evaluation.record.header;
            const auto& point = reported->primary.position;
            diagnostic("RAGE_NOFIRE", false,
                       "cmd=%d status=%u acquired=%d batch=%u evals=%u dt_mode=%d frame_flags=%08X "
                       "state_flags=%08X ent=%u hp=%d dmg=%d min_dmg=%d chance=%.3f min_chance=%.3f "
                       "pt_flags=%08X hitgroup=%d cand_flags=%08X rec_flags=%08X rec_pflags=%08X "
                       "rec_sim=%d req_tick=%d extrap=%d dz_eye=%.1f eye_z=%.1f words=%08X/%08X "
                       "branch=r%d s%d e%d p%d a%d cur_tick=%d prev_tick=%d "
                       "reason=%s damage_override=%d weapon_id=%d",
                       frame.command_number_ac, unsigned(firing.status), int(acquired),
                       unsigned(batch.count), unsigned(state.evaluation_count),
                       int(frame.field_1d4), frame.flags, state.flags, reported->entity_index,
                       reported->health, reported->primary.damage, policy.minimum_damage,
                       reported->primary.chance, policy.minimum_chance, reported->primary.flags,
                       reported->primary.hitgroup, reported->flags, header.flags,
                       header.player_flags, header.simulation_tick, evaluation.requested_tick,
                       int(evaluation.extrapolated), point[2] - frame.origin_dc[2],
                       frame.origin_dc[2], evaluation.settings.words[1],
                       evaluation.settings.words[2], int(preamble.firing.timing_ready),
                       int(preamble.firing.field_33), int(preamble.firing.field_83),
                       int(preamble.firing.field_22), int(preamble.firing.alternate_path),
                       std::bit_cast<std::int32_t>(frame.field_1d8), frame.tick_base_c8,
                       firing.status == TargetFiringStatus::post_angles_stopped ? "post_angle_gate"
                       : choice.candidate ? firing_readiness_reason_name(readiness_reason)
                                          : "final_reject",
                       int(evaluation.settings.option(0xE0) != 0), frame.weapon_id_d8);
        } else {
            for (std::size_t i = 0; i < state.evaluation_count && i < 4; ++i) {
                const auto& evaluation = storage.evaluations[i];
                const auto& candidate = storage.candidates[i];
                diagnostic("RAGE_NOFIRE", false,
                           "cmd=%d status=%u acquired=%d batch=0 eval=%u dt_mode=%d "
                           "frame_flags=%08X state_flags=%08X ent=%u hp=%d dmg=%d min_dmg=%d "
                           "rec_flags=%08X rec_pflags=%08X req_tick=%d extrap=%d evals=%u "
                           "words=%08X/%08X/%08X",
                           frame.command_number_ac, unsigned(firing.status), int(acquired),
                           unsigned(i), int(frame.field_1d4), frame.flags, state.flags,
                           candidate.entity_index, candidate.health, candidate.primary.damage,
                           std::bit_cast<std::int32_t>(evaluation.settings.words[5]),
                           evaluation.record.header.flags, evaluation.record.header.player_flags,
                           evaluation.requested_tick, int(evaluation.extrapolated),
                           evaluation.ballistic_evaluations, evaluation.settings.words[1],
                           evaluation.settings.words[2], evaluation.settings.words[4]);
            }
        }
    }
#if defined(SKEET_RAGE_PROFILE)
    {
        const TargetCandidate* reported =
            choice.candidate ? choice.candidate : (batch.count ? batch.candidates[0] : nullptr);
        profile::TickInfo tick{};
        tick.command_number = frame.command_number_ac;
        tick.acquired = acquired;
        tick.batch_count = unsigned(batch.count);
        tick.status = unsigned(firing.status);
        tick.have_choice = choice.candidate != nullptr;
        if (reported) {
            const auto policy = acquisition_evaluation_for(storage, *reported).settings.scan_policy();
            tick.entity = reported->entity_index;
            tick.damage = reported->primary.damage;
            tick.minimum_damage = policy.minimum_damage;
            tick.chance = reported->primary.chance;
            tick.minimum_chance = policy.minimum_chance;
        }
        SKEET_PROFILE_NOTE_TICK(tick);
    }
#endif
    const auto& base = owner.post_firing;
    const auto& movement = base.movement;
    const PostFiringMovementBindings live_movement{owner.preamble.settings,
                                                   owner.preamble.input,
                                                   state.flags,
                                                   owner.preamble.scheduler_flags,
                                                   state.weapon_flags,
                                                   state.target_mask,
                                                   scanner.targeting,
                                                   movement.offsets,
                                                   scanner.ballistics,
                                                   scanner.source,
                                                   scanner.weapon_item_offset,
                                                   scanner.trace_filter_vtable,
                                                   scanner.trace_entities,
                                                   movement.prediction,
                                                   owner.preamble.prediction_time,
                                                   owner.preamble.yaw_target.handle};
    const auto& branch_prediction =
        single ? current.single.prediction : current.multiple.prediction;
    auto trace = branch_prediction.trace;
    trace.context_flags = state.flags;
    trace.weapon_flags = state.weapon_flags;
    trace.weapon = reinterpret_cast<void*>(std::uintptr_t(frame.weapon_address));
    const TargetPredictionBindings prediction{trace,
                                              branch_prediction.record_selection,
                                              branch_prediction.engine_trace,
                                              branch_prediction.local_maximum_speed,
                                              owner.preamble.scheduler_flags,
                                              &selected_command};
    const PostFiringBindings continuation{owner.preamble,
                                          live_movement,
                                          base.players,
                                          base.command_angles,
                                          final_target,
                                          base.scripts,
                                          base.diagnostics,
                                          base.pending_shots,
                                          base.shot_models,
                                          base.shot_index,
                                          base.entity_limit,
                                          base.tick_correction,
                                          nullptr,
                                          base.stop,
                                          base.simulation_capture,
                                          base.collision,
                                          prediction,
                                          scanner,
                                          single ? current.single.records.bone_runtime
                                                 : current.multiple.records.bone_runtime};
    const auto tail =
        continue_after_target_firing(state, preamble, storage, batch, firing, player, continuation);
    fire_dormant_target(owner, preamble, batch, choice, scanner, trace.trace_flag,
                        branch_prediction.local_maximum_speed);
    finish_rage_command(state, preamble, original, player, owner.tail, tail);
}
} // namespace skeet::rage
