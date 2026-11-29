#include "skeet/rage/feedback_command_owner.hpp"
#include "skeet/rage/resolver_diagnostics.hpp"
#include <bit>
#include <cstring>

namespace skeet::rage {
void process_feedback_command_phase4(FeedbackCommandOwner& owner,
                                     const client::CommandFrame& frame) noexcept {
    if (!frame.choked_15c)
        return;
    for (auto& record : owner.feedback.pending) {
        const auto first = std::bit_cast<std::int32_t>(record.words[1]);
        if (first > owner.last_outgoing_command && first < frame.command_number_ac) {
            diagnostic("COMMAND_REMAP",false,"id=%u orig_cmd=%d old_cmd=%u cmd=%d choked=%d last_outgoing=%d cause=choke_phase4",record.words[5],first,record.words[3],frame.command_number_ac,frame.choked_15c,owner.last_outgoing_command);
            record.words[3] = std::uint32_t(frame.command_number_ac);
        }
    }
}

void process_feedback_command_phase6(FeedbackCommandOwner& owner,
                                     const client::CommandFrame& frame) noexcept {
    if (!owner.send_gate || owner.feedback.pending.empty())
        return;
    auto& record = owner.feedback.pending.back();
    if (record.words[1] != std::uint32_t(frame.command_number_ac))
        return;
    diagnostic("ORIGIN_RECAPTURE",false,"id=%u orig_cmd=%u origin=%.6f,%.6f,%.6f",record.words[5],record.words[1],frame.origin_dc[0],frame.origin_dc[1],frame.origin_dc[2]);
    std::memcpy(record.words.data() + 9, frame.origin_dc.data(), sizeof(frame.origin_dc));
}
} // namespace skeet::rage
