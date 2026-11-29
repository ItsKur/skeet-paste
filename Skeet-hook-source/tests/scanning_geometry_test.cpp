#include "skeet/rage/scanning_geometry.hpp"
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
    std::cout << "PASS nearest scan hit, body admission, arm obstruction and world-unit priority\n";
}
