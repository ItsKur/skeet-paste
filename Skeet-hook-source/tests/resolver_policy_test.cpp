#include "skeet/resolver_runtime/policy.hpp"
#include "skeet/resolver_runtime/database.hpp"
#include "skeet/resolver_runtime/trace_support.hpp"
#include "skeet/resolver_runtime/record_policy.hpp"
#include "skeet/resolver_runtime/hypotheses.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <fstream>
#include <thread>
#include <chrono>
#include <ctime>
#include <bit>
using namespace skeet::resolver_runtime;
namespace {
void check(bool ok, const char* why) {
    if (!ok) { std::printf("FAIL: %s\n", why); std::exit(1); }
}
Options options(Mode mode = Mode::hybrid) {
    Options result;
    result.values[unsigned(Setting::mode)] = int(mode);
    result.values[unsigned(Setting::learning)] = 1;
    result.values[unsigned(Setting::classifier)] = 0;
    return result;
}
ResolverObservation observation(int tick = 10) {
    ResolverObservation o;
    o.entity = 0x1000; o.tick = tick; o.receive_tick = tick + 1;
    o.time = float(tick) / 64; o.max_yaw = 58;
    return o;
}
void modes_and_confidence() {
    PolicyState state;
    auto o = observation();
    auto config = options(Mode::legacy);
    o.signals[unsigned(Signal::trace)] = {1, 1};
    auto d = resolve(state, o, config, 2);
    check(!d.applied && d.attempt == 2, "Legacy leaves fallback selection untouched");
    config = options();
    d = resolve(state, o, config, 2);
    check(d.applied && d.attempt == 1 && d.yaw == -58, "Hybrid maps evidence to matching yaw hypothesis");
    o.signals[unsigned(Signal::pose)] = {2, 1};
    o.has_pose = true; o.pose = .1f;
    d = resolve(state, o, config, 2);
    check(!d.applied && d.attempt == 2, "equal opposing signals fail minimum confidence");
    config.values[unsigned(Setting::selection)] = 0;
    check(resolve(state, o, config, 2).attempt == 1, "priority policy uses first valid evidence");
    config = options(Mode::formula);
    o.signals[unsigned(Signal::pose)] = {};
    o.has_pose = false;
    check(!resolve(state, o, config, 2).applied, "Formula does not substitute trace for missing pose");
    o.has_pose = true; o.pose = .5f;
    check(!resolve(state, o, config, 2).votes[unsigned(Signal::pose)].valid(), "neutral pose abstains");
    o.pose = .97f;
    check(resolve(state, o, config, 2).attempt == 1, "Formula selects positive desync hypothesis");
    o.pose = std::numeric_limits<float>::quiet_NaN();
    check(!resolve(state, o, config, 2).applied, "nonfinite pose abstains");
    o.pose = .9f; o.speed = std::numeric_limits<float>::quiet_NaN();
    check(!resolve(state, o, config, 2).applied, "nonfinite observation falls back");
    o.speed = 0;
    config = options(Mode::automatic);
    o.pose = .1f; o.has_pose = true;
    o.signals = {}; o.signals[0] = {1, 1};
    resolve(state, o, config, 0);
    state.memory.signatures[0].signal_misses[unsigned(Signal::pose)] = 20;
    state.memory.signatures[0].mode_misses[unsigned(Mode::formula)] = 20;
    ++state.revision;
    check(resolve(state, o, config, 0).attempt == 1,
          "Auto continues to other signals when learned formula reliability falls below confidence");
    o.signals = {}; o.has_pose = false;
    check(!resolve(state, o, config, 2).applied, "Auto without evidence retains fallback");
    config = options(Mode::bruteforce);
    check(resolve(state, o, config, 2).brute, "explicit Bruteforce works without evidence");
    const auto before = state.next_record;
    resolve(state, o, config, 2);
    check(state.next_record == before, "unchanged observations use decision cache");
    resolve(state, o, config, 1);
    check(state.cached_fallback == 1 && state.next_record == before, "fallback changes recompute the same record");
}
void record_lifetime() {
    PolicyState state;
    auto config = options();
    for (int frame = 0; frame < 60; ++frame) {
        auto o = observation(10 + frame * 64 / 300);
        o.time = 1 + float(frame) / 300;
        resolve(state, o, config, 1);
    }
    check(state.next_record == 13, "200 ms of 300 fps observations retain one entry per tick");
    auto final = state.observation;
    ++final.receive_tick;
    resolve(state, final, config, 2);
    --final.receive_tick;
    resolve(state, final, config, 1);
    check(state.next_record == 14 &&
          remember_shot(state, 2, 101, final.tick, final.tick, 1, 100, 1, final.receive_tick) &&
          remember_shot(state, 3, 102, final.tick, final.tick, 2, 100, 1, final.receive_tick + 1),
          "same simulation tick retains distinct receive keys without duplicate entries");
    check(remember_shot(state, 1, 100, 10, 10, 4, 100, 1, 11) &&
          feedback(state, 1, 100, 10, true, 0, 100, 1), "held record learns a hit from raw attempt four");
    reset_policy_life(state);
    auto respawn = observation(23);
    respawn.discontinuity = true;
    resolve(state, respawn, config, 0);
    check(state.memory.signatures[0].states[0].hits[1] == 1 && !state.misses &&
          !state.missed_mask && state.last_hit == 3 && !tracked_shot(state, 2, 101, final.tick) &&
          !remember_shot(state, 1, 103, 10, 10, 4, 100, 1, 11),
          "death preserves learned weights and discards per-life evidence");
}
void fixed_profile_miss_streak() {
    PolicyState state;
    unsigned previous_brute = 3;
    const auto threshold = fixed_profile[Setting::miss_threshold];
    for (int i = 0; i < threshold + 3; ++i) {
        auto o = observation(10 + i);
        const auto d = resolve(state, o, fixed_profile, 0);
        check(d.brute == (i >= threshold), "brute starts at configured streak");
        if (d.brute) {
            check(d.attempt != previous_brute, "brute tries a different side after each miss");
            previous_brute = d.attempt;
        }
        check(remember_shot(state, i, 100 + i, o.tick, o.tick, d.attempt, 100, 1, o.receive_tick) &&
              feedback(state, i, 100 + i, o.tick, false, 0), "each side receives attributed feedback");
    }
}
void feedback_and_identity() {
    PolicyState state;
    auto config = options();
    auto o = observation(); o.signals[0] = {1, 1};
    auto d = resolve(state, o, config, 0);
    remember_shot(state, 1, 100, 10, 10, d.attempt, 100, 1);
    check(!feedback(state, 1, 100, 10, false, 1) && !state.misses, "spread never advances bruteforce");
    for (int reason = 2; reason <= 5; ++reason) {
        remember_shot(state, reason, 100 + reason, 10, 10, d.attempt, 100, 1);
        check(!feedback(state, reason, 100 + reason, 10, false, unsigned(reason)), "excluded outcome is not learned");
    }
    remember_shot(state, 7, 107, 10, 10, d.attempt, 100, 1);
    check(feedback(state, 7, 107, 10, false, 0) && state.misses == 1, "verified resolver miss is counted");
    check(!feedback(state, 7, 107, 10, false, 0) && state.misses == 1, "duplicate feedback is ignored");
    remember_shot(state, 8, 108, 10, 10, d.attempt, 100, 1);
    check(feedback(state, 8, 108, 10, false, 0) && state.misses == 2, "second attributed miss reaches threshold");
    o = observation(11);
    d = resolve(state, o, config, 0);
    check(d.brute, "automatic bruteforce triggers exactly at miss threshold");
    remember_shot(state, 9, 109, 11, 11, d.attempt, 100, 1);
    check(feedback(state, 9, 109, 11, true, 0, 20, 2), "partial hit is accepted with reduced quality");
    check(state.misses == 0 && state.last_hit == d.attempt, "hit clears consecutive misses");
    const auto& s = state.memory.signatures[0];
    check(s.states[0].hits[d.attempt] > .09f && s.states[0].hits[d.attempt] < .11f,
          "damage and mismatched hitgroup reduce hit weight");
    remember_shot(state, 10, 110, 11, 11, d.attempt, 100, 1);
    o = observation(12); o.entity = 0x2000;
    resolve(state, o, config, 0);
    check(!feedback(state, 10, 110, 11, true, 0, 100, 1), "slot reuse rejects late feedback");
    check(state.last_hit == 3 && !state.misses && state.yaw_count == 1, "replacement clears session evidence");
    const auto epoch = state.epoch;
    o = observation(1); o.entity = 0x2000;
    resolve(state, o, config, 0);
    check(state.epoch > epoch, "simulation rollback resets map/session state");
    PolicyState fallback_state;
    config = options(Mode::automatic);
    config.values[unsigned(Setting::miss_threshold)] = 1;
    o = observation();
    d = resolve(fallback_state, o, config, 0);
    check(!d.applied && d.trackable, "no-evidence fallback remains eligible for attributed feedback");
    remember_shot(fallback_state, 22, 122, 10, 10, 0, 100, 1);
    check(feedback(fallback_state, 22, 122, 10, false, 0), "fallback resolver miss can trigger recovery");
    check(resolve(fallback_state, observation(11), config, 0).brute,
          "Auto can enter bruteforce after a fallback miss without initial evidence");
}
void movement_and_classifier() {
    auto o = observation();
    check(classify_movement(o) == Movement::stand, "stand state");
    o.speed = 150; check(classify_movement(o) == Movement::run, "run state");
    o.speed = 50; check(classify_movement(o) == Movement::slowwalk, "estimated slowwalk state");
    o.duck = 1; check(classify_movement(o) == Movement::crouchwalk, "crouchwalk state");
    o.speed = 0; check(classify_movement(o) == Movement::crouch, "crouch state");
    o.grounded = false; check(classify_movement(o) == Movement::air_crouch, "air crouch precedes ground states");
    o.duck = 0; check(classify_movement(o) == Movement::air, "air state");
    PolicyState s;
    check(classify_aa(s) == AntiAim::unknown, "insufficient history remains unknown");
    s.yaw_count = s.yaw_next = 16;
    check(classify_aa(s) == AntiAim::static_yaw, "static classifier");
    for (unsigned i = 0; i < 16; ++i) s.yaws[i] = float(i * 25);
    check(classify_aa(s) == AntiAim::spin, "wrapped spin classifier");
    for (unsigned i = 0; i < 16; ++i) s.yaws[i] = i % 2 ? 50.0f : -50.0f;
    check(classify_aa(s) == AntiAim::jitter_alt, "alternating jitter classifier");
    for (unsigned i = 0; i < 16; ++i) s.yaws[i] = i % 2 ? float(25 + (i%5)*20) : -float(30+(i%4)*20);
    check(classify_aa(s) == AntiAim::jitter_random, "irregular jitter classifier");
    for (unsigned i = 0; i < 16; ++i) s.yaws[i] = (i/4) % 2 ? 60.0f : -60.0f;
    check(classify_aa(s) == AntiAim::switch_yaw, "switch classifier");
    const float jitter[]{-60,60,-60,60,70,-10,0,70,-10,80,-70,90,-10,0,70,-10};
    for (unsigned i = 0; i < 16; ++i) s.yaws[i] = jitter[i];
    check(classify_aa(s) == AntiAim::jitter, "general jitter classifier");
}
void body_and_settings() {
    ResolverSettings settings;
    check(settings.snapshot() == fixed_profile, "runtime uses fixed resolver profile");
    settings.cells[0].value = 900;
    settings.cells[unsigned(Setting::miss_threshold)].value = -1;
    check(settings.snapshot() == fixed_profile && fixed_profile.mode() == Mode::hybrid,
          "stored config values are ignored");
    auto config = options();
    config.values[unsigned(Setting::body)] = 1;
    check(body_aim(config, 50, 50) && !body_aim(config, 50, 49), "lethal damage threshold is inclusive");
    config.values[unsigned(Setting::body)] = 2;
    check(body_aim(config, 30, 0) && !body_aim(config, 31, 100), "HP condition is independent of lethality");
    config.values[unsigned(Setting::body)] = 3;
    check(body_aim(config, 80, 80) && body_aim(config, 30, 0), "combined body policy accepts either condition");
    config.values[0] = 0;
    check(!body_aim(config, 30, 100), "Legacy bypasses new body aim policy");
    check(!trace_support({0,0,0}).valid() && !trace_support({1,1,1}).valid(),
          "open and fully blocked traces do not invent a side");
    check(!trace_support({.9f,.8f,.2f}).valid(), "center dominance rejects trace direction");
    check(!trace_support({0,.5f,.51f}).valid(), "symmetric side traces abstain");
    check(trace_support({0,.8f,.2f}).attempt == 1 && trace_support({0,.2f,.8f}).attempt == 2,
          "asymmetric trace votes preserve side convention");
    check(!trace_support({0,std::numeric_limits<float>::quiet_NaN(),0}).valid(),
          "invalid trace fractions abstain");
}
void matrix_selection() {
    skeet::lagcomp::LagRecord record{};
    record.header.flags = 0x84;
    record.header.resolver_index = 1;
    record.header.simulation_tick = 10;
    record.header.receive_tick = 11;
    for (unsigned i = 0; i < 3; ++i) {
        auto& variant = record.alternatives[i];
        variant.state[0] = std::bit_cast<unsigned>(float(i * 20));
        variant.state[1] = std::bit_cast<unsigned>(float(int(i) * 40 - 40));
        for (auto& matrix : variant.matrices) {
            matrix = {};
            for (unsigned axis = 0; axis < 3; ++axis) matrix.rows[axis][axis] = 1;
            matrix.rows[0][3] = float(i * 100);
        }
    }
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        RecordedDecision cached;
        cached.tick = 10; cached.receive_tick = 11; cached.settings = options();
        cached.decision.attempt = attempt; cached.decision.applied = cached.decision.trackable = true;
        check(apply_record_decision(cached, record), "complete hypothesis can be committed after native animation publication");
        const unsigned index = yaw_variant_index(std::uint8_t(attempt));
        check(record.header.resolver_mode == attempt && record.header.animation_yaw == float(index * 20) &&
              record.matrices[0].rows[0][3] == float(index * 100) && cached.decision.yaw == record.header.animation_yaw,
              "attempt, yaw cache and hitbox matrices select the same actual rebuilt hypothesis");
        const float pose = (float(int(index) * 40 - 40) + 60) / 120;
        check(std::fabs(record.animation.pose_parameters[11] - pose) < .0001f,
              "body pose follows the selected matrix hypothesis");
    }
    RecordedDecision bad;
    bad.tick = 10; bad.receive_tick = 11; bad.settings = options();
    bad.decision.applied = bad.decision.trackable = true; bad.decision.attempt = 0;
    record.alternatives[1].matrices[0] = {};
    const float before = record.header.animation_yaw;
    check(!apply_record_decision(bad, record) && !bad.decision.trackable && record.header.animation_yaw == before,
          "incomplete or singular matrices cannot publish a new yaw or teach feedback");
}
void persistence() {
    const std::filesystem::path path = "resolver-policy-test.db";
    std::filesystem::remove(path);
    database_start(path);
    PlayerMemory p;
    p.identity = 76561198000000001ull; p.updated = std::uint64_t(std::time(nullptr));
    p.signatures[0].used = 1; p.signatures[0].updated = p.updated;
    p.signatures[0].states[0].hits[1] = 5;
    PlayerMemory loaded;
    for (int i = 0; i < 100 && !database_load(p.identity, loaded); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    database_save(p);
    database_stop();
    check(std::filesystem::exists(path), "persistence worker drains pending snapshot at shutdown");
    database_start(path);
    bool ready = false;
    for (int i = 0; i < 100 && !ready; ++i) {
        ready = database_load(p.identity, loaded);
        if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(ready && loaded.identity == p.identity && loaded.signatures[0].states[0].hits[1] == 5,
          "validated identity learning survives restart");
    PolicyState state;
    auto o = observation();
    o.identity = p.identity;
    const auto d = resolve(state, o, fixed_profile, 0);
    check(state.memory_loaded && d.votes[unsigned(Signal::memory)].valid(),
          "fixed runtime profile loads persisted learning");
    database_stop();
    { std::ofstream corrupt(path, std::ios::binary | std::ios::trunc); corrupt << "bad"; }
    const auto failures = database_health().failed;
    database_start(path);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    database_stop();
    check(database_health().failed > failures, "corrupt database is rejected without terminating gameplay");
    std::filesystem::remove(path);
}
void persistence_boundaries() {
    const std::filesystem::path path = "resolver-policy-bounds.db";
    std::filesystem::remove(path);
    const auto ready = [&](std::uint64_t identity, PlayerMemory& memory) {
        for (int i = 0; i < 500; ++i) {
            if (database_load(identity, memory)) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    };
    PlayerMemory p{}, restored{};
    p.identity = 76561198000000001ull;
    p.updated = std::uint64_t(std::time(nullptr));
    database_start(path);
    check(ready(p.identity, restored), "database worker becomes ready");
    for (unsigned i = 0; i < 1025; ++i) {
        auto item = p; item.identity += i;
        database_save(item);
    }
    auto expired = p;
    expired.identity += 2000; expired.updated -= 31ull * 86400;
    database_save(expired);
    auto invalid = p; invalid.identity = 3;
    database_save(invalid);
    database_stop();
    database_start(path);
    check(ready(p.identity, restored), "bounded database reloads");
    check(database_health().loaded <= 1024 && database_health().loaded > 0,
          "database bounds player storage");
    restored = {};
    check(database_load(expired.identity, restored) && !restored.identity, "expired players are not restored");
    check(database_load(invalid.identity, restored) && !restored.identity, "invalid Steam identities are never persisted");
    database_stop();
    {
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        const std::uint32_t incompatible_build = 0;
        file.seekp(8); file.write(reinterpret_cast<const char*>(&incompatible_build), 4);
    }
    auto failures = database_health().failed;
    database_start(path);
    check(ready(p.identity, restored), "incompatible build falls back to an empty ready database");
    database_stop();
    check(database_health().failed > failures && database_health().loaded == 0,
          "build mismatch cannot restore stale animation evidence");
    // Recreate a valid file, then corrupt a payload byte while retaining its header.
    database_start(path);
    check(ready(p.identity, restored), "recovery database becomes ready");
    database_save(p); database_stop();
    {
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        file.seekg(-1, std::ios::end); char byte = 0; file.get(byte);
        byte ^= 0x40; file.seekp(-1, std::ios::end); file.put(byte);
    }
    failures = database_health().failed;
    database_start(path);
    check(ready(p.identity, restored), "checksum failure keeps session operation available");
    database_stop();
    check(database_health().failed > failures && database_health().loaded == 0,
          "payload checksum catches corruption beyond the file header");
    std::filesystem::remove(path);
    failures = database_health().failed;
    database_start("resolver-missing-parent-for-test/resolver.db");
    check(ready(p.identity, restored), "missing persistence directory still permits session learning");
    database_save(p); database_stop();
    check(database_health().failed > failures, "write failure is observable without throwing into gameplay");
}
}
void misses_survive_choke_changes() {
    PolicyState state;
    auto config = options();
    config.values[unsigned(Setting::brute_sequence)] = 0;
    auto o = observation(); o.signals[0] = {1, 1}; o.choke = 1;
    auto d = resolve(state, o, config, 0);
    remember_shot(state, 1, 100, 10, 10, d.attempt, 100, 1);
    o = observation(11); o.signals[0] = {1, 1}; o.choke = 14;
    resolve(state, o, config, 0);
    check(feedback(state, 1, 100, 10, false, 0) && state.misses == 1,
          "miss fired under another choke bucket still counts");
    o = observation(12); o.signals[0] = {1, 1}; o.choke = 3;
    d = resolve(state, o, config, 0);
    remember_shot(state, 2, 101, 12, 12, d.attempt, 100, 1);
    check(feedback(state, 2, 101, 12, false, 0) && state.misses == 2, "choke flicker keeps miss streak");
    o = observation(13); o.choke = 14;
    d = resolve(state, o, config, 0);
    check(d.brute, "bruteforce engages despite fakelag changing choke");
    remember_shot(state, 3, 102, 13, 13, d.attempt, 100, 1);
    const auto hit_side = d.attempt;
    check(feedback(state, 3, 102, 13, true, 0, 100, 1) && !state.misses, "hit resets streak");
    config.values[unsigned(Setting::mode)] = int(Mode::bruteforce);
    o = observation(14); o.choke = 1;
    d = resolve(state, o, config, 0);
    check(d.brute && d.attempt == hit_side, "bruteforce rotation starts from the side that last hit");
}
int main() {
    HypothesisInput input{};
    input.maximum_yaw = 58;
    input.minimum_yaw = -58;
    input.eye_yaw = 90;
    input.record_flags = 8;
    input.pre_flick_yaw = 0;
    const auto shifted = solve_hypotheses(input);
    input.pre_flick_yaw.reset();
    check(solve_hypotheses(input)[1].yaw == 90, "unanchored central hypothesis follows the record");
    input.eye_yaw = 0;
    const auto expected = solve_hypotheses(input);
    for (unsigned i = 0; i < shifted.size(); ++i)
        check(shifted[i].yaw == expected[i].yaw, "all three shot hypotheses use the pre-flick anchor");

    modes_and_confidence(); feedback_and_identity(); movement_and_classifier(); body_and_settings();
    matrix_selection(); misses_survive_choke_changes(); record_lifetime(); fixed_profile_miss_streak();
    persistence(); persistence_boundaries();
    std::puts("PASS: resolver modes, confidence, feedback, identity, classification, body aim and persistence");
}
