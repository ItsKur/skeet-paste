#include "skeet/rage/shot_feedback.hpp"
#include "skeet/rage/settings.hpp"
#include "skeet/rage/resolver_log_capture.hpp"
#include "skeet/misc/logs.hpp"
#include <bit>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <fstream>
#include <filesystem>
namespace {
// Synthetic fixture: prediction-error classification must not call engine geometry.
struct NoBallistics : skeet::BallisticEngine {
    int filter_type(const skeet::BallisticFilter&) override { std::abort(); }
    void bind_source(const skeet::BallisticFilter&, unsigned) override {}
    void bind_last_hit(const skeet::BallisticFilter&, unsigned) override {}
    bool accepts(const skeet::BallisticFilter&, unsigned, unsigned) override { std::abort(); }
    unsigned point_contents(const skeet::BallisticVector&, unsigned, bool) override { std::abort(); }
    void trace_ray(const skeet::BallisticTraceRequest& request, skeet::BallisticTrace& out) override {
        out.fraction=1;for(unsigned i=0;i<3;++i)out.end[i]=request.ray.start[i]+request.ray.delta[i];
    }
    void clip_ray_to_entity(const skeet::BallisticRay&, unsigned, unsigned, skeet::BallisticTrace&) override { std::abort(); }
    skeet::PenetrationSurface surface(short) override { std::abort(); }
    unsigned entity(int) override { std::abort(); }
    int maximum_clients() override { std::abort(); }
    skeet::BallisticEntityInfo entity_info(unsigned) override { std::abort(); }
    skeet::BallisticEntityInfo clip_entity_info(unsigned) override { std::abort(); }
    skeet::BallisticBreakableInfo breakable_info(unsigned) override { std::abort(); }
    skeet::BallisticModelInfo model_info(int) override { std::abort(); }
    unsigned char damage_mode(unsigned) override { std::abort(); }
    void set_damage_mode(unsigned, unsigned char) override { std::abort(); }
    bool has_engine_breakable_callback() override { std::abort(); }
    bool engine_breakable(unsigned) override { std::abort(); }
    skeet::BallisticRules rules() override { std::abort(); }
};
struct NoFeedbackEngine : skeet::ShotFeedbackEngine {
    int clip_result=0;
    skeet::RageLocalHitbox box{1,{-1,-1,-1},{1,1,1},{},1,nullptr};
    int current_command() override { return 0; }
    int local_player_index() override { std::abort(); }
    float engine_time() override { std::abort(); }
    skeet::ShotFeedbackEntity local_player() override { std::abort(); }
    skeet::ShotFeedbackEntity entity_by_index(int) override { return {}; }
    skeet::ShotFeedbackEntity entity_by_handle(unsigned) override { std::abort(); }
    std::span<const skeet::RageLocalHitbox> hitboxes(int, int) override { return {&box,1}; }
    int clip_hitbox(const skeet::RageRay&, const skeet::RageLocalHitbox&, const skeet::Matrix3x4&, skeet::RageTrace&) override { return clip_result; }
};
}
int main() {
    skeet::ShotFeedbackRecord record{};
    record.words[1] = 100; record.words[3] = 105; record.words[5] = 7;
    record.words[4] = std::bit_cast<unsigned>(2.0f);
    record.words[6] = 90;
    record.words[9] = std::bit_cast<unsigned>(10.0f);
    record.state.words[1] = 4; record.state.words[45] = 80;
    record.state.record.header.resolver_index = 2;
    record.state.record.header.resolver_mode = 1;
    record.state.record.header.simulation_tick = 79;
    const auto before = record;
    auto entry = skeet::rage::capture_resolver_log(skeet::ShotRecordView{record}, "FIRE");
    if (entry.id != 7 || entry.command != 105 || entry.original_command != 100 || entry.target != 4 ||
        entry.record_tick != 80 || entry.simulation_tick != 79 || entry.resolver_index != 2 ||
        entry.resolver_attempt != 1 || entry.origin[0] != 10 || entry.shot_time != 2 ||
        record.words != before.words || record.state.words != before.state.words) {
        std::cerr << "FAIL native capture identity/layout or mutation\n"; return 1;
    }
    const auto cwd = std::filesystem::current_path();
    const auto fixture = cwd / "native-fixture";
    std::filesystem::create_directories(fixture);
    std::filesystem::current_path(fixture);
    std::remove("skeet-resolver.log");
    skeet::rage::diagnostic_start();
    NoBallistics ballistics; NoFeedbackEngine engine;
    skeet::RageTrigonometry trig{};
    skeet::client::PlayerStateCache players;
    skeet::players::State adjustments;
    skeet::rage::ShotLogSettings settings{};
    skeet::misc::NormalLog normal;
    skeet::resolver_runtime::AttemptEngine attempts{};
    skeet::ShotFeedbackRuntime runtime{ballistics, engine, attempts, trig, players, adjustments, settings, normal};
    runtime.now = 2.25f; runtime.interval = runtime.receive_interval = 0.015625f;
    runtime.update_rate = 64; runtime.interpolation_ratio = 1;
    const unsigned char rework = 1;
    runtime.resolver_rework = &rework;
    skeet::events::StandaloneEventNameStorage event_names;
    skeet::script::Bridge scripts{event_names.storage()};
    skeet::ShotFeedbackState state{scripts};
    const skeet::RageVector actual{11, 0, 0};
    skeet::classify_shot_ray(state, record, &actual, nullptr, runtime);
    if (state.notices.size() != 1 || state.notices[0].reason != 2) {
        std::cerr << "FAIL: actual classifier did not publish prediction error\n"; return 1;
    }
    const auto logged_prediction_error = record;
    // A duplicate reconciliation must not emit another miss.
    skeet::classify_shot_ray(state, record, &actual, nullptr, runtime);
    record.words[0] = 0;
    const skeet::RageVector boundary{10.5f, 0, 0};
    skeet::classify_shot_ray(state, record, &boundary, nullptr, runtime);
    if (state.notices.size() != 2 || state.notices.back().reason != 0) {
        std::cerr << "FAIL: logging changed the 0.5-unit classifier boundary\n"; return 1;
    }
    const auto logged_boundary = record;
    skeet::rage::diagnostic_flush();
    std::ifstream log("skeet-resolver.log");
    std::string first, second, extra;
    for (std::string line;std::getline(log,line);) if(line.find("] MISS ")!=std::string::npos) {
        if(first.empty()) first=line; else if(second.empty()) second=line; else extra=line;
    }
    if (first.find("reason=prediction_error") == std::string::npos ||
        first.find("delta=1.000,0.000,0.000 dist=1.000") == std::string::npos ||
        first.find("age_ms=250.000") == std::string::npos ||
        second.find("reason=unknown_or_resolver") == std::string::npos || !extra.empty()) {
        std::cerr << "FAIL: production classifier file output, timing or deduplication\n"; return 1;
    }
    skeet::rage::diagnostic_stop();
    skeet::ShotFeedbackState unlogged{scripts};
    auto replay = before;
    skeet::classify_shot_ray(unlogged, replay, &actual, nullptr, runtime);
    if (std::memcmp(&replay, &logged_prediction_error, sizeof replay) != 0 ||
        unlogged.notices.size() != 1 || unlogged.notices[0].reason != state.notices[0].reason) {
        std::cerr << "FAIL diagnostic opt-in changed prediction-error state\n";
        return 1;
    }
    replay = before;
    skeet::classify_shot_ray(unlogged, replay, &boundary, nullptr, runtime);
    if (std::memcmp(&replay, &logged_boundary, sizeof replay) != 0 ||
        unlogged.notices.size() != 2 || unlogged.notices[1].reason != state.notices[1].reason) {
        std::cerr << "FAIL diagnostic opt-in changed classifier boundary state\n";
        return 1;
    }
    // New-policy fallback misses also require verified impact/model evidence,
    // even with all legacy experimental switches disabled.
    runtime.resolver_rework = nullptr;
    auto& policy = players.get(4)->resolver_policy;
    skeet::resolver_runtime::Options policy_options;
    policy_options.values[0] = int(skeet::resolver_runtime::Mode::hybrid);
    policy_options.values[unsigned(skeet::resolver_runtime::Setting::learning)] = 1;
    skeet::resolver_runtime::ResolverObservation observation;
    observation.entity = 0x1234; observation.tick = 79; observation.receive_tick = 80;
    observation.time = 2; observation.max_yaw = 58;
    observation.signals[0] = {1, 1};
    skeet::resolver_runtime::resolve(policy, observation, policy_options, 1);
    const auto* tracked = skeet::resolver_runtime::remember_shot(policy, 7, 100, 80, 79, 1, 100, 1);
    if (!tracked) { std::cerr << "FAIL policy shot not captured\n"; return 1; }
    replay = before; replay.state.record.header.flags = 4;
    const auto prior_attempt = players.get(4)->native.resolver_slots[2].attempt;
    skeet::classify_shot_ray(unlogged, replay, &boundary, nullptr, runtime);
    if (policy.misses || policy.total_misses || policy.shots[0].pending ||
        players.get(4)->native.resolver_slots[2].attempt != prior_attempt) {
        std::cerr << "FAIL missing impact taught a false resolver miss\n"; return 1;
    }
    skeet::classify_shot_ray(unlogged, replay, &boundary, nullptr, runtime);
    if (policy.misses || players.get(4)->native.resolver_slots[2].attempt != prior_attempt) {
        std::cerr << "FAIL duplicate policy classification changed selection\n"; return 1;
    }
    std::cout << "PASS native capture, classifier boundary, timing, duplicate logging and policy feedback gates\n";
    return 0;
}
