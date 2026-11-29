#include "skeet/resolver_runtime/jitter.hpp"
#include <cstdlib>
#include <iostream>

int main() {
    using namespace skeet::resolver_runtime;
    const auto prior = estimate_jitter_pose(0, -58, 58);
    if (!prior.valid() || prior.attempt != 1)
        return 1;
    JitterShotFeedback feedback{10, 0, 10.2f, 1, 2};
    const auto check = [&](bool expected, float now, float yaw = 0) {
        if (retain_jitter_shot_feedback(feedback, prior, yaw, 58, now) != expected) {
            std::cerr << "FAIL feedback at time=" << now << " yaw=" << yaw << '\n';
            std::exit(1);
        }
    };
    // The prior still prefers the missed left pose; preserve the new right pose.
    check(true, 10.2f);
    check(true, 10.4f);
    feedback.selected_attempt = 3; // Wrapped center attempt after another miss.
    check(true, 10.4f);
    feedback.selected_attempt = 2;
    check(false, 10.8f); // Expired miss evidence.
    check(false, 10.1f); // Future miss timestamp.
    check(false, 10.4f, 20); // Changed target yaw.
    check(true, 10.4f, 360); // Equivalent wrapped yaw.
    feedback.prior_miss_count = 0;
    check(false, 10.2f); // Pending/unknown/spread miss supplies no rejection.
    feedback.prior_miss_count = 1;
    feedback.prior_miss_time = 9.9f;
    check(false, 10.2f); // Miss from before the current shot.
    feedback = {10, 0, 0, 0, 1};
    check(true, 10.2f); // Preserve existing short pending-shot protection.
    check(false, 10.4f);
    feedback.selected_attempt = 2;
    check(false, 10.2f); // Conflicting pose without confirmed feedback.
    std::cout << "PASS jitter miss feedback, expiry, yaw changes and pending-shot policy\n";
}
