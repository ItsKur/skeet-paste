#include "skeet/rage/scanning_geometry.hpp"
#include "skeet/rage/damage_model.hpp"
#include "skeet/rage_damage.hpp"
#include "../src/rage/scanning_detail.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
int miss(void*, const skeet::RageRay&, const skeet::RageScanHitbox&, skeet::RageTrace&) {
    return -1;
}
}

int main() {
    using namespace skeet;
    std::array<RageScanHitbox, 19> boxes{};
    const RageBoxClipper clipper{nullptr, miss};
    const auto reset = [&] {
        for (auto& box : boxes) {
            box = {};
            box.capsule.radius = -1;
        }
    };
    const auto sphere = [&](unsigned index, int group, float x) {
        boxes[index].hitgroup = group;
        boxes[index].capsule = {{x, 0, 0}, {x, 0, 0}, 5};
    };
    const auto check = [&](float range, int priority, unsigned expected, const char* message) {
        const auto hit = rage::intersect_scan_hitboxes({{0, 0, 0}, {range, 0, 0}},
                                                       boxes, clipper, priority);
        if (!hit.found || hit.hitbox != expected) {
            std::cerr << "FAIL " << message << ": expected box " << expected
                      << ", got " << (hit.found ? int(hit.hitbox) : -1) << '\n';
            std::exit(1);
        }
    };
    for (float range : {1000.0f, 8192.0f}) {
        reset();
        sphere(2, 3, 120); // First body hit in traversal order, farther away.
        sphere(6, 2, 100); // Requested chest is physically in front of it.
        check(range, 2, 6, "nearer chest must replace earlier stomach");

        reset();
        sphere(0, 1, 120);
        sphere(2, 3, 100); // Stops the old search before it reaches the arm.
        sphere(15, 4, 80);
        check(range, 1, 15, "arm must obstruct head despite earlier stomach hit");

        reset();
        sphere(2, 3, 100);
        sphere(6, 2, 80);
        check(range, 1, 6, "nearest obstruction must not depend on traversal order");

        reset();
        sphere(0, 1, 100.5f);
        sphere(6, 2, 100);
        check(range, 1, 0, "priority wins within one world unit");
        sphere(0, 1, 102);
        check(range, 1, 6, "priority must not win beyond one world unit");
    }
    reset();
    sphere(0, 1, 100.5f);
    sphere(6, 2, 100);
    const auto actual = rage::intersect_damage_ray({0, 0, 0}, {1, 0, 0}, 1000, boxes, clipper);
    if (!actual.found || actual.hitgroup != 2 ||
        final_bullet_damage(24, 1, 1, 40, actual.hitgroup, 0, 0) >= 25 ||
        final_bullet_damage(24, 1, 1, 40, 1, 0, 0) < 25) {
        std::cerr << "FAIL the nearest chest should reject damage that qualifies only as a headshot\n";
        return 1;
    }

    reset();
    // An uphill head ray enters the chest first.
    boxes[0].hitgroup = 1;
    boxes[0].capsule = {{120, 0, 90}, {120, 0, 90}, 5};
    boxes[6].hitgroup = 2;
    boxes[6].capsule = {{100, 0, 75}, {100, 0, 75}, 8};
    const RageVector uphill{0.8f, 0, 0.6f};
    const auto chest = rage::intersect_damage_ray({0, 0, 0}, uphill, 1000, boxes, clipper);
    rage::scan_detail::Geometry geometry;
    geometry.primary.assign(boxes.begin(), boxes.end());
    const rage::scan_detail::ProjectedPoint hit{chest.position, uphill, chest.hitbox,
                                                chest.hitgroup, chest.found};
    using rage::scan_detail::projected_hit_allowed;
    constexpr std::uint32_t head_mask = 1U << 1, chest_mask = 1U << 2;
    if (hit.hitbox != 6 || hit.hitgroup != 2 ||
        !projected_hit_allowed(hit, geometry, {head_mask | chest_mask, 0}, false) ||
        projected_hit_allowed(hit, geometry, {head_mask, 0}, false) ||
        projected_hit_allowed(hit, geometry, {head_mask, chest_mask}, false) ||
        projected_hit_allowed(hit, geometry, {chest_mask, head_mask}, true) ||
        !projected_hit_allowed(hit, geometry, {0, head_mask | chest_mask}, true)) {
        std::cerr << "FAIL uphill chest intersection must use its own regular and safe masks\n";
        return 1;
    }
    auto forced_safe = prepare_rage_hitboxes(head_mask, false, true, 0, 0, false, 0);
    widen_resolver_body_hitboxes(forced_safe);
    RageHitboxMasks mixed{head_mask, chest_mask};
    widen_resolver_body_hitboxes(mixed);
    RageHitboxMasks unavailable{};
    widen_resolver_body_hitboxes(unavailable);
    if (forced_safe.regular || !projected_hit_allowed(hit, geometry, forced_safe, true) ||
        projected_hit_allowed(hit, geometry, mixed, false) || !(mixed.regular & (1U << 3)) ||
        unavailable.regular || unavailable.safe) {
        std::cerr << "FAIL resolver body widening must preserve safe-only hitboxes and empty masks\n";
        return 1;
    }
    std::cout << "PASS nearest scan hit, uphill group eligibility and world-unit priority\n";
}
