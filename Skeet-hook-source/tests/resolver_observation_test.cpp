#include "skeet/rage/shot_feedback.hpp"
#include "skeet/lagcomp/history_resolver_update.hpp"
#include "skeet/lagcomp/receive_timing.hpp"
#include "skeet/movement/engine_collision.hpp"
#include "skeet/rage/settings.hpp"
#include "skeet/rage/resolver_log_capture.hpp"
#include "skeet/rage/targeting_commit.hpp"
#include "skeet/rage_safety.hpp"
#include "../src/rage/scanning_detail.hpp"
#include "skeet/misc/logs.hpp"
#include <bit>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <fstream>
#include <filesystem>
namespace {
#if defined(_M_IX86) || defined(__i386__)
long double __thiscall fixture_receive_time(void*) { return 1.25L; }
int __thiscall fixture_network_index(void*) { return 0; }
#else
float fixture_receive_time(void*) { return 1.25f; }
int fixture_network_index(void*) { return 0; }
#endif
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
    bool clip_saved_geometry = false;
    std::array<skeet::RageLocalHitbox, 2> boxes{{
        {1, {-1, -1, -1}, {1, 1, 1}, {}, 1, nullptr},
        {2, {-1, -1, -1}, {1, 1, 1}, {}, 1, nullptr},
    }};
    int current_command() override { return 0; }
    int local_player_index() override { return 1; }
    float engine_time() override { std::abort(); }
    skeet::ShotFeedbackEntity local_player() override { std::abort(); }
    skeet::ShotFeedbackEntity entity_by_index(int) override { return {}; }
    skeet::ShotFeedbackEntity entity_by_handle(unsigned) override { std::abort(); }
    std::span<const skeet::RageLocalHitbox> hitboxes(int, int) override { return boxes; }
    int clip_hitbox(const skeet::RageRay& ray, const skeet::RageLocalHitbox&,
                    const skeet::Matrix3x4& matrix, skeet::RageTrace& trace) override {
        if (!clip_saved_geometry)
            return clip_result;
        const skeet::RageVector center{matrix.rows[0][3], matrix.rows[1][3], matrix.rows[2][3]};
        return skeet::clip_rage_ray_to_capsule(ray, {center, center, 1}, trace);
    }
};
}
int main() {
    {
        NoBallistics engine;
        skeet::BallisticQuery bullet;
        bullet.base_damage = 88.0f;
        bullet.range = 8192.0f;
        bullet.range_modifier = 0.98f;
        const skeet::BallisticVector point{120.0f, 0.0f, 90.0f};
        const skeet::BallisticFilter filter{nullptr, 0, 0x0600400bU, 0x0600400bU, 1.0f};
        if (skeet::trace_ballistic_bullet(engine, 1, {0, 0, 0}, point, filter, bullet) <= 0 ||
            bullet.trace.end != point || bullet.point_count != 0) {
            std::cerr << "FAIL unobstructed uphill path must return direct damage\n";
            return 1;
        }
    }
    {
        using namespace skeet;
        NoBallistics engine;
        BallisticQuery bullet;
        bullet.base_damage = 25.9f;
        bullet.range = 1000.0f;
        bullet.range_modifier = 1.0f;
        bullet.weapon_id = 35; // Nova
        bullet.reserved = 4;
        RageScanHitbox body{};
        body.hitgroup = 2;
        body.capsule = {{120, 0, 0}, {120, 0, 0}, 5};
        const std::span<const RageScanHitbox> pose(&body, 1);
        const std::uint8_t penetration = 0;
        rage::FinalHitchanceSample input{nullptr, 0, penetration, 1, 2, {0, 0, 0},
            {120, 0, 0}, {120, 0, 0}, {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 100, 2,
            1.0f, 1.0f, true, {pose, pose, pose}, {}, {}, {}};
        input.captured_bullet = &bullet;
        const auto plan = rage::plan_final_hitchance(true, 0.75f, 0, 2, {});
        const std::array<RageSpreadSample, 128> samples{};
        rage::ScanPolicy policy{};
        policy.minimum_damage = input.minimum_damage;
        const auto minimum = rage::scan_detail::safe_damage_multiplier(
            policy, 100, bullet.base_damage, bullet.reserved, input.hitgroup);
        if (!rage_point_safe({input.origin, {1000, 0, 0}}, input.hitgroup, minimum,
                             input.hypotheses, input.box_clipper)) {
            std::cerr << "FAIL safe shotgun scan must consider the whole shot's damage\n";
            return 1;
        }
        if (rage::evaluate_final_hitchance_inline(engine, input, samples, plan).fraction < 0.75f) {
            std::cerr << "FAIL four safe shotgun pellets must meet the exact 100 damage threshold\n";
            return 1;
        }
        input.minimum_damage = 101;
        if (rage::evaluate_final_hitchance_inline(engine, input, samples, plan).fraction != 0) {
            std::cerr << "FAIL truncating each of four pellets gives 100 damage, below 101\n";
            return 1;
        }
    }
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
    {
        using namespace skeet;
        using namespace lagcomp;
        std::array<void*, 15> clock_slots{};
        clock_slots[14] = reinterpret_cast<void*>(&fixture_receive_time);
        void** clock = clock_slots.data();
        std::array<void*, 11> network_slots{};
        network_slots[10] = reinterpret_cast<void*>(&fixture_network_index);
        void** network = network_slots.data();
        alignas(void*) std::array<std::byte, 256> player{}, animation_state{};
        std::memcpy(player.data() + 8, &network, sizeof(network));
        float interval = 1.0f / 64, now = 2.0f;
        const int command_tick = 101;
        EntityNetvars fields{};
        fields.velocity = 32;
        fields.animation_layers = 64;
        EntityStateRuntime entity{fields, &clock, nullptr, interval, interval, command_tick,
                                  command_tick, nullptr, nullptr, {}, {}, {}, nullptr};
        resolver_runtime::ResolverSettings profile;
        HistoryRecordingConfiguration config{};
        config.resolver_settings = &profile;
        std::uint8_t overrides[20]{};
        void* unbound = nullptr;
        void* const* table = nullptr;
        EngineMovementCollision collision{{unbound, unbound, table}};
        std::uint32_t flags{};
        HistoryVelocityReconstructionBindings velocity{
            players, collision, nullptr, interval, {},
            {unbound, unbound, unbound, unbound, unbound, unbound},
            {}, {}, {}, {}, {}, {}, {}, {}, flags};
        resolver_runtime::EnvironmentEngine environment{{}, {}, {}, {}, ballistics, {}};
        HistoryResolverUpdateBindings bindings{entity, config, overrides, command_tick, table,
            now, now, command_tick, overrides[0], nullptr, {}, {}, {}, unbound, velocity,
            {}, environment};
        LagRecord record{};
        record.header.simulation_tick = 79;
        record.header.receive_tick = sample_receive_tick(&clock, interval);
        auto& owner = *players.get(6);
        apply_policy(owner, player.data(), animation_state.data(), {79, 79, 1}, 0, 0.f,
                     0.f, .97f, std::nullopt, {0, 58, 0, 0}, bindings);
        auto& policy = owner.resolver_policy;
        if (record.header.receive_tick == command_tick ||
            !resolver_runtime::remember_shot(policy, 6, command_tick, 79,
                record.header.simulation_tick, policy.decision.attempt, 100, 1,
                record.header.receive_tick) ||
            !resolver_runtime::tracked_shot(policy, 6, command_tick, 79)) {
            std::cerr << "FAIL production observation did not match the record clock\n"; return 1;
        }
    }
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
    if (policy.misses || policy.shots[0].pending ||
        players.get(4)->native.resolver_slots[2].attempt != prior_attempt) {
        std::cerr << "FAIL missing impact taught a false resolver miss\n"; return 1;
    }
    skeet::classify_shot_ray(unlogged, replay, &boundary, nullptr, runtime);
    if (policy.misses || players.get(4)->native.resolver_slots[2].attempt != prior_attempt) {
        std::cerr << "FAIL duplicate policy classification changed selection\n"; return 1;
    }

    using skeet::events::ShotEventKind;
    skeet::ShotFeedbackState events{scripts};
    events.events.enabled = true;
    auto later_shot = before;
    later_shot.words[1] = 101;
    later_shot.words[5] = 8;
    later_shot.state.words[1] = 6;
    events.pending = {before, later_shot};
    events.events.feedback = {{ShotEventKind::hurt, {6, 2, 25, 0}}};
    skeet::reconcile_shot_feedback(events, runtime);
    if (!events.notices.empty() || events.pending.size() != 2) {
        std::cerr << "FAIL reordered hurt was retired before its fire event\n"; return 1;
    }
    events.events.feedback = {{ShotEventKind::fire, {0}}, {ShotEventKind::fire, {0}}};
    skeet::reconcile_shot_feedback(events, runtime);
    if (events.notices.size() != 1 || events.notices[0].kind != skeet::ShotFeedbackNoticeKind::hit ||
        events.notices[0].shot.id != 8 || events.pending.size() != 1) {
        std::cerr << "FAIL delayed event joined the wrong consecutive shot\n"; return 1;
    }
    runtime.now = 2.5f;
    skeet::reconcile_shot_feedback(events, runtime);
    skeet::reconcile_shot_feedback(events, runtime);
    if (events.notices.size() != 2 || events.notices[1].shot.id != 7 || events.notices[1].reason != 5 ||
        !events.pending.empty() || players.get(4)->native.resolver_slots[2].attempt != prior_attempt) {
        std::cerr << "FAIL missing events lacked one unconfirmed outcome without learning\n"; return 1;
    }

    runtime.now = 2.25f;
    events.pending = {before};
    events.events.feedback = {{ShotEventKind::fire, {0}}, {ShotEventKind::death, {4}}};
    skeet::reconcile_shot_feedback(events, runtime);
    if (events.notices.size() != 2) {
        std::cerr << "FAIL death prevented waiting for a delayed lethal hurt\n"; return 1;
    }
    events.events.feedback = {{ShotEventKind::hurt, {4, 1, 90, 0}}};
    skeet::reconcile_shot_feedback(events, runtime);
    if (events.notices.size() != 3 || events.notices.back().kind != skeet::ShotFeedbackNoticeKind::hit) {
        std::cerr << "FAIL hurt following death did not resolve the shot once\n"; return 1;
    }

    auto pose_shot = before;
    auto& saved = pose_shot.state.record;
    pose_shot.state.words[3] = std::bit_cast<unsigned>(25.0f);
    pose_shot.words[29] = std::bit_cast<unsigned>(1000.0f);
    pose_shot.words[30] = std::bit_cast<unsigned>(1.0f);
    pose_shot.words[32] = std::bit_cast<unsigned>(30.0f);
    saved.header.flags = 0x84u;
    saved.header.resolver_index = 3;
    const auto fill_pose = [](auto& matrices, float y) {
        for (auto& matrix : matrices)
            matrix = {{{1, 0, 0, 25}, {0, 1, 0, y}, {0, 0, 1, 0}}};
    };
    fill_pose(saved.matrices, 0);
    for (auto& alternative : saved.alternatives)
        fill_pose(alternative.matrices, 5);
    engine.clip_saved_geometry = true;
    runtime.now = 2.5f;
    const auto replay_impact = [&](float x, float y) {
        events.pending = {pose_shot};
        events.events.feedback = {{ShotEventKind::impact, {std::bit_cast<unsigned>(x), std::bit_cast<unsigned>(y), 0}},
                                  {ShotEventKind::fire, {0}}};
        skeet::reconcile_shot_feedback(events, runtime);
        return events.notices.back().reason;
    };
    if (replay_impact(30, 4) != 1 || replay_impact(17, 0) != 6 || replay_impact(30, 0) != 0) {
        std::cerr << "FAIL rays did not distinguish spread, obstruction and resolver evidence\n"; return 1;
    }
    const auto valid_flags = pose_shot.words[0];
    for (const auto timing_flag : {2u, 4u, 8u, 0x10u}) {
        pose_shot.words[0] = valid_flags | timing_flag;
        if (replay_impact(30, 0) != 5) {
            std::cerr << "FAIL invalid shot history attributed a resolver miss\n"; return 1;
        }
    }
    pose_shot.words[0] = valid_flags;
    // All poses intersect at the torso. Only the fired pose intersects at the aimed head.
    saved.matrices[1].rows[0][3] = 20.0f;
    for (auto& alternative : saved.alternatives)
        alternative.matrices[1] = saved.matrices[1];
    saved.header.resolver_mode = 4;
    pose_shot.words[5] = 9;
    if (!skeet::resolver_runtime::remember_shot(policy, 9, 100, 80, 79, 4, 100, 1)) {
        std::cerr << "FAIL raw resolver mode did not match the tracked side\n"; return 1;
    }
    events.pending = {pose_shot};
    events.events.feedback = {
        {ShotEventKind::impact, {std::bit_cast<unsigned>(30.0f), 0, 0}},
        {ShotEventKind::impact, {std::bit_cast<unsigned>(30.0f), std::bit_cast<unsigned>(4.0f), 0}},
        {ShotEventKind::fire, {0}},
    };
    skeet::reconcile_shot_feedback(events, runtime);
    if (events.notices.back().reason != 0 || policy.misses != 1 || policy.impact.attempt != 2 ||
        players.get(4)->native.resolver_slots[3].attempt != 5) {
        std::cerr << "FAIL first of two impacts did not distinguish the aimed hitbox and vote\n"; return 1;
    }
    auto update = saved;
    ++update.header.receive_tick;
    fill_pose(update.matrices, 5);
    auto& history = players.get(4)->history;
    history.records[0] = &update;
    history.count = 1;
    if (replay_impact(30, 0) != 2) {
        std::cerr << "FAIL later movement did not supersede a likely resolver miss\n"; return 1;
    }
    history.count = 0;
    events.pending = {before, later_shot};
    events.pending[0].words[3] = 114; // generated Double Tap command
    events.evidence = {{7, 100, false, false, false, 0, {}, {}},
                       {8, 101, false, false, false, 0, {}, {}}};
    policy.shots[0] = {};
    policy.shots[0].pending = true;
    policy.shots[0].id = 7;
    policy.shots[0].command = 100;
    policy.shots[0].tick = skeet::ShotRecordView{events.pending[0]}.record_tick();
    const auto notice_count = events.notices.size();
    skeet::discard_unsent_shot(events, players, 100);
    skeet::discard_unsent_shot(events, players, 100);
    if (events.pending.size() != 1 || events.pending[0].words[1] != 101 ||
        events.evidence.size() != 1 || events.evidence[0].command != 101 ||
        policy.shots[0].pending || events.notices.size() != notice_count) {
        std::cerr << "FAIL rollback cancellation retired the wrong shot or produced feedback\n";
        return 1;
    }
    std::cout << "PASS native capture, classifier timing, reordered feedback and learning gates\n";
    return 0;
}
