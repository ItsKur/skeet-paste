#pragma once
#include "policy.hpp"
#include <algorithm>
#include <cmath>

namespace skeet::resolver_runtime {
// Inputs are average occlusion for center/negative-side/positive-side probes.
// Symmetric visibility or a dominant center supplies no directional evidence.
inline Vote trace_support(const std::array<float, 3>& occlusion) noexcept {
    for (float value : occlusion)
        if (!std::isfinite(value) || value < 0 || value > 1) return {};
    const unsigned winner = occlusion[1] > occlusion[2] ? 1 : 2;
    const float separation = std::fabs(occlusion[1] - occlusion[2]);
    if (occlusion[0] >= occlusion[winner] || separation < .02f) return {};
    return {winner, std::clamp(separation / .2f, 0.0f, 1.0f)};
}
} // namespace skeet::resolver_runtime
