#pragma once
#include "skeet/rage/targeting_pipeline.hpp"

namespace skeet::animation {
struct BoneRuntime;
}
namespace skeet::rage::targeting_detail {
template <class Evaluate>
TargetShotChoice select_ranked_point(TargetBatch& batch, bool validate, bool revolver_shortcut,
                                     bool allow_alternates, float chance_floor,
                                     float point_penalty, Evaluate&& evaluate) {
    if (!batch.count)
        return {};
    if (revolver_shortcut) {
        batch.candidates[0]->primary.chance = 1.0f;
        return {batch.candidates[0], 0};
    }
    for (std::size_t ordinal = 0; ordinal < batch.count; ++ordinal) {
        auto& candidate = *batch.candidates[ordinal];
        const auto admit = [&](TargetPoint point, std::uint32_t flags) {
            float chance = 1.0f;
            if (validate) {
                auto trial = candidate;
                trial.primary = point;
                trial.flags = flags;
                if (!evaluate(trial, candidate, ordinal, chance))
                    return false;
            }
            const float effective = (point.flags & 0x20U) ? chance * point_penalty : chance;
            if (!(effective > chance_floor))
                return false;
            point.chance = chance;
            candidate.primary = point;
            candidate.flags = flags;
            return true;
        };
        if (admit(candidate.primary, candidate.flags) ||
            (validate && allow_alternates && (candidate.flags & 8U) &&
             (admit(candidate.alternate_first, candidate.flags & ~8U) ||
              ((candidate.flags & 0x10U) &&
               admit(candidate.alternate_second, candidate.flags & ~0x18U)))))
            return {&candidate, ordinal};
    }
    return {};
}

template <class AdmitRecord>
TargetShotChoice select_ranked_records(const TargetBatch& batch, std::span<TargetCandidate> records,
                                       const std::array<std::uint32_t, 3>& completed,
                                       AdmitRecord&& admit_record) {
    for (std::size_t group = 0; group < batch.count; ++group) {
        auto& primary = *batch.candidates[group];
        if (admit_record(primary))
            return {&primary, group};
        for (std::size_t slot = 0; slot < records.size(); ++slot) {
            auto& alternate = records[slot];
            if (&alternate != &primary && alternate.entity_index == primary.entity_index &&
                (completed[slot >> 5] & (1U << (slot & 31U))) && admit_record(alternate))
                return {&alternate, group};
        }
    }
    return {};
}

// Entered at433551BA after the concrete readiness result admits angles.
TargetFiringResult aim_and_commit_target(TargetShotChoice, FiringState&, FiringBranchState&,
                                         client::Command&, RageShotState&, RageShotCommitState&,
                                         const FiringReadinessBindings&,
                                         const FiringPostAngleBindings&);
TargetFiringResult aim_and_commit_target(TargetShotChoice, FiringState&, FiringBranchState&,
                                         client::Command&, RageShotState&, RageShotCommitState&,
                                         const FiringReadinessBindings&,
                                         const FiringPostAngleBindings&,
                                         const animation::BoneRuntime&);
}
