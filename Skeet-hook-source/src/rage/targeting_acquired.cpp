#include "targeting_pipeline_detail.hpp"
#include "skeet/rage/targeting_acquired.hpp"
#include "skeet/rage/final_target_context.hpp"
#include "skeet/rage/preamble.hpp"

namespace skeet::rage {
const AcquisitionEvaluation& acquisition_evaluation_for(const AcquisitionStorage& storage,
                                                        const TargetCandidate& candidate) noexcept {
    const auto slot = &candidate - storage.candidates.data();
    return storage.evaluations[std::size_t(slot)];
}
TargetShotChoice select_acquired_target_for_shot(TargetBatch& batch, AcquisitionStorage& storage,
                                                 client::CommandFrame& frame, PreambleState& state,
                                                 const FinalTargetContextBindings& bindings) {
    return targeting_detail::select_ranked_records(
        batch,
        std::span(storage.candidates).first(state.evaluation_count), state.completed,
        [&](TargetCandidate& candidate) {
            TargetBatch record;
            record.candidates[0] = &candidate;
            record.count = 1;
            const auto& evaluation = acquisition_evaluation_for(storage, candidate);
            const auto choice = targeting_detail::select_ranked_point(
                record, true, false, true, -1.0f, 1.0f,
                [&](const TargetCandidate& trial, const TargetCandidate&, std::size_t, float& chance) {
                    return evaluate_final_target(frame, state, trial, evaluation, state.flags,
                                                 bindings, chance);
                });
            return choice.candidate != nullptr;
        });
}
} // namespace skeet::rage
