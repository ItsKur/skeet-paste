#include "skeet/resolver_runtime/policy.hpp"
#include "skeet/resolver_runtime/database.hpp"
#include <algorithm>
#include <cmath>
#include <ctime>

namespace skeet::resolver_runtime {
namespace {
float angle(float x) noexcept { return std::isfinite(x) ? std::remainder(x, 360.0f) : 0; }
unsigned pose_attempt(float x, float limit) noexcept {
    return std::fabs(x) < limit * .3f ? 0u : x > 0 ? 1u : 2u;
}
SignatureMemory& signature(PlayerMemory& memory, unsigned key) noexcept {
    for (auto& entry : memory.signatures)
        if (entry.used && entry.signature == key) return entry;
    auto* chosen = &memory.signatures.front();
    for (auto& entry : memory.signatures) {
        if (!entry.used) { chosen = &entry; break; }
        if (entry.updated < chosen->updated) chosen = &entry;
    }
    *chosen = {};
    chosen->used = 1;
    chosen->signature = key;
    chosen->updated = std::uint64_t(std::time(nullptr));
    return *chosen;
}
unsigned best_attempt(const Effectiveness& data, unsigned sequence, Movement state,
                      unsigned misses, float now, unsigned last_hit, unsigned missed) noexcept {
    constexpr unsigned sequences[7][3]{{0,1,2},{1,2,0},{2,1,0},{0,2,1},{0,1,2},{1,0,2},{2,0,1}};
    const auto* order = sequences[sequence ? unsigned(state) : 0];
    if (sequence < 2) {
        // Start the rotation from the side that last hit instead of snapping back to order[0].
        unsigned base = 0;
        for (unsigned i = 0; i < 3; ++i)
            if (order[i] == last_hit) base = i;
        return order[(base + misses) % 3];
    }
    float best = -1e9f;
    unsigned result = order[0];
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned a = order[(i + misses) % 3];
        const float age = now - data.recency[a];
        const float penalty = data.recency[a] > 0 && age >= 0 ? std::exp(-age / 10.0f) : 0;
        const float general = (data.hits[a] + 1) / (data.hits[a] + data.misses[a] + 2);
        const float brute = (data.brute_hits[a] + 1) / (data.brute_hits[a] + data.brute_misses[a] + 2);
        const float value = .7f * general + .3f * brute - .35f * penalty -
                            (missed >> a & 1u ? 1.0f : 0.0f);
        if (value > best) { best = value; result = a; }
    }
    return result;
}
}
Options ResolverSettings::snapshot() const noexcept {
    return fixed_profile;
}
void register_settings(ConfigRegistries& registry, ResolverSettings& settings) noexcept {
    for (auto& cell : settings.cells) append_config_link(registry.descriptors, cell);
}
bool Vote::valid() const noexcept {
    return attempt < 3 && std::isfinite(weight) && weight > 0 && weight <= 1;
}
Movement classify_movement(const ResolverObservation& o) noexcept {
    const bool crouched = o.duck >= .5f, moving = o.speed > 5;
    if (!o.grounded) return crouched ? Movement::air_crouch : Movement::air;
    if (crouched) return moving ? Movement::crouchwalk : Movement::crouch;
    return !moving ? Movement::stand : o.speed <= 85 ? Movement::slowwalk : Movement::run;
}
AntiAim classify_aa(const PolicyState& state) noexcept {
    if (state.yaw_count < 6) return AntiAim::unknown;
    const unsigned count = std::min(state.yaw_count, unsigned(state.yaws.size()));
    float absolute_sum = 0, sum = 0, variance = 0;
    unsigned flips = 0, large = 0, quiet = 0;
    float previous = 0;
    for (unsigned i = 1; i < count; ++i) {
        const auto at = (state.yaw_next + state.yaws.size() - count + i) % state.yaws.size();
        const auto before = (at + state.yaws.size() - 1) % state.yaws.size();
        const float d = angle(state.yaws[at] - state.yaws[before]);
        absolute_sum += std::fabs(d); sum += d; variance += d*d;
        if (std::fabs(d) > 25) ++large;
        if (std::fabs(d) < 5) ++quiet;
        if (i > 1 && d * previous < -25) ++flips;
        previous = d;
    }
    const float n = float(count - 1), mean = absolute_sum / n;
    if (mean < 5) return AntiAim::static_yaw;
    if (mean > 10 && std::fabs(sum) > absolute_sum * .85f) return AntiAim::spin;
    if (flips >= count - 3 && large >= count - 3) {
        const float spread = variance / n - mean*mean;
        return spread < 100 ? AntiAim::jitter_alt : AntiAim::jitter_random;
    }
    if (large >= 2 && quiet >= 2) return AntiAim::switch_yaw;
    if (large >= 2 && flips >= 2) return AntiAim::jitter;
    return AntiAim::unknown;
}
ResolverDecision resolve(PolicyState& state, const ResolverObservation& o, const Options& settings,
                         unsigned fallback) noexcept {
    // Reset only source-owned state; native ABI storage and history are untouched.
    const bool changed = state.entity != o.entity || state.identity != o.identity ||
                         o.tick < state.observation.tick || o.time < state.observation.time;
    if (changed || (o.discontinuity && state.observation.tick >= 0)) {
        reset_policy(state);
        state.entity = o.entity; state.identity = o.identity;
        state.memory.identity = o.identity;
    }
    if (state.observation.tick == o.tick && state.observation.receive_tick == o.receive_tick &&
        state.settings == settings && state.cached_revision == state.revision &&
        state.cached_fallback == fallback && state.observation.time == o.time &&
        state.observation.eye == o.eye && state.observation.feet == o.feet &&
        state.observation.pose == o.pose && state.observation.playback == o.playback &&
        state.observation.max_yaw == o.max_yaw && state.observation.speed == o.speed &&
        state.observation.duck == o.duck && state.observation.lby == o.lby &&
        state.observation.grounded == o.grounded && state.observation.choke == o.choke &&
        state.observation.has_pose == o.has_pose && state.observation.has_playback == o.has_playback &&
        state.observation.signals == o.signals && state.observation.pre_flick_yaw == o.pre_flick_yaw)
        return state.decision;
    if (state.observation.tick != o.tick) {
        state.yaws[state.yaw_next++ % state.yaws.size()] = angle(o.eye);
        state.yaw_count = std::min(state.yaw_count + 1, unsigned(state.yaws.size()));
    }
    state.settings = settings; state.observation = o;
    ResolverDecision d;
    d.movement = classify_movement(o);
    d.aa = settings[Setting::classifier] ? classify_aa(state) : AntiAim::unknown;
    d.signature = (settings[Setting::classifier] == 2 ? unsigned(d.aa) : 0u) * 4u +
                  unsigned(std::min(3, std::max(0, o.choke - 1) / 4));
    // The choke bucket and the classifier both flicker tick to tick against fakelag/jitter.
    // Only a change of AA class invalidates side evidence, and the miss streak is never reset
    // here, so auto-bruteforce can actually reach its threshold.
    if (d.signature / 4u != state.decision.signature / 4u && d.aa != AntiAim::unknown &&
        AntiAim(state.decision.signature / 4u) != AntiAim::unknown) {
        state.last_hit = 3; state.impact = {}; state.missed_mask = 0;
    }
    d.attempt = fallback < 3 ? fallback : 0;
    const float anchor = o.pre_flick_yaw.value_or(o.eye);
    d.yaw = angle(anchor + (d.attempt == 1 ? -o.max_yaw : d.attempt == 2 ? o.max_yaw : 0));
    auto finish = [&]() {
        state.decision = d; state.cached_revision = state.revision; state.cached_fallback = fallback;
        // Publication and the player override both consume the newest entry.
        unsigned slot = state.next_record;
        const auto count = std::min<std::size_t>(slot, state.records.size());
        for (unsigned age = 0; age < count; ++age) {
            const unsigned previous = state.next_record - age - 1;
            const auto& cached = state.records[previous % state.records.size()];
            if (cached.tick != o.tick) break;
            if (cached.receive_tick != o.receive_tick) continue;
            slot = state.next_record - 1;
            for (auto i = previous; i != slot; ++i)
                state.records[i % state.records.size()] = state.records[(i + 1) % state.records.size()];
            break;
        }
        if (slot == state.next_record) ++state.next_record;
        state.records[slot % state.records.size()] = {o.tick, o.receive_tick, d, settings, o.pre_flick_yaw};
        return d;
    };
    if (!settings.active()) return finish();
    if (!std::isfinite(o.eye) || !std::isfinite(o.feet) || !std::isfinite(o.max_yaw) ||
        !std::isfinite(o.speed) || o.speed < 0 || !std::isfinite(o.duck) || o.duck < 0 || o.duck > 1 ||
        o.tick < 0 || o.max_yaw <= 0 || o.max_yaw > 180 || !std::isfinite(o.time) || o.choke < 1 || o.choke > 16) {
        d.reason = "invalid-observation"; return finish();
    }
    d.trackable = true;
    // A busy database can leave a session-only snapshot; never overwrite a stored player with it.
    if (settings[Setting::learning] == 2 && o.identity && !state.memory_loaded && !state.memory.updated)
        state.memory_loaded = database_load(o.identity, state.memory);
    auto& memory = signature(state.memory, d.signature);
    auto& effectiveness = memory.states[unsigned(d.movement)];
    d.votes = o.signals;
    const auto set_vote = [&](Signal signal, unsigned attempt, float weight) {
        auto& v = d.votes[unsigned(signal)];
        if (!v.valid()) v = {attempt, weight};
    };
    if (!settings[Setting::trace]) d.votes[unsigned(Signal::trace)] = {};
    d.freestanding = d.votes[unsigned(Signal::trace)].valid() &&
                     d.votes[unsigned(Signal::trace)].attempt != 0;
    // Formula is an experimental bounded estimate, never a claim of server yaw.
    if (settings[Setting::formula] && o.has_pose && std::isfinite(o.pose) &&
        o.pose >= 0 && o.pose <= 1 && std::fabs(o.pose * 2 - 1) >= .3f) {
        float delta = (o.pose * 2 - 1) * o.max_yaw;
        float support = .65f;
        if (settings[Setting::formula] == 2 && o.has_playback && std::isfinite(o.playback) &&
            o.playback >= 0 && o.playback <= 10) {
            const float motion = std::clamp(o.speed / 260.0f, 0.0f, 1.0f);
            const float coefficient = std::clamp(1 - .25f*motion - .15f*o.duck, .5f, 1.0f);
            const float choke_scale = 1 / (1 + .03f * float(o.choke - 1));
            delta *= coefficient * choke_scale * std::clamp(o.playback, .5f, 1.5f);
            support = .7f * choke_scale;
        }
        set_vote(Signal::pose, pose_attempt(std::clamp(delta, -o.max_yaw, o.max_yaw), o.max_yaw), support);
    } else d.votes[unsigned(Signal::pose)] = {};
    if (std::isfinite(o.lby) && o.grounded && o.speed > 85)
        set_vote(Signal::lby, pose_attempt(angle(o.eye - o.lby), o.max_yaw), .65f);
    if (state.last_hit < 3 && o.time >= state.last_hit_time && o.time - state.last_hit_time < 5)
        set_vote(Signal::last_hit, state.last_hit, .75f);
    if (state.impact.valid() && o.time >= state.impact_time && o.time - state.impact_time < 2)
        set_vote(Signal::impact, state.impact.attempt, state.impact.weight);
    if (settings[Setting::learning]) {
        unsigned best = 0; float support = 0;
        for (unsigned a = 0; a < 3; ++a) {
            const float n = effectiveness.hits[a] + effectiveness.misses[a];
            const float p = (effectiveness.hits[a] + 1) / (n + 2);
            if (n >= 3 && p > support) { best = a; support = p; }
        }
        if (support) set_vote(Signal::memory, best, support);
    }
    const bool brute = settings.mode() == Mode::bruteforce ||
        (settings[Setting::auto_brute] && state.misses >= unsigned(settings[Setting::miss_threshold]));
    if (brute) {
        d.attempt = best_attempt(effectiveness, unsigned(settings[Setting::brute_sequence]),
                                d.movement, state.misses, o.time,
                                state.last_hit < 3 && o.time - state.last_hit_time < 5 ? state.last_hit : 3u,
                                state.missed_mask);
        d.brute = d.applied = true; d.reason = "bruteforce";
    } else {
        std::array<float, 3> scores{};
        float total = 0;
        constexpr unsigned priority[]{6, 0, 2, 1, 3, 4, 5};
        constexpr unsigned automatic_priority[]{6, 3, 0, 2, 1, 4, 5};
        for (unsigned rank = 0; rank < signal_count; ++rank) {
            const unsigned i = settings.mode() == Mode::automatic ? automatic_priority[rank] : priority[rank];
            const auto& v = d.votes[i];
            if (!v.valid() || (settings.mode() == Mode::formula && i != unsigned(Signal::pose))) continue;
            // A hypothesis that just verified-missed is disproven until a hit or all three are tried.
            if (state.missed_mask >> v.attempt & 1u) continue;
            float weight = v.weight;
            if (settings[Setting::learning]) {
                const float n = memory.signal_hits[i] + memory.signal_misses[i];
                if (n >= 3) weight *= .5f + (memory.signal_hits[i] + 1) / (n + 2);
                if (settings.mode() == Mode::automatic) {
                    const auto source_mode = i == unsigned(Signal::pose) ? unsigned(Mode::formula) : unsigned(Mode::hybrid);
                    const float trials = memory.mode_hits[source_mode] + memory.mode_misses[source_mode];
                    if (trials >= 5) weight *= .5f + (memory.mode_hits[source_mode] + 1) / (trials + 2);
                }
            }
            if (settings[Setting::disagreement] == 2 && settings[Setting::learning]) {
                float correlation = 0;
                for (unsigned j = 0; j < signal_count; ++j) {
                    if (j == i || !d.votes[j].valid()) continue;
                    const auto k = i * signal_count + j;
                    const float n = memory.agreement[k] + memory.disagreement[k];
                    if (n >= 3) correlation += memory.agreement[k] / n;
                }
                weight /= 1 + correlation;
            }
            scores[v.attempt] += weight; total += weight;
            const bool auto_priority = settings.mode() == Mode::automatic &&
                (i == unsigned(Signal::movement) || i == unsigned(Signal::pose)) &&
                weight * 100 >= settings[Setting::confidence];
            if (!settings[Setting::selection] || auto_priority) break;
        }
        const auto winner = unsigned(std::max_element(scores.begin(), scores.end()) - scores.begin());
        d.confidence = total > 0 ? std::min(scores[winner] / total, scores[winner]) : 0;
        if (total > 0 && d.confidence * 100 >= settings[Setting::confidence]) {
            d.attempt = winner; d.applied = true; d.reason = "evidence";
        } else d.reason = total > 0 ? "low-confidence" : "no-evidence";
        // Never re-fire a hypothesis that just missed: rotate to the next untried side.
        if (!d.applied && (state.missed_mask >> d.attempt & 1u)) {
            for (unsigned step = 1; step < 3; ++step) {
                const unsigned a = (d.attempt + step) % 3;
                if (!(state.missed_mask >> a & 1u)) {
                    d.attempt = a; d.applied = true; d.reason = "rotate-after-miss";
                    break;
                }
            }
        }
    }
    d.yaw = angle(anchor + (d.attempt == 1 ? -o.max_yaw : d.attempt == 2 ? o.max_yaw : 0));
    return finish();
}
void reset_policy(PolicyState& state) noexcept {
    if (state.settings[Setting::learning] == 2 && state.memory_loaded && state.memory.updated)
        database_save(state.memory);
    const auto epoch = state.epoch + 1;
    state = {};
    state.epoch = epoch;
}
void reset_policy_life(PolicyState& state) noexcept {
    if (state.observation.tick < 0) return;
    const auto memory = state.memory;
    const auto entity = state.entity;
    const auto identity = state.identity;
    const bool loaded = state.memory_loaded;
    reset_policy(state);
    state.memory = memory;
    state.entity = entity;
    state.identity = identity;
    state.memory_loaded = loaded;
}
const FiredDecision* remember_shot(PolicyState& state, int id, int command, int tick, int record_tick,
                   unsigned attempt, int damage, int group, int receive_tick) noexcept {
    for (const auto& shot : state.shots)
        if (shot.id == id && shot.command == command && shot.tick == tick) return &shot;
    for (unsigned age = 0; age < state.records.size(); ++age) {
        const auto& record = state.records[(state.next_record + state.records.size() - 1 - age) % state.records.size()];
        if (record.tick != record_tick || !record.settings.active() || !record.decision.trackable ||
            (receive_tick != -1 && receive_tick != record.receive_tick) ||
            record.decision.attempt != attempt % 3) continue;
        auto& shot = state.shots[state.next_shot++ % state.shots.size()];
        shot = {
            id, command, tick, state.identity, state.epoch, record.decision, record.settings, damage, group, true};
        return &shot;
    }
    return nullptr;
}
bool tracked_shot(const PolicyState& state, int id, int command, int tick) noexcept {
    for (const auto& shot : state.shots)
        if (shot.id == id && shot.command == command && shot.tick == tick &&
            shot.epoch == state.epoch && shot.identity == state.identity) return true;
    return false;
}
bool feedback(PolicyState& state, int id, int command, int tick, bool hit, unsigned reason,
              int damage, int group) noexcept {
    for (auto& shot : state.shots) {
        if (!shot.pending || shot.id != id || shot.command != command || shot.tick != tick) continue;
        shot.pending = false;
        if (shot.epoch != state.epoch || shot.identity != state.identity ||
            (!hit && reason != 0) || (hit && damage <= 0)) return false;
        const auto& d = shot.decision;
        const unsigned attempt = d.attempt;
        if (attempt >= 3) return false;
        // Count every verified resolver miss/hit for this target; the volatile signature
        // used to drop most of them, so bruteforce never advanced.
        if (hit) {
            state.misses = 0; state.missed_mask = 0;
            state.last_hit = attempt; state.last_hit_time = state.observation.time;
        } else {
            ++state.misses;
            state.missed_mask |= 1u << attempt;
            if (state.missed_mask == 7u) state.missed_mask = 1u << attempt;
        }
        ++state.revision;
        if (!shot.settings[Setting::learning]) return true;
        auto& s = signature(state.memory, d.signature);
        auto& e = s.states[unsigned(d.movement)];
        float quality = 1;
        if (hit && shot.settings[Setting::feedback]) {
            quality = std::clamp(float(damage) / float(std::max(1, shot.expected_damage)), .1f, 1.0f);
            if (group != shot.expected_group) quality *= .5f;
        }
        // Exponential decay bounds old evidence and permits adaptation.
        for (unsigned a = 0; a < 3; ++a) {
            e.hits[a] *= .98f; e.misses[a] *= .98f;
            e.brute_hits[a] *= .98f; e.brute_misses[a] *= .98f;
        }
        (hit ? e.hits[attempt] : e.misses[attempt]) += quality;
        if (d.brute) (hit ? e.brute_hits[attempt] : e.brute_misses[attempt]) += quality;
        e.recency[attempt] = hit ? 0 : state.observation.time;
        const auto mode = unsigned(shot.settings.mode());
        (hit ? s.mode_hits[mode] : s.mode_misses[mode]) += quality;
        for (unsigned i = 0; i < signal_count; ++i) {
            if (!d.votes[i].valid()) continue;
            const bool agrees = d.votes[i].attempt == attempt;
            // A miss only disproves signals supporting the fired hypothesis.
            if (agrees) (hit ? s.signal_hits[i] : s.signal_misses[i]) += quality;
            else if (hit) s.signal_misses[i] += quality;
            if (!shot.settings[Setting::disagreement]) continue;
            for (unsigned j = 0; j < signal_count; ++j) {
                if (i == j || !d.votes[j].valid()) continue;
                const unsigned k = i * signal_count + j;
                (d.votes[i].attempt == d.votes[j].attempt ? s.agreement[k] : s.disagreement[k]) += quality;
            }
        }
        s.updated = state.memory.updated = std::uint64_t(std::time(nullptr));
        if (shot.settings[Setting::learning] == 2 && state.memory_loaded && state.identity)
            database_save(state.memory);
        return true;
    }
    return false;
}
bool body_aim(const Options& options, int health, int damage) noexcept {
    if (!options.active() || health <= 0) return false;
    const int mode = options[Setting::body];
    return ((mode == 1 || mode == 3) && damage >= health) ||
           ((mode == 2 || mode == 3) && health <= options[Setting::body_hp]);
}
const char* aa_name(AntiAim aa) noexcept {
    constexpr const char* names[]{"unknown","static","jitter","jitter-alt","jitter-random","spin","switch"};
    return unsigned(aa) < unsigned(AntiAim::count) ? names[unsigned(aa)] : "unknown";
}
const char* movement_name(Movement movement) noexcept {
    constexpr const char* names[]{"stand","run","slowwalk","air","crouch","crouchwalk","air-crouch"};
    return unsigned(movement) < unsigned(Movement::count) ? names[unsigned(movement)] : "unknown";
}
} // namespace skeet::resolver_runtime
