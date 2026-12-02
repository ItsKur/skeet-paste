#include "scanning_detail.hpp"
#include "../rage_point_math.hpp"
#include "../rage_math.hpp"

namespace skeet::rage::scan_detail {
void refine(const ScanContext& context, const ScanPolicy& policy, std::int32_t health, void* player,
            BallisticEntity target, const Geometry& geometry, TargetPoint& point) {
    const bool safe = (point.flags & 1U) != 0;
    const bool precise = precise_damage(context);
    // Keep the already tested regular-model safe point and its pose votes.
    if (safe && !precise)
        return;
    const auto original = point.position;
    const auto reference = point.reference_position;
    const auto shots = rage_detail::shots_to_kill(health, point.damage);
    auto bullet = prepare_target_bullet(context.weapon, context.weapon_item_offset,
                                        context.allow_penetration);
    for (unsigned step = 0; step < 8; ++step) {
        const float fraction = float(step) / 8.0f;
        RageVector trial;
        for (unsigned axis = 0; axis < 3; ++axis)
            trial[axis] = reference[axis] + (original[axis] - reference[axis]) * fraction;
        const auto projected = project(context, geometry, trial, bullet.range);
        if (projected.hitgroup != point.hitgroup ||
            !projected_hit_allowed(projected, geometry, policy.hitboxes, safe))
            continue;
        const auto damage = traced_point_damage(context, target, geometry, projected, bullet, safe);
        if (damage <= 0 || damage < policy.minimum_damage ||
            rage_detail::shots_to_kill(health, damage) > shots)
            continue;
        point.position = trial;
        point.damage = damage;
        point.hitbox = projected.hitbox;
        point.descriptor_weight *= fraction;
        if (!precise) {
            const auto minimum = minimum_multiplier(policy, health, damage, point.hitgroup,
                                                    context.weapon_id);
            const auto basis = spread_basis(projected.direction);
            point.chance = normal_chance(context, player, geometry, basis, bullet.range,
                                         point.hitgroup, minimum).fraction;
        }
        break;
    }
}
}
