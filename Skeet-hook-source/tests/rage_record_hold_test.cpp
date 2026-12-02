// Offline coverage for held-record freshness, the lag-compensation window and
// the head -> body fallback. These are pure policy functions: no engine needed.
#include "skeet/movement/extrapolation_model.hpp"
#include "skeet/lagcomp/update_timing.hpp"
#include "skeet/client/player_state.hpp"
#include "skeet/rage_damage.hpp"
#include "skeet/rage/targeting.hpp"
#include "../src/rage/targeting_pipeline_detail.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

using namespace skeet;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}
struct Ring {
    std::vector<std::unique_ptr<lagcomp::LagRecord>> storage;
    lagcomp::RecordRing ring;
    // `ticks` newest first, e.g. {100, 99, 98}.
    explicit Ring(std::initializer_list<int> ticks, std::uint32_t player_flags = 1) {
        for (int tick : ticks) {
            auto record = std::make_unique<lagcomp::LagRecord>();
            std::memset(static_cast<void*>(record.get()), 0, sizeof(lagcomp::LagRecord));
            record->header.simulation_tick = tick;
            record->header.player_flags = player_flags;
            ring.records[ring.count++] = record.get();
            storage.push_back(std::move(record));
        }
    }
};

struct CommandOpportunity {
    bool ready;
    bool forecast_admitted;
    bool held_admitted;
    int forecast_damage;
    int held_head_damage;
    int held_body_damage;
};
int replay_opportunity(std::initializer_list<CommandOpportunity> commands) {
    int command_number = 100;
    for (const auto& sample : commands) {
        const auto number = command_number++;
        std::array<rage::TargetCandidate, 2> candidates{};
        auto& forecast = candidates[0];
        auto& held = candidates[1];
        forecast.entity_index = held.entity_index = 4;
        forecast.priority = 100;
        forecast.primary.damage = sample.forecast_damage;
        held.primary.damage = sample.held_head_damage;
        held.alternate_first.damage = sample.held_body_damage;
        held.flags = 8U;
        const std::array<std::uint32_t, 3> completed{
            unsigned(sample.forecast_admitted) | (unsigned(sample.held_admitted) << 1), 0, 0};
        rage::TargetBatch batch;
        if (completed[0]) {
            batch.count = 1;
            batch.candidates[0] = sample.forecast_admitted ? &forecast : &held;
        }
        const auto choice = rage::targeting_detail::select_ranked_records(
            batch, candidates, completed, [&](auto& candidate) {
                rage::TargetBatch one;
                one.count = 1;
                one.candidates[0] = &candidate;
                return rage::targeting_detail::select_ranked_point(one, true, false, true, -1, 1,
                    [](const auto& trial, const auto&, std::size_t, float& chance) {
                        chance = 1.0f;
                        return trial.primary.damage >= 25;
                    }).candidate != nullptr;
            });
        UserCommand command{};
        if (sample.ready && choice.candidate) {
            RageShotState shot{0, 40, 0, {}, number};
            RageShotCommitState commit{};
            rage::commit_target_choice(choice, shot, commit, command, 0, false, false);
            check(choice.candidate->primary.damage >= 25, "commit meets the lethal threshold");
        }
        if (command.buttons & 1U)
            return number;
    }
    return -1;
}
} // namespace

