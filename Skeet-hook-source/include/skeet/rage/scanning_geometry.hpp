#pragma once
#include "skeet/rage_hitchance.hpp"
#include <optional>

namespace skeet::rage {
struct ScanIntersection {
    std::uint32_t hitbox = 0;
    float fraction = 1.0f;
    bool found = false;
};
// Exact scanner4335F16C..4335F269 nearest-hitbox traversal. Head candidates
// keep searching rank<=2; the first closer non-head hit terminates traversal.
// If priority_hitgroup is provided, all traversed hitboxes are checked for the
// nearest obstruction; intersections with that hitgroup are
// preferred even if another hitbox is slightly closer (within priority_epsilon
// WORLD UNITS, not ray fraction: rays span the whole weapon range).
ScanIntersection intersect_scan_hitboxes(const RageRay&, std::span<const RageScanHitbox>,
                                         const RageBoxClipper&,
                                         std::optional<std::int32_t> priority_hitgroup = std::nullopt,
                                         float priority_epsilon = 1.0f);
}
