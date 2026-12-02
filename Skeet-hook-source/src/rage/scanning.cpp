#include "scanning_detail.hpp"
#include "skeet/rage/acquisition.hpp"
#include "skeet/rage/peek_profile.hpp"
#include "skeet/rage/resolver_diagnostics.hpp"
#include "skeet/anti_aim/targets.hpp"
#include "skeet/engine/interface_call.hpp"
#include "skeet/rage_safe_points.hpp"
#include "../rage_safe_point_detail.hpp"
#include "../rage_math.hpp"
#include <cmath>
#include <cstring>
#include <optional>
#include <immintrin.h>

namespace skeet::rage {
namespace {
std::vector<RageAimPoint> descriptors(const ScanContext& context, const ScanPolicy& policy,
                                      const lagcomp::LagRecord& record,
                                      const scan_detail::Model& local,
                                      const scan_detail::Geometry& geometry,
                                      const ScanHypothesisMatrices* additional) {
    constexpr unsigned order[]{3, 4, 0, 6, 8, 7, 10, 9, 17, 15, 18, 16, 11, 12};
    const RagePointGeneration settings{context.origin,
                                       policy.hitboxes.regular,
                                       policy.multipoint_mask,
                                       policy.point_scale,
                                       context.spread,
                                       context.accuracy_percent,
                                       (context.configuration_flags & 4U) != 0};
    std::vector<RageAimPoint> result;
    for (const auto index : order) {
        auto regular =
            generate_rage_regular_hitbox_points(settings, index, local.hitboxes, geometry.primary);
        for (auto& point : regular)
            point.hitbox = std::int32_t(index);
        result.insert(result.end(), regular.begin(), regular.end());
        const auto& hitbox = geometry.primary[index];
        const auto group = rage_point_detail::hitbox_group_bit(index, local.hitboxes[index].hitgroup);
        if (!(policy.hitboxes.safe & group) || !(hitbox.capsule.radius > 0.0f))
            continue;
        const auto center = rage_point_detail::midpoint(hitbox.capsule);
        std::array<Matrix3x4, 9> matrices;
        std::size_t count = 0;
        if (additional) {
            for (const auto& yaw : *additional)
                for (const auto& hypothesis : yaw)
                    matrices[count++] = hypothesis[index];
        } else {
            for (const auto& hypothesis : record.alternatives)
                matrices[count++] = hypothesis.matrices[index];
        }
        std::vector<RageAimPoint> safe;
        if (index != 0) {
            safe = generate_rage_body_safe_points(settings, center, record.header.origin, index,
                                                  local.hitboxes[index], {matrices.data(), count});
        } else if (additional) {
            //433FE9C0 returns before head/body occlusion when the optional
            //nine-set pointer is present. Bounds still consume all nine sets.
            auto bounds = rage_point_detail::build_safe_point_bounds(
                context.origin, center, local.hitboxes[0], {matrices.data(), count});
            safe = rage_point_detail::finish_safe_points(std::move(bounds.points), settings,
                                                         record.header.origin, 0,
                                                         local.hitboxes[0].hitgroup);
        } else {
            RageHeadOcclusion occlusion{local.hitboxes[6],
                                        {record.alternatives[0].matrices[6],
                                         record.alternatives[1].matrices[6],
                                         record.alternatives[2].matrices[6]}};
            safe = generate_rage_head_safe_points(settings, center, record.header.origin,
                                                  local.hitboxes[0],
                                                  std::span<const Matrix3x4, 3>(matrices.data(), 3),
                                                  &occlusion, context.trigonometry);
        }
        for (auto& point : safe)
            point.hitbox = std::int32_t(index);
        result.insert(result.end(), safe.begin(), safe.end());
    }
    return result;
}
float safe_multiplier(const ScanContext& context, const ScanPolicy& policy, std::int32_t health,
                      BallisticEntity target, const BallisticQuery& bullet,
                      const scan_detail::ProjectedPoint& point) {
    if (context.weapon_id == 31)
        return 0.0f;
    const auto delta = rage_point_detail::subtract(point.position, context.origin);
    const auto distance =
        std::sqrt((delta[0] * delta[0] + delta[1] * delta[1]) + delta[2] * delta[2]);
    auto damage = float(std::pow(double(bullet.range_modifier), double(distance * 0.002f)) *
                        double(bullet.base_damage));
    const auto info = context.ballistics.entity_info(target);
    if (hitgroup_armored(info.armor, info.helmet, point.hitgroup))
        damage = (bullet.armor_ratio * 0.5f) * damage;
    return scan_detail::safe_damage_multiplier(policy, health, damage, bullet.reserved,
                                               point.hitgroup);
}
}
namespace scan_detail {
float safe_damage_multiplier(const ScanPolicy& policy, std::int32_t health, float per_pellet_damage,
                             std::uint32_t pellets, std::int32_t hitgroup) noexcept {
    if (per_pellet_damage == 0.0f)
        return rage_detail::hitgroup_multipliers[std::uint32_t(hitgroup) & 15U];
    const auto pellet_damage = _mm_cvttss_si32(_mm_set_ss(per_pellet_damage));
    const auto volley = rage_detail::signed_word(std::uint32_t(pellet_damage) * pellets);
    const auto shots = rage_detail::shots_to_kill(health, volley);
    const auto required =
        maximum_number(float(policy.minimum_damage), float(health) / float(shots));
    return required / (per_pellet_damage * float(std::max(1U, pellets)));
}

std::int32_t traced_point_damage(const ScanContext& context, BallisticEntity target,
                                 const Geometry& geometry, const ProjectedPoint& projected,
                                 BallisticQuery& bullet, bool safe) {
    anti_aim::TargetTraceFilter native_filter(context.trace_filter_vtable, context.trace_entities,
                                              0x600400bU, 0x600400bU, 1.0f);
    const auto filter = native_filter.binding();
    trace_ballistic_bullet(context.ballistics, context.source, context.origin, projected.position,
                           filter, bullet);
    if (bullet.trace.end != projected.position || !(bullet.damage > 0.0f))
        return 0;
    if (!precise_damage(context)) {
        const auto info = context.ballistics.entity_info(target);
        return final_bullet_damage(bullet.damage, bullet.armor_ratio,
                                   std::bit_cast<std::int32_t>(bullet.reserved), bullet.weapon_id,
                                   projected.hitgroup, info.armor, info.helmet);
    }
    const auto model = capture_damage_model(context.ballistics, target, *context.damage_context, bullet);
    auto damage = bullet_health_damage(bullet.damage, projected.hitgroup, model);
    if (safe && damage > 0) {
        for (const auto& pose : geometry.alternatives) {
            const auto trial = trace_damage_ray(context.ballistics, context.source, context.origin,
                                                 projected.direction, pose, context.box_clipper,
                                                 filter, bullet, model);
            damage = std::min(damage, trial.health_damage);
            if (damage <= 0)
                break;
        }
    }
    // Proposal bound only: the final stage traces each pellet separately.
    // Do not let a one-pellet scan eliminate an otherwise viable shotgun shot.
    if (bullet.reserved > 1 && bullet.reserved <= 16)
        damage *= float(bullet.reserved);
    return damage_lower_bound(damage);
}
RageSpreadBasis spread_basis(const RageVector& axis) noexcept {
    const auto basis = rage_point_detail::basis_from_axis(axis);
    return {axis, basis.side, basis.upper};
}
RageHitchance normal_chance(const ScanContext& context, void* player, const Geometry& geometry,
                            const RageSpreadBasis& basis, float range, std::int32_t hitgroup,
                            float minimum) {
    const auto index = engine::invoke<std::int32_t>(static_cast<std::byte*>(player) + 8, 10);
    (void)context.players.get(std::uint32_t(index));
    return evaluate_rage_hitchance(
        {context.origin, basis, range, geometry.primary, context.record_count, hitgroup, minimum},
        context.samples, context.box_clipper);
}
ProjectedPoint project(const ScanContext& context, const Geometry& geometry,
                       const RageVector& point, float range) {
    ProjectedPoint result;
    const auto delta = rage_point_detail::subtract(point, context.origin);
    result.direction = rage_point_detail::normalize(
        delta, std::sqrt((delta[0] * delta[0] + delta[1] * delta[1]) + delta[2] * delta[2]));
    const auto hit = intersect_damage_ray(context.origin, result.direction, range,
                                          geometry.primary, context.box_clipper);
    result.position = hit.position;
    result.hitbox = hit.hitbox;
    result.hitgroup = hit.hitgroup;
    result.found = hit.found;
    return result;
}
bool projected_hit_allowed(const ProjectedPoint& hit, const Geometry& geometry,
                           const RageHitboxMasks& masks, bool safe) noexcept {
    if (!hit.found)
        return false;
    const auto index = std::uint32_t(hit.hitbox);
    const auto group = rage_point_detail::hitbox_group_bit(index, hit.hitgroup);
    if (safe)
        return (masks.safe & group) != 0 && geometry.primary[index].capsule.radius > 0.0f;
    return (masks.regular & group) != 0;
}
float minimum_multiplier(const ScanPolicy& policy, std::int32_t health, std::int32_t damage,
                         std::int32_t hitgroup, std::int32_t weapon_id) noexcept {
    if (weapon_id == 31)
        return 0.0f;
    const auto multiplier = rage_detail::hitgroup_multipliers[std::uint32_t(hitgroup) & 15U];
    const auto base = float(damage) / multiplier;
    const auto required =
        maximum_number(float(policy.minimum_damage),
                       float(health) / float(rage_detail::shots_to_kill(health, damage)));
    return base == 0.0f ? multiplier : required / base;
}
}
void scan_candidate(ScanContext& context, ScanRequest& request) {
    SKEET_PROFILE_SCOPE(scan_candidate);
    auto& evaluation = request.evaluation;
    auto& candidate = evaluation.candidate;
    const DiagnosticContext diagnostic_context(request.command, int(candidate.entity_index));
    auto policy = evaluation.policy;
    resolver_runtime::Options resolver_options;
    if (context.resolver_settings && context.resolver_enabled && *context.resolver_enabled)
        resolver_options = context.resolver_settings->snapshot();
    const int body_mode = resolver_options[resolver_runtime::Setting::body];
    // Only widen the hitbox set when the body-aim policy can actually fire:
    // the HP threshold already holds, or a lethal body shot is possible at all
    // (unarmored, point-blank upper bound of the weapon's body damage).
    const auto lethal_body_possible = [&] {
        const auto weapon_bullet = prepare_target_bullet(context.weapon, context.weapon_item_offset,
                                                         context.allow_penetration);
        if (weapon_bullet.weapon_id == 31)
            return true;
        const auto pellets = float(std::max<std::uint32_t>(1U, weapon_bullet.reserved));
        const auto body_multiplier = std::max(rage_detail::hitgroup_multipliers[2],
                                              rage_detail::hitgroup_multipliers[3]);
        return !(weapon_bullet.base_damage > 0.0f) ||
               weapon_bullet.base_damage * pellets * body_multiplier >= float(candidate.health);
    };
    if (resolver_options.active() && body_mode &&
        (resolver_runtime::body_aim(resolver_options, candidate.health, 0) ||
         ((body_mode == 1 || body_mode == 3) && lethal_body_possible()))) {
        widen_resolver_body_hitboxes(policy.hitboxes);
    }
    const auto local = scan_detail::model(request.target_player, context.model_offsets);
    scan_detail::Geometry geometry;
    {
        SKEET_PROFILE_SCOPE(scan_hitboxes);
        geometry.primary = prepare_rage_scan_hitboxes(local.hitboxes, evaluation.record.matrices,
                                                      context.trigonometry);
        if (!geometry.primary.empty() && (evaluation.record.header.flags & 0x80U))
            for (std::size_t i = 0; i != 3; ++i)
                geometry.alternatives[i] = prepare_rage_scan_hitboxes(
                    local.hitboxes, evaluation.record.alternatives[i].matrices,
                    context.trigonometry);
    }
    animation::BoneModel bone_model{};
    bone_model.studio_header = local.header != nullptr;
    bone_model.hitbox_bones = local.bones;
    const ScanHypothesisContext hypothesis_context{context.players, context.preparation,
                                                   context.hypothesis_offsets, bone_model,
                                                   context.update_attachments};
    ScanHypothesisMatrices additional;
    std::array<Matrix3x4, 256> attachment_scratch;
    const bool extra = [&] {
        SKEET_PROFILE_SCOPE(scan_hypotheses);
        return build_optional_scan_hypotheses(
            hypothesis_context, request.target_player, candidate.entity_index, evaluation.record,
            evaluation.source_record, policy.additional_hypotheses, policy.hitboxes.safe,
            additional, attachment_scratch);
    }();
    // Valid scanner models provide the nineteen records referenced by the
    //native generation traversal, even when only a subset is enabled.
    const auto points = [&] {
        SKEET_PROFILE_SCOPE(scan_descriptors);
        return descriptors(context, policy, evaluation.record, local, geometry,
                           extra ? &additional : nullptr);
    }();
    const auto target = request.target_entity;
    const RagePointRequirements requirements{candidate.health, policy.minimum_damage,
                                             policy.minimum_chance, policy.prefer_body};
    RagePointAdmissionState admission{{{}, 0},
                                      (policy.body_disabler_reasons & 6U) ? 0xffefffffU
                                                                          : 0xffffffffU,
                                      context.configuration_flags,
                                      policy.body_disabler_reasons};
    std::vector<TargetPoint> accepted;
    unsigned projection_misses = 0, group_mismatches = 0, unsafe_points = 0;
    unsigned traces = 0, zero_damage = 0, below_minimum = 0;
    int maximum_damage = 0;
    BallisticTrace failed_trace{};
    RageVector failed_point{};
    int failed_hitgroup = -1;
    unsigned failed_flags = 0;
    for (const auto& descriptor : points) {
        TargetPoint point{};
        point.hitbox = point.hitgroup = -1;
        auto bullet = prepare_target_bullet(context.weapon, context.weapon_item_offset,
                                            context.allow_penetration);
        const auto projected = [&] {
            SKEET_PROFILE_SCOPE(scan_project);
            return scan_detail::project(context, geometry, descriptor.position, bullet.range);
        }();
        const auto flags = descriptor.flags | request.descriptor_flags;
        const bool safe_point = (flags & 1U) != 0;
        // An uphill ray aimed at the head can enter the chest first. Evaluate
        // the first hit under its own group and safe-point requirements.
        const bool allowed = scan_detail::projected_hit_allowed(projected, geometry,
                                                                policy.hitboxes, safe_point);
        if (!projected.found)
            ++projection_misses;
        else if (projected.hitgroup != descriptor.hitgroup) {
            if (!group_mismatches)
                diagnostic("RAGE_POINT_GROUP", true,
                           "ent=%u rec_sim=%d intended_hitbox=%d traced_group=%d allowed=%d",
                           candidate.entity_index, evaluation.record.header.simulation_tick,
                           descriptor.hitbox, projected.hitgroup, int(allowed));
            ++group_mismatches;
        }
        if (allowed) {
            bool safe = true;
            if (safe_point && !scan_detail::precise_damage(context)) {
                const auto minimum =
                    safe_multiplier(context, policy, candidate.health, target, bullet, projected);
                RageVector direction;
                for (std::size_t axis = 0; axis != 3; ++axis)
                    direction[axis] = bullet.range * projected.direction[axis];
                safe = rage_point_safe({context.origin, direction}, projected.hitgroup, minimum,
                                       geometry.views(), context.box_clipper);
            }
            if (!safe)
                ++unsafe_points;
            if (safe) {
                const auto damage = [&] {
                    SKEET_PROFILE_SCOPE(scan_trace);
                    return scan_detail::traced_point_damage(context, target, geometry, projected,
                                                             bullet, safe_point);
                }();
                ++traces;
                if (damage <= 0) {
                    if (!zero_damage) {
                        failed_trace = bullet.trace;
                        failed_point = projected.position;
                        failed_hitgroup = projected.hitgroup;
                        failed_flags = bullet.flags;
                    }
                    ++zero_damage;
                }
                if (damage > 0) {
                    point.position = projected.hitgroup == descriptor.hitgroup ? descriptor.position
                                                                               : projected.position;
                    point.damage = damage;
                    point.hitbox = projected.hitbox;
                    point.hitgroup = projected.hitgroup;
                    point.flags = flags;
                    point.chance = 1.0f;
                    if (bullet.flags & 2U) {
                        const auto index = candidate.entity_index & 63U;
                        context.target_mask[index >> 5] |= 1U << (index & 31U);
                    }
                    ++evaluation.ballistic_evaluations;
                    if ((context.configuration_flags & 0x10U) &&
                        point.damage >= policy.minimum_damage) {
                        SKEET_PROFILE_SCOPE(scan_hitchance);
                        const auto minimum =
                            scan_detail::minimum_multiplier(policy, candidate.health, point.damage,
                                                            point.hitgroup, context.weapon_id);
                        const auto basis = scan_detail::spread_basis(projected.direction);
                        const auto chance =
                            (flags & 1U)
                                ? evaluate_scan_safe_hitchance({context.origin, basis, bullet.range,
                                                                point.hitgroup, minimum,
                                                                geometry.views()},
                                                               context.samples, context.box_clipper)
                                : scan_detail::normal_chance(context, request.target_player,
                                                             geometry, basis, bullet.range,
                                                             point.hitgroup, minimum);
                        // 433604A7 wrote this to evaluation+38, where selection
                        // immediately overwrote it (candidate.primary = point). Keep it on
                        // the point so point priority and the candidate's chance use it.
                        point.chance = chance.fraction;
                    }
                    point.priority = rage_point_priority(
                        {point.damage, point.hitgroup, point.flags, point.chance, 0}, requirements);
                }
            }
        }
        // Admission keeps the native chance of 1 for damaging points; the scan
        // estimate only orders points (final hitchance still gates the shot).
        RagePointScore score{point.damage, point.hitgroup, point.flags,
                             point.damage ? 1.0f : point.chance, point.priority};
        maximum_damage = std::max(maximum_damage, point.damage);
        if (point.damage > 0 && point.damage < policy.minimum_damage)
            ++below_minimum;
        admission.evaluation_flags = context.configuration_flags;
        if (admit_rage_point(score, requirements, admission,
                             point.damage > 0 ? point.position : descriptor.position,
                             descriptor.flags)) {
            point.reference_position = admission.reference.position;
            point.reference_damage = admission.reference.damage;
            point.descriptor_weight = descriptor.scale;
            accepted.push_back(point);
        }
        context.configuration_flags = admission.evaluation_flags;
    }
    bool force_resolver_body = false;
    if (resolver_options.active()) {
        int body_damage = 0;
        for (const auto& point : accepted)
            if (point.hitgroup == 2 || point.hitgroup == 3)
                body_damage = std::max(body_damage, point.damage);
        // Without any accepted chest/stomach point, forcing body would erase
        // every point and block the shot entirely; keep the other hitboxes.
        force_resolver_body = body_damage > 0 &&
                              resolver_runtime::body_aim(resolver_options, candidate.health, body_damage);
        if (force_resolver_body)
            std::erase_if(accepted, [](const TargetPoint& point) {
                return point.hitgroup != 2 && point.hitgroup != 3;
            });
    }
    candidate.prefer_body = policy.prefer_body || force_resolver_body;
    candidate.prefer_safe = policy.prefer_safe;
    candidate.target_state_flags = evaluation.record.header.flags;
    candidate.weapon_priority_enabled = (evaluation.record.header.player_flags & 1U) != 0;
    select_target_points(candidate, accepted, admission.priority_mask, request.pistol);
    if (candidate.primary.damage && (candidate.primary.flags & 2U)) {
        SKEET_PROFILE_SCOPE(scan_refine);
        scan_detail::refine(context, policy, candidate.health, request.target_player, target,
                            geometry, candidate.primary);
        if (candidate.flags & 8U) {
            if (candidate.alternate_first.flags & 2U)
                scan_detail::refine(context, policy, candidate.health, request.target_player,
                                    target, geometry, candidate.alternate_first);
            if ((candidate.flags & 0x10U) && (candidate.alternate_second.flags & 2U))
                scan_detail::refine(context, policy, candidate.health, request.target_player,
                                    target, geometry, candidate.alternate_second);
        }
    }
    if (!candidate.primary.damage) {
        if (!diagnostic_active())
            return;
        RageVector live_origin;
        std::memcpy(&live_origin, static_cast<const std::byte*>(request.target_player) +
                                      context.targeting.offsets.origin,
                    sizeof live_origin);
        diagnostic("RAGE_SCAN_REJECT", false,
                   "ent=%u rec_sim=%d rec_recv=%d ordinal=%u hp=%d min_dmg=%d eye=%.3f,%.3f,%.3f "
                   "target=%.3f,%.3f,%.3f live_origin=%.3f,%.3f,%.3f "
                   "dz_origin=%.3f points=%u projection_miss=%u "
                   "group_mismatch=%u unsafe=%u traces=%u zero_damage=%u below_min=%u "
                   "max_dmg=%d accepted=%u regular=%08X safe=%08X precise=%d "
                   "failed_fraction=%.6f failed_solid=%d/%d failed_entity=%u "
                   "failed_end=%.3f,%.3f,%.3f failed_flags=%08X "
                   "failed_point=%.3f,%.3f,%.3f failed_group=%d failed_surface=%d",
                   candidate.entity_index, evaluation.record.header.simulation_tick,
                   evaluation.record.header.receive_tick,
                   request.ordinal, candidate.health, policy.minimum_damage,
                   context.origin[0], context.origin[1], context.origin[2],
                   evaluation.record.header.origin[0], evaluation.record.header.origin[1],
                   evaluation.record.header.origin[2], live_origin[0], live_origin[1], live_origin[2],
                   evaluation.record.header.origin[2] - context.origin[2], unsigned(points.size()),
                   projection_misses, group_mismatches, unsafe_points, traces, zero_damage,
                   below_minimum, maximum_damage, unsigned(accepted.size()),
                   policy.hitboxes.regular, policy.hitboxes.safe, int(scan_detail::precise_damage(context)),
                   failed_trace.fraction, int(failed_trace.start_solid), int(failed_trace.all_solid),
                   failed_trace.entity, failed_trace.end[0], failed_trace.end[1], failed_trace.end[2],
                   failed_flags, failed_point[0], failed_point[1], failed_point[2],
                   failed_hitgroup, int(failed_trace.surface_property));
        return;
    }
    if (scan_detail::teammate_blocks(context, candidate.primary.position)) {
        diagnostic("RAGE_SCAN_REJECT", false, "ent=%u rec_sim=%d ordinal=%u reason=teammate",
                   candidate.entity_index, evaluation.record.header.simulation_tick, request.ordinal);
        reset_scan_point(candidate.primary);
        return;
    }
    TargetBatch batch;
    batch.candidates[0] = &candidate;
    batch.count = 1;
    recalculate_target_priorities(batch, context.targeting);
    std::atomic_ref(request.completed[request.ordinal >> 5])
        .fetch_or(1U << (request.ordinal & 31U), std::memory_order_seq_cst);
}
}