int main() {
    constexpr std::int32_t budget = 16;
    check(replay_opportunity({{false, true, true, 30, 0, 25}, {true, true, true, 24, 0, 25},
                              {true, true, false, 30, 0, 0}}) == 101,
          "sudden choke: held body fires on first ready command after forecast fails");
    check(replay_opportunity({{true, true, true, 24, 0, 24}, {true, true, true, 25, 0, 24}}) == 101,
          "repeated choke: forecast fires when it first reaches minimum damage");
    check(replay_opportunity({{true, false, true, 0, 24, 25}, {true, true, true, 28, 0, 0}}) == 100,
          "forecast exhaustion: held body fires before the update releases");
    check(replay_opportunity({{true, false, false, 0, 25, 25}, {true, false, true, 0, 25, 0}}) == 101,
          "record validation: rejected hold cannot fire before an eligible update");
    check(replay_opportunity({{true, false, true, 0, 24, 24}}) == -1,
          "one point below lethal never sets attack");

    const RageThresholdSettings configured{50, 60, true, 103, false};
    const auto normal = prepare_rage_thresholds(configured, 40, 0, 50, false);
    const auto override = prepare_rage_thresholds(configured, 40, 0, 50, true);
    check(rage_minimum_damage(normal.raw_minimum_damage, 25, 0, 0, 0) == 25,
          "configured 60 against 25 HP accepts lethal damage");
    check(rage_minimum_damage(override.raw_minimum_damage, 25, 0, 0, 0) == 28,
          "active 103 override requires HP plus three");
    check(rage_minimum_damage(0, 25, 4, 0.5f, 100) == 13,
          "zero preserves automatic damage calculation");
    {
        MovementSimulationRules rules{};
        rules.interval_per_tick = 1.0f / 64.0f;
        rules.gravity = 800.0f;
        Ring observed{100, 99, 98};
        for (std::size_t age = 0; age < observed.storage.size(); ++age) {
            auto& record = observed.storage[age]->header;
            record.origin[0] = 2.0f - float(age);
            record.velocity[0] = 64.0f;
        }
        check(fit_extrapolated_motion(observed.ring, rules, 4).has_value(),
              "steady moving control permits the bounded forecast");
        auto& newest = observed.storage.front()->header;
        newest.origin[0] = 1.0f;
        newest.velocity[0] = 0.0f;
        const bool stopped = fit_extrapolated_motion(observed.ring, rules, 2).has_value();
        check(!stopped && replay_opportunity({{true, stopped, true, 0, 24, 25}}) == 100,
              "stop invalidates a longer forecast and the held pose fires on the same command");
        newest.origin[0] = 0.0f;
        newest.velocity[0] = -64.0f;
        const bool reversed = fit_extrapolated_motion(observed.ring, rules, 2).has_value();
        check(!reversed && replay_opportunity({{true, reversed, true, 0, 24, 25}}) == 100,
              "reversal invalidates a longer forecast and the held pose fires on the same command");
    }
    // Sudden choke / charge with no prior choke history: one tick per record.
    {
        Ring r{100, 99, 98, 97};
        check(record_freshness_allowance(r.ring, budget) == 2, "no history -> forecast allowance 2");
        check(held_record_allowance(r.ring, budget) == budget, "no history -> held allowance is the budget");
        check(held_record_allowance(r.ring, budget) >= record_freshness_allowance(r.ring, budget),
              "held allowance never tighter than forecast allowance");
    }
    // Fakelag peeker that already choked 5 ticks: forecast allowance follows it.
    {
        Ring r{100, 95, 90};
        check(record_freshness_allowance(r.ring, budget) == 6, "choke 5 -> forecast allowance 6");
        check(held_record_allowance(r.ring, budget) == budget, "choke 5 -> held allowance is the budget");
    }
    // Long choke is still bounded by the command budget, never beyond it.
    {
        Ring r{100, 80, 60};
        check(record_freshness_allowance(r.ring, budget) <= budget, "forecast allowance bounded by budget");
        check(held_record_allowance(r.ring, budget) == budget, "held allowance bounded by budget");
    }
    // Small budget (e.g. restricted server): held never exceeds it either.
    {
        Ring r{100, 99};
        check(held_record_allowance(r.ring, 7) == 7, "held allowance follows a 7-tick budget");
    }
    // Airborne records may be forecast over a longer span than grounded ones;
    // an age beyond that is exactly what the hold path now covers.
    {
        lagcomp::LagRecordHeader air{}, ground{};
        air.player_flags = 0;
        ground.player_flags = 1;
        check(pose_extrapolation_limit(air) > pose_extrapolation_limit(ground),
              "airborne pose limit exceeds grounded");
        const float interval = 1.0f / 64.0f;
        check(!pose_receive_age(100 + 8, 100, interval, interval, pose_extrapolation_limit(ground)),
              "grounded age 8 cannot be forecast (hold path required)");
        check(pose_receive_age(100 + 8, 100, interval, interval, pose_extrapolation_limit(air)).has_value(),
              "airborne age 8 can be forecast");
        check(!pose_receive_age(100 + 20, 100, interval, interval, pose_extrapolation_limit(air)),
              "airborne age 20 exceeds every forecast limit");
    }
    {
        lagcomp::AirborneHistoryRollback rollback;
        check(!rollback.observe(110, 120, true), "first airborne observation establishes a baseline");
        check(!rollback.observe(110, 123, true) && rollback.allows_record(120),
              "ordinary airborne choke preserves the held pose");
        check(!rollback.observe(99, 122, true), "older receive tick cannot trigger rollback");
        check(rollback.observe(101, 124, true), "airborne regression marks a new timeline");
        check(!rollback.allows_record(120) && !rollback.allows_record(124),
              "pre-rollback buffered shot and rollback packet are rejected");
        check(!rollback.observe(101, 125, true) && !rollback.allows_recovery_pose(101, 125),
              "repeated simulation tick does not end recovery");
        check(!rollback.observe(102, 126, true) && rollback.allows_recovery_pose(102, 126),
              "first advancing post-rollback pose can be published below the old high-water mark");
        check(!rollback.allows_recovery_pose(110, 126), "normalized old pose cannot end recovery");
        check(!rollback.allows_record(120) && rollback.allows_record(126),
              "queued pre-rollback shot stays invalid after recovery");
        check(rollback.observe(97, 127, true) && !rollback.allows_record(126),
              "another rollback invalidates the previous recovery pose");

        lagcomp::AirborneHistoryRollback grounded;
        grounded.observe(110, 120, false);
        check(!grounded.observe(101, 124, false) && grounded.allows_record(120),
              "grounded regression does not activate the airborne guard");
    }
    // Server lag-compensation window: |delay - age| <= 0.2 s keeps the client tick.
    {
        const float interval = 1.0f / 64.0f, delay = 0.05f;
        check(lag_compensation_delta_ok(delay, 1000, 997, interval), "age 3 ticks inside window");
        check(lag_compensation_delta_ok(delay, 1000, 985, interval), "age 15 ticks inside window");
        check(!lag_compensation_delta_ok(delay, 1000, 983, interval), "age 17 ticks outside window");
        check(lag_compensation_delta_ok(0.0f, 1000, 988, interval), "age 12 ticks, no latency, inside window");
        check(!lag_compensation_delta_ok(0.0f, 1000, 986, interval), "age 14 ticks, no latency, outside window");
    }
    // Head primary + body point: the body is kept as the fallback even when the
    // user did not enable prefer-body, so a head that fails final hitchance
    // (unresolved) does not discard the admitted body point.
    {
        rage::TargetCandidate candidate{};
        candidate.prefer_body = false;
        std::vector<rage::TargetPoint> points(2);
        points[0].hitgroup = 1; points[0].damage = 100; points[0].priority = 0x200;
        points[1].hitgroup = 2; points[1].damage = 40;  points[1].priority = 0x100;
        rage::select_target_points(candidate, points, 0xFFFFFFFFu);
        check(candidate.primary.hitgroup == 1, "head stays the primary");
        check((candidate.flags & 8U) != 0, "body fallback flagged without prefer-body");
        check(candidate.alternate_first.hitgroup == 2, "body fallback is the chest point");
        // No body point at all: no fallback is invented.
        rage::TargetCandidate none{};
        std::vector<rage::TargetPoint> only_head(1);
        only_head[0].hitgroup = 1; only_head[0].damage = 100;
        rage::select_target_points(none, only_head, 0xFFFFFFFFu);
        check((none.flags & 8U) == 0, "no body point -> no fallback flag");
        // Primary already body: nothing to fall back to.
        rage::TargetCandidate body{};
        std::vector<rage::TargetPoint> only_body(1);
        only_body[0].hitgroup = 3; only_body[0].damage = 60;
        rage::select_target_points(body, only_body, 0xFFFFFFFFu);
        check((body.flags & 8U) == 0, "body primary -> no fallback flag");
    }
    // Safe points also win the priority tie when prefer-safe is disabled.
    // Their resolver votes can fail while an admitted regular body point can
    // still pass the same minimum damage and final hitchance requirements.
    {
        rage::TargetCandidate candidate{};
        candidate.health = 100;
        candidate.prefer_safe = false;
        std::vector<rage::TargetPoint> points(2);
        points[0].hitgroup = 3; points[0].damage = 87;
        points[0].flags = 1; points[0].priority = 0x480080;
        points[1].hitgroup = 3; points[1].damage = 84;
        points[1].priority = 0x480000;
        rage::select_target_points(candidate, points, 0xFFFFFFFFu);
        check((candidate.primary.flags & 1U) != 0, "safe body remains primary");
        check((candidate.flags & 8U) != 0,
              "safe primary retains regular fallback without prefer-safe");
        check(candidate.alternate_first.damage == 84 && !(candidate.alternate_first.flags & 1U),
              "fallback preserves admitted regular body damage");
    }
    {
        std::array<rage::TargetPoint, 3> points{};
        points[0].hitgroup = 2; points[0].damage = 111; points[0].priority = 300;
        points[1].hitgroup = 2; points[1].damage = 107; points[1].priority = 200;
        points[2].hitgroup = 3; points[2].damage = 100; points[2].priority = 100;
        for (const auto flags : {0U, 1U}) {
            points[0].flags = flags;
            rage::TargetCandidate candidate{};
            rage::select_target_points(candidate, points, ~0U);
            check(candidate.primary.hitgroup == 2, "chest remains the preferred point");
            rage::TargetBatch batch;
            batch.candidates[0] = &candidate;
            batch.count = 1;
            const auto choice = rage::targeting_detail::select_ranked_point(
                batch, true, false, true, -1.0f, 1.0f,
                [](const rage::TargetCandidate& trial, const rage::TargetCandidate&,
                    std::size_t, float& chance) {
                    chance = trial.primary.hitgroup == 3 ? 0.70f : 0.42f;
                    return trial.primary.damage >= 100 && chance >= 0.70f;
                });
            check(choice.candidate && candidate.primary.hitgroup == 3,
                  "admitted stomach point is checked after final chest rejection");
        }
    }
    {
        std::array<rage::TargetPoint, 3> points{};
        points[0].hitgroup = 3; points[0].damage = 31; points[0].priority = 300;
        points[1].hitgroup = 1; points[1].damage = 105; points[1].priority = 200;
        points[1].flags = 1;
        points[2].hitgroup = 1; points[2].damage = 100; points[2].priority = 100;
        const auto choose = [&](bool allow_regular_head) {
            rage::TargetCandidate candidate{};
            rage::select_target_points(candidate, points, ~0U, true);
            rage::TargetBatch batch;
            batch.candidates[0] = &candidate;
            batch.count = 1;
            const auto choice = rage::targeting_detail::select_ranked_point(
                batch, true, false, true, -1.0f, 1.0f,
                [&](const rage::TargetCandidate& trial, const rage::TargetCandidate&,
                    std::size_t, float& chance) {
                    chance = 1.0f;
                    return trial.primary.hitgroup == 3 ||
                           (allow_regular_head && !(trial.primary.flags & 1U));
                });
            return choice.candidate ? candidate.primary.hitgroup : -1;
        };
        check(choose(true) == 1, "pistol tries regular head before a higher-ranked body after safe head fails");
        check(choose(false) == 3, "pistol retains body fallback when both head points fail");
        rage::TargetCandidate explicit_body{};
        explicit_body.prefer_body = true;
        rage::select_target_points(explicit_body, points, ~0U, true);
        check(explicit_body.primary.hitgroup == 3, "pistol respects prefer-body policy");
    }
    {
        using namespace rage;
        client::PlayerStateCache players;
        float prediction_time = 0.0f;
        constexpr float interval = 1.0f / 64.0f;
        FiringReadinessBindings bindings{players, nullptr, nullptr, interval, 0.0f,
                                        prediction_time, 200, 0.5f, interval, true, true,
                                        true, 0, 0, 0, 0, 0.0f};
        TargetCandidate candidate{};
        candidate.entity_index = 4;
        const auto decide = [&](bool override_damage, bool ready, std::int32_t record_tick) {
            FiringState state{};
            state.flags = ready ? 0x400U : 0U;
            state.field_1d4 = 2;
            state.previous_tick = 1000;
            state.current_tick = 1014;
            state.marker = 74908;
            FiringTargetData target{candidate, record_tick, 0, false, override_damage};
            FiringBranchState branch{};
            FiringSharedState shared;
            client::Command command{};
            auto reason = FiringReadinessReason::unchecked;
            const auto outcome = evaluate_firing_readiness(state, target, branch, shared, command,
                                                          bindings, &reason);
            if (outcome == FiringReadiness::angles)
                check(branch.alternate_path && state.previous_tick == 1000,
                      "override uses ordinary firing timing");
            return reason;
        };
        check(decide(true, true, 997) == FiringReadinessReason::ready,
              "active damage override fires during the on-shot hold");
        check(decide(false, true, 997) == FiringReadinessReason::on_shot_timing,
              "on-shot timing remains when damage override is inactive");
        check(decide(true, false, 997) == FiringReadinessReason::weapon_timing,
              "damage override respects weapon readiness");
        check(decide(true, true, 980) == FiringReadinessReason::on_shot_timing,
              "damage override requires a usable record at the ordinary tick");
    }
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::puts("PASS: held-record allowance, lag-comp window, pistol selection and on-shot readiness");
    return 0;
}
