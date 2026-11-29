#include "skeet/rage/scanning_geometry.hpp"
#include <cmath>
#include <optional>

namespace skeet::rage {
ScanIntersection intersect_scan_hitboxes(const RageRay& ray,
                                         std::span<const RageScanHitbox> hitboxes,
                                         const RageBoxClipper& clipper,
                                         std::optional<std::int32_t> priority_hitgroup,
                                         float priority_epsilon) {
    constexpr std::uint32_t order[]{0, 2, 3, 4, 6, 15, 16, 17, 18, 7, 8, 9, 10, 11, 12};
    constexpr std::uint32_t rank[]{5, 0, 2, 1, 4, 4, 6, 6, 3, 5, 5, 5, 5, 5, 5, 5};
    ScanIntersection result;
    ScanIntersection priority_result;
    bool has_priority = false;
    RageTrace trace;
    std::uint32_t limit = 0x7fffffffu;
    bool terminated = false;
    // Priority projections need the physically nearest hit, regardless of traversal order.
    // Stopping at the first body hit hides later, closer hitboxes: it can reject an exposed
    // chest or project a head ray onto the stomach behind an intervening arm. Keep the native
    // shortcut only for callers that did not request a priority projection.
    for (const auto index : order) {
        if (index >= hitboxes.size())
            break;
        const auto& hitbox = hitboxes[index];
        const bool is_priority = priority_hitgroup && hitbox.hitgroup == *priority_hitgroup;
        if (terminated && !is_priority)
            continue;
        if (!priority_hitgroup && rank[static_cast<std::uint32_t>(hitbox.hitgroup) & 15u] > limit)
            break;
        trace.fraction = 1.0f;
        const int hit = hitbox.capsule.radius > 0.0f
                            ? clip_rage_ray_to_capsule(ray, hitbox.capsule, trace)
                            : clipper.clip(clipper.context, ray, hitbox, trace);
        if (hit < 0)
            continue;
        if (is_priority && (!has_priority || trace.fraction < priority_result.fraction)) {
            priority_result = {index, trace.fraction, true};
            has_priority = true;
        }
        if (terminated || !(result.fraction > trace.fraction))
            continue;
        result = {index, trace.fraction, true};
        if (!priority_hitgroup && hitbox.hitgroup != 1)
            terminated = true;
        else
            limit = 2;
    }
    // priority_epsilon is in world units; trace fractions are relative to the full ray, which
    // is scaled to weapon range. Comparing raw fractions let a head 100+ units behind the
    // chest count as "the same hit", so obstructed heads were accepted at head damage.
    const auto ray_length = std::sqrt(ray.delta[0] * ray.delta[0] + ray.delta[1] * ray.delta[1] +
                                      ray.delta[2] * ray.delta[2]);
    const auto fraction_epsilon = ray_length > 1.0f ? priority_epsilon / ray_length : 0.0f;
    if (has_priority && priority_result.fraction <= result.fraction + fraction_epsilon)
        return priority_result;
    return result;
}
}
