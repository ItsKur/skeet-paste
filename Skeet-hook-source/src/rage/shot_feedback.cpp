#include "skeet/rage/shot_feedback.hpp"
#include "skeet/lagcomp/record_validity.hpp"
#include "skeet/rage/resolver_log_capture.hpp"
#include "skeet/rage/jitter_log.hpp"
#include "skeet/rage/shot_log.hpp"
#include "skeet/rage/feedback_entity_owner.hpp"
#include "skeet/rage/spread_miss_log.hpp"
#include "skeet/misc/logs.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <xmmintrin.h>

namespace skeet {
template <class Values>
bool shot_record_expired_body(const ShotRecordView&, const client::PlayerState&,
                              ShotFeedbackRuntime&, Values&);
namespace {
struct SnapshotFeedbackValues {
    const ShotFeedbackRuntime& runtime;
    bool enabled(const ShotFeedbackState& state) const noexcept {
        return state.events.enabled;
    }
    float now() const noexcept {
        return runtime.now;
    }
    float interval() const noexcept {
        return runtime.interval;
    }
    float receive_interval() const noexcept {
        return runtime.receive_interval;
    }
    float lerp() const noexcept {
        return maximum_number(runtime.interpolation,
                              runtime.interpolation_ratio / runtime.update_rate);
    }
    float correction_minimum() const noexcept {
        return runtime.correction_minimum;
    }
    float correction_extra() const noexcept {
        return runtime.correction_extra;
    }
    std::int32_t maximum_unlag_milliseconds() const noexcept {
        return runtime.maximum_unlag_milliseconds;
    }
    bool ray_tests_disabled() const noexcept {
        return runtime.ray_tests_disabled;
    }
    bool reworked() const noexcept {
        return bool(runtime.resolver_rework);
    }
};
static_assert(offsetof(client::NativePlayerStateLayout, resolver_slots) == 0x10);
static_assert(offsetof(players::Record, adjustments) +
                  offsetof(players::Adjustments, correction_active) ==
              0xa);
float real(std::uint32_t value) noexcept {
    return std::bit_cast<float>(value);
}
std::int32_t integer(std::uint32_t value) noexcept {
    return std::bit_cast<std::int32_t>(value);
}
std::uint32_t bits(float value) noexcept {
    return std::bit_cast<std::uint32_t>(value);
}
RageVector vector_words(const std::uint32_t* words) noexcept {
    return {real(words[0]), real(words[1]), real(words[2])};
}
RageVector difference(const RageVector& a, const RageVector& b) noexcept {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
float length(const RageVector& v) noexcept {
    return std::sqrt((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);
}
RageVector normalized(const RageVector& delta) noexcept {
    const float inverse = 1.0f / (length(delta) + std::numeric_limits<float>::epsilon());
    return {inverse * delta[0], inverse * delta[1], inverse * delta[2]};
}
float distance_squared_yxz(const RageVector& v) noexcept {
    return (v[1] * v[1] + v[0] * v[0]) + v[2] * v[2];
}
template <class T>
T target_field(const client::PlayerState& target, std::ptrdiff_t offset) noexcept {
    T value;
    std::memcpy(&value, reinterpret_cast<const std::byte*>(&target.native) + offset, sizeof value);
    return value;
}
template <class T>
void target_field(client::PlayerState& target, std::ptrdiff_t offset, const T& value) noexcept {
    std::memcpy(reinterpret_cast<std::byte*>(&target.native) + offset, &value, sizeof value);
}
client::PlayerState& target_state(ShotFeedbackRuntime& runtime, std::int32_t index) {
    if (index < 1 || index > 64)
        throw std::out_of_range("Native pending shot requires target index 1..64");
    return *runtime.players.get(std::uint32_t(index));
}
template <class Values>
void log_feedback_diagnostic(const ShotRecordView& shot, const char* stage, Values& values,
                             std::uint32_t reason = UINT32_MAX, const RageVector* origin = nullptr,
                             const RageVector* direction = nullptr, const char* source = "none",
                             int impacts = 0, int damage = 0, int hitgroup = 0) noexcept {
    if (!rage::diagnostic_active()) return;
    auto entry = rage::capture_resolver_log(shot, stage);
    // Use the same live binding as classification, not the fixture-only runtime projections.
    entry.now = values.now(); entry.interval = values.interval();
    entry.lerp = values.lerp(); entry.feedback_timing = true;
    entry.correction_minimum = values.correction_minimum();
    entry.correction_extra = values.correction_extra();
    entry.maximum_unlag_ms = values.maximum_unlag_milliseconds();
    entry.ray_tests_disabled = values.ray_tests_disabled(); entry.reworked = values.reworked();
    entry.reason = reason; entry.source = source; entry.impacts = impacts;
    entry.damage = damage; entry.hitgroup = hitgroup;
    entry.has_origin = origin != nullptr; entry.has_direction = direction != nullptr;
    if (origin) entry.actual_origin = *origin;
    if (direction) entry.direction = *direction;
    rage::emit_resolver_log(entry);
}
bool policy_feedback(ShotFeedbackRuntime& runtime, const ShotRecordView& shot, bool hit,
                     unsigned reason, int damage = 0, int group = 0) {
    const auto event = shot.script_shot();
    if (event.target < 1 || event.target > 64) return false;
    auto* player = runtime.players.find(unsigned(event.target));
    if (!player) return false;
    auto& policy = player->resolver_policy;
    const bool learned = resolver_runtime::feedback(policy, event.id,
        integer(shot.record.words[1]), event.tick, hit, reason, damage, group);
    if (policy.settings.active() && policy.settings[resolver_runtime::Setting::logs])
        runtime.normal_log.console_status(hit && learned,
            "[resolver] %s id=%d target=%d reason=%u damage=%d group=%d feedback=%s",
            hit ? "HIT" : "MISS", event.id, event.target, reason, damage, group,
            learned ? "accepted" : "excluded");
    return learned;
}
void notify_miss(ShotFeedbackState& state, ShotFeedbackRuntime& runtime,
                 const ShotRecordView& shot, std::uint32_t reason, const char* detail) {
    const auto event = shot.script_shot();
    rage::log_shot_result(runtime.spread_log_settings, runtime.normal_log, shot, false, reason,
                          0, 0, 0, detail);
    rage::log_jitter_result(runtime.players, runtime.normal_log, shot, false, reason);
    script::dispatch_aim_miss(state.scripts, event, reason);
    state.notices.push_back({ShotFeedbackNoticeKind::miss, event, reason, 0, 0, 0});
}
void notify_hit(ShotFeedbackState& state, ShotFeedbackRuntime& runtime,
                const ShotRecordView& shot, const events::ShotEvent& hurt) {
    const auto event = shot.script_shot();
    const auto target = integer(hurt.payload[0]), group = integer(hurt.payload[1]),
               damage = integer(hurt.payload[2]);
    rage::log_shot_result(runtime.spread_log_settings, runtime.normal_log, shot, true, 0,
                         target, group, damage);
    rage::log_jitter_result(runtime.players, runtime.normal_log, shot, true, 0, target, group, damage);
    policy_feedback(runtime, shot, true, 0, damage, group);
    script::dispatch_aim_hit(state.scripts, event, target, group, damage);
    state.notices.push_back({ShotFeedbackNoticeKind::hit, event, 0, target, group, damage});
}
void erase_shot(ShotFeedbackState& state, std::size_t index, const char* cause = "erase_shot") {
    const ShotRecordView shot{state.pending[index]};
    rage::diagnostic("RETIRE", true, "id=%u orig_cmd=%u cmd=%d flags=%x pending=%zu cause=%s",
                     shot.record.words[5], shot.record.words[1], shot.command(), shot.flags(),
                     state.pending.size(), cause);
    for (std::size_t next = index + 1; next < state.pending.size(); ++next)
        lagcomp::assign_evaluation(state.pending[next - 1], state.pending[next]);
    state.pending.pop_back();
}
lagcomp::LagRecord& history_record(client::PlayerState& target, std::uint32_t age) {
    return *target.history.records[(target.history.first + age) & 31U];
}
const lagcomp::LagRecord& history_record(const client::PlayerState& target, std::uint32_t age) {
    return *target.history.records[(target.history.first + age) & 31U];
}
unsigned attempt_slot(std::uint8_t mode, std::uint8_t attempt) noexcept {
    return mode ? unsigned(attempt) % 3U : 0U;
}
std::ptrdiff_t attempt_offset(std::uint8_t mode, std::uint8_t attempt) noexcept {
    return 0x1c + std::uint32_t(mode) * 0x24 + attempt_slot(mode, attempt) * 8;
}
lagcomp::PacketTimingSample packet_sample(const client::PlayerState& target,
                                          std::uint32_t index) noexcept {
    return target_field<lagcomp::PacketTimingSample>(target, 0x23c + index * 0x20);
}
void confirm_target_hit(client::PlayerState& target, ShotFeedbackRecord& record) {
    for (std::uint32_t i = 0; i < target.history.count; ++i) {
        auto& current = history_record(target, i);
        if (current.header.simulation_tick <= ShotRecordView{record}.record_tick()) {
            current.header.flags |= 1U;
            break;
        }
    }
    const auto mode = record.state.record.header.resolver_index;
    const auto attempt = record.state.record.header.resolver_mode;
    target_field(target, attempt_offset(mode, attempt), 0.0f);
    target.native.resolver_slots[mode].attempt = attempt;
    target_field(target, 0xa4, std::uint8_t(target_field<std::uint8_t>(target, 0xa4) + 1U));
    target_field(target, 0x1a0, 0.0f);
    target_field(target, 0x108, bits(record.state.record.header.eye_pitch));
}
Matrix3x4 hitbox_rotation(const RageVector& angles, const RageTrigonometry& trig) {
    constexpr float radians = 0.01745329238474369f;
    const float sy = trig.sine(angles[1] * radians), cy = trig.cosine(angles[1] * radians);
    const float sp = trig.sine(angles[0] * radians), cp = trig.cosine(angles[0] * radians);
    const float sr = trig.sine(angles[2] * radians), cr = trig.cosine(angles[2] * radians);
    const float crcy = cr * cy, crsy = cr * sy, srcy = sr * cy, srsy = sr * sy;
    return {{{cp * cy, srcy * sp - crsy, crcy * sp + srsy, 0.0f},
             {cp * sy, srsy * sp + crcy, crsy * sp - srcy, 0.0f},
             {-sp, sr * cp, cr * cp, 0.0f}}};
}
Matrix3x4 compose(const Matrix3x4& matrix, const Matrix3x4& rotation) {
    Matrix3x4 result;
    for (unsigned row = 0; row < 3; ++row)
        for (unsigned column = 0; column < 4; ++column) {
            const auto& m = matrix.rows[row];
            const float value =
                (m[2] * rotation.rows[2][column] + m[1] * rotation.rows[1][column]) +
                m[0] * rotation.rows[0][column];
            result.rows[row][column] = value + (column == 3 ? m[3] : 0.0f);
        }
    return result;
}
ShotFeedbackEvidence* find_evidence(ShotFeedbackState& state, const ShotFeedbackRecord& record) {
    const auto found = std::find_if(state.evidence.begin(), state.evidence.end(), [&](const auto& entry) {
        return entry.id == record.words[5] && entry.command == record.words[1];
    });
    return found == state.evidence.end() ? nullptr : &*found;
}

void collect_shot_evidence(ShotFeedbackState& state, ShotFeedbackEngine& engine) {
    for (const auto& record : state.pending)
        if (!find_evidence(state, record))
            state.evidence.push_back({record.words[5], record.words[1], false, false, false, 0, {}, {}});

    for (const auto& event : state.events.feedback) {
        if (event.kind == events::ShotEventKind::death) {
            const auto victim = integer(event.payload[0]);
            const auto local_index = engine.local_player_index();
            for (auto& record : state.pending)
                if (victim == local_index || victim == ShotRecordView{record}.target())
                    find_evidence(state, record)->death = true;
            continue;
        }

        ShotFeedbackEvidence* only = nullptr;
        ShotFeedbackEvidence* snapshot_match = nullptr;
        unsigned matches = 0, snapshot_matches = 0;
        for (auto& record : state.pending) {
            ShotRecordView shot{record};
            auto& evidence = *find_evidence(state, record);
            if (shot.flags() & 0x20u)
                continue;
            switch (event.kind) {
            case events::ShotEventKind::fire:
                if (evidence.fired || shot.fire_weapon() != event.payload[0])
                    continue;
                if (std::any_of(state.fire_snapshots.begin(), state.fire_snapshots.end(),
                                [&](const auto& snapshot) { return snapshot.marker == record.words[3]; })) {
                    snapshot_match = &evidence;
                    ++snapshot_matches;
                }
                break;
            case events::ShotEventKind::hurt:
                if (shot.hurt_weapon() != event.payload[3] || shot.target() != integer(event.payload[0]))
                    continue;
                break;
            case events::ShotEventKind::impact:
                if (evidence.hurt || evidence.death)
                    continue;
                break;
            case events::ShotEventKind::death:
                continue;
            }
            if (!only)
                only = &evidence;
            ++matches;
        }
        if (!only)
            continue;
        if (event.kind == events::ShotEventKind::fire) {
            auto& fired = snapshot_matches == 1 ? *snapshot_match : *only;
            fired.fired = true;
            if (snapshot_matches != 1 && matches > 1)
                fired.ambiguous = true;
        } else if (matches == 1 && event.kind == events::ShotEventKind::hurt) {
            if (!only->hurt)
                only->hurt = event;
        } else if (matches == 1 && event.kind == events::ShotEventKind::impact) {
            if (!only->impacts)
                only->impact = vector_words(event.payload.data());
            ++only->impacts;
        }
        // Source provides no per-shot event ID. An ambiguous hurt or impact
        // stays unconfirmed until independent evidence identifies a shot.
    }
}
template <class Values>
void validate_shot_record(ShotFeedbackRecord& record, ShotFeedbackRuntime& runtime,
                          Values& values) {
    ShotRecordView shot{record};
    auto& target = target_state(runtime, shot.target());
    if (shot.record_tick() <= 0)
        return;
    if (shot_record_expired_body(shot, target, runtime, values))
        shot.flags() |= 2U;
    if (shot.target_handle() != 0xffffffffU) {
        const auto entity = runtime.engine.entity_by_handle(shot.target_handle());
        if (entity.exists) {
            const float lerp = values.lerp();
            float correct = maximum_number(values.correction_minimum(), lerp) +
                            (values.correction_extra() + 0.0f);
            correct = _mm_cvtss_f32(
                _mm_min_ss(_mm_max_ss(_mm_set_ss(correct), _mm_setzero_ps()),
                           _mm_set_ss(float(values.maximum_unlag_milliseconds()) * 0.001f)));
            const float interval = values.interval();
            const float rounded =
                float(lagcomp::time_to_tick(entity.simulation_time, interval)) * interval;
            const float recorded = float(shot.record_tick()) * interval;
            if (std::fabs(correct - (rounded - recorded)) > 0.2f)
                shot.flags() |= 4U;
        }
    }
    if (target.history.count >= 2) {
        const lagcomp::LagRecord* previous = nullptr;
        for (std::uint32_t age = 0; age < target.history.count; ++age) {
            const auto& current = history_record(target, age);
            if (previous && distance_squared_yxz(difference(current.header.origin,
                                                            previous->header.origin)) > 4096.0f) {
                shot.flags() |= 8U;
                break;
            }
            if (current.header.simulation_tick <= shot.record_tick()) {
                if (current.header.simulation_tick < shot.record_tick())
                    shot.flags() |= 0x10U;
                break;
            }
            previous = &current;
        }
    }
}
}

std::int32_t ShotRecordView::command() const noexcept {
    return integer(record.words[3]);
}
float ShotRecordView::time() const noexcept {
    return real(record.words[4]);
}
std::int32_t ShotRecordView::shot_tick() const noexcept {
    return integer(record.words[6]);
}
std::int32_t ShotRecordView::target_life_id() const noexcept {
    return integer(record.words[8]);
}
RageVector ShotRecordView::origin() const noexcept {
    return vector_words(record.words.data() + 9);
}
std::int32_t ShotRecordView::model() const noexcept {
    return integer(record.words[12]);
}
std::int32_t ShotRecordView::hitbox_set() const noexcept {
    return integer(record.words[13]);
}
std::int32_t ShotRecordView::target() const noexcept {
    return integer(record.state.words[1]);
}
std::int32_t ShotRecordView::target_health() const noexcept {
    return integer(record.state.words[2]);
}
std::int32_t ShotRecordView::record_tick() const noexcept {
    return integer(record.state.words[45]);
}
RageVector ShotRecordView::target_point() const noexcept {
    return vector_words(record.state.words.data() + 3);
}
script::AimShot ShotRecordView::script_shot() const noexcept {
    return {integer(record.words[5]), target(), integer(record.state.words[12]),
            real(record.state.words[14]), record_tick()};
}

float quantize_shot_coordinate(float value) noexcept {
    const auto whole = _mm_cvtt_ss2si(_mm_set_ss(std::fabs(value)));
    const auto scaled = _mm_cvtt_ss2si(_mm_set_ss(value * 32.0f));
    const auto sign = scaled < 0 ? 0xffffffffU : 0U;
    const auto fraction = ((std::uint32_t(scaled) ^ sign) - sign) & 31U;
    float result = 0.0f;
    if (whole || fraction) {
        result = float(double(fraction) * 0.03125 + double(whole));
        if (value <= -0.03125f)
            result = std::bit_cast<float>(bits(result) ^ 0x80000000U);
    }
    return result;
}
RageVector quantize_shot_origin(const RageVector& value) noexcept {
    return {quantize_shot_coordinate(value[0]), quantize_shot_coordinate(value[1]),
            quantize_shot_coordinate(value[2])};
}

template <class Values>
bool shot_record_expired_body(const ShotRecordView& shot, const client::PlayerState& target,
                              ShotFeedbackRuntime& runtime, Values& values) {
    const auto engine_time = runtime.engine.engine_time();
    const auto maximum_unlag = values.maximum_unlag_milliseconds();
    const auto received = lagcomp::receive_time_to_tick(engine_time, values.receive_interval());
    const float threshold = float(received) * values.interval() - float(maximum_unlag) * 0.001f;
    const auto lower = _mm_cvtt_ss2si(_mm_set_ss(threshold));
    for (std::uint32_t age = 0; age < target.history.count; ++age) {
        const auto tick = history_record(target, age).header.simulation_tick;
        if (tick > shot.record_tick())
            continue;
        const float time = float(tick) * values.interval();
        if (!(float(lower) > time))
            return false;
        const float newest_time =
            float(history_record(target, 0).header.simulation_tick) * values.interval();
        const auto entity = runtime.engine.entity_by_index(shot.target());
        return newest_time > time || (entity.exists && entity.field_d5fd2e2c > time);
    }
    return false;
}

template <class Values>
void classify_shot_ray_body(ShotFeedbackState& state, ShotFeedbackRecord& record,
                            const RageVector* origin, const RageVector* direction,
                            ShotFeedbackRuntime& runtime, Values& values,
                            const ShotFeedbackEvidence* evidence = nullptr) {
    ShotRecordView shot{record};
    if (shot.flags() & 0x20u)
        return;
    const auto event = shot.script_shot();
    const auto* player = event.target >= 1 && event.target <= 64
                             ? runtime.players.find(unsigned(event.target)) : nullptr;
    const auto finite = [](const RageVector& value) {
        return std::all_of(value.begin(), value.end(), [](float axis) { return std::isfinite(axis); });
    };
    const bool origin_changed = origin && finite(*origin) && length(difference(*origin, shot.origin())) > 0.5f;
    std::uint32_t reason = origin_changed && !evidence ? 2U : evidence ? 5U : 0U;
    const char* source = "classified_ray";
    bool verified_intersection = false;
    if (evidence) {
        source = evidence->ambiguous ? "ambiguous_events" : !evidence->fired ? "fire_missing"
                                    : !evidence->impacts ? "impact_missing" : "unverified_impact";
        if (evidence->death) {
            reason = 3;
            source = "death_event";
        } else if (evidence->fired && !evidence->ambiguous && evidence->impacts && origin && direction &&
                   finite(*origin) && finite(*direction) && finite(evidence->impact) &&
                   !origin_changed && !values.ray_tests_disabled()) {
            const auto& saved = record.state.record;
            const auto hitboxes = runtime.engine.hitboxes(shot.model(), shot.hitbox_set());
            const auto index = std::size_t(record.state.words[11]);
            const auto aim_delta = difference(shot.target_point(), *origin);
            const auto impact_delta = difference(evidence->impact, *origin);
            const auto range = real(record.words[29]);
            source = "observed_impact";
            if (index < hitboxes.size() && index < saved.matrices.size() &&
                (saved.header.flags & 4U) && length(impact_delta) > 0.001f &&
                std::isfinite(range) && range > 0.0f) {
                const auto hits = [&](const RageRay& ray, std::size_t hitbox, Matrix3x4 matrix) {
                    const auto& box = hitboxes[hitbox];
                    if (!(box.radius > 0.0f))
                        matrix = compose(matrix, hitbox_rotation(box.rotation, runtime.trigonometry));
                    RageTrace trace;
                    return runtime.engine.clip_hitbox(ray, box, matrix, trace) >= 0;
                };
                const auto hits_pose = [&](const RageRay& ray, const HitboxMatrices& matrices) {
                    const auto count = std::min(hitboxes.size(), matrices.size());
                    for (std::size_t hitbox = 0; hitbox < count; ++hitbox)
                        if (hits(ray, hitbox, matrices[hitbox]))
                            return true;
                    return false;
                };
                const auto extended = [&](const RageVector& axis) -> RageRay {
                    return {*origin, {axis[0] * range, axis[1] * range, axis[2] * range}};
                };
                const RageRay observed{*origin, impact_delta};
                const auto& selected = saved.matrices[index];
                const bool crossed = hits(observed, index, selected);
                const bool crosses_if_extended = crossed || hits(extended(*direction), index, selected);
                if (!crossed && crosses_if_extended) {
                    reason = 6;
                } else {
                    BallisticQuery query;
                    query.allow_penetration = 0;
                    query.weapon_id = std::uint16_t(record.words[27]);
                    query.penetration = real(record.words[28]);
                    query.range = range;
                    query.range_modifier = real(record.words[30]);
                    query.armor_ratio = real(record.words[31]);
                    query.base_damage = real(record.words[32]);
                    query.reserved = record.words[33];
                    const BallisticFilter filter{nullptr, 0, 0x600400bU, 0x600400bU, 1.0f,
                                                 BallisticFilterKind::reject_players};
                    const auto probe_distance = std::min(length(impact_delta), length(aim_delta));
                    const RageVector probe{(*origin)[0] + (*direction)[0] * probe_distance,
                                           (*origin)[1] + (*direction)[1] * probe_distance,
                                           (*origin)[2] + (*direction)[2] * probe_distance};
                    trace_ballistic_bullet(runtime.ballistics, 0, *origin, probe, filter, query);
                    const bool clear = query.trace.end == probe && !query.point_count;
                    if (!clear) {
                        reason = 6;
                    } else if (!crossed && !hits_pose(observed, saved.matrices) &&
                               hits(extended(normalized(aim_delta)), index, selected)) {
                        if (length(impact_delta) + 0.5f >= length(aim_delta))
                            reason = 1;
                    } else if (crossed) {
                        if (player)
                            for (std::uint32_t age = 0; age < player->history.count; ++age) {
                                const auto& update = history_record(*player, age);
                                if (update.header.simulation_tick < saved.header.simulation_tick)
                                    break;
                                if (update.header.simulation_tick == saved.header.simulation_tick &&
                                    update.header.receive_tick > saved.header.receive_tick &&
                                    lagcomp::record_geometry_valid(update) &&
                                    !hits(observed, index, update.matrices[index])) {
                                    reason = 2;
                                    source = "forecast_differs_from_update";
                                    break;
                                }
                            }
                        if (reason == 5 && !(shot.flags() & 0x1EU) && saved.header.resolver_index &&
                            lagcomp::record_geometry_valid(saved) && (saved.header.flags & 0x80u)) {
                            verified_intersection = std::any_of(saved.alternatives.begin(),
                                saved.alternatives.end(), [&](const auto& alternative) {
                                    return !hits(observed, index, alternative.matrices[index]);
                                });
                            if (verified_intersection) {
                                reason = 0;
                                source = "selected_pose_only";
                            }
                        }
                    }
                }
            }
        }
    }
    rage::diagnostic("CLASSIFY", false, "id=%u orig_cmd=%u reason_id=%u verified=%d record_flags=%x shot_flags=%x",
                     record.words[5], record.words[1], reason, int(verified_intersection),
                     record.state.record.header.flags, shot.flags());
    log_feedback_diagnostic(shot, "MISS", values, reason, origin, direction, source,
                            evidence ? int(evidence->impacts) : 0);
    const char* detail = nullptr;
    if (evidence && reason == 5U)
        detail = evidence->ambiguous ? "ambiguous event evidence"
               : !evidence->fired ? "fire event missing"
               : !evidence->impacts ? "impact event missing" : "impact did not establish a cause";
    notify_miss(state, runtime, shot, reason, detail);
    shot.flags() |= 0x20U;
    if (reason == 1U)
        rage::log_spread_miss(runtime.spread_log_settings, runtime.normal_log);
    const auto feedback_reason = !reason && !verified_intersection ? 5U : reason;
    const bool learned = policy_feedback(runtime, shot, false, feedback_reason);
    if (feedback_reason)
        return;
    auto& target = target_state(runtime, shot.target());
    runtime.player_adjustments.records[std::size_t(shot.target())].adjustments.correction_active =
        1;
    target_field(target, 0xa8, std::uint16_t(target_field<std::uint16_t>(target, 0xa8) + 1U));
    target_field(target, 0x1a0, values.now());
    target_field(target, 0xa4, std::uint8_t(0));
    const auto mode = record.state.record.header.resolver_index;
    const auto attempt = record.state.record.header.resolver_mode;
    const auto slot = attempt_offset(mode, attempt);
    target_field(target, slot, values.now());
    target_field(target, slot + 4, target_field<std::uint32_t>(target, slot + 4) + 1U);
    if (!(shot.flags() & 0x40U)) {
        const resolver_runtime::AttemptShot attempt_shot{
            record.state.record, shot.flags(), shot.shot_flags(), std::uint32_t(shot.target()),
            real(record.words[29])};
        const auto next = resolver_runtime::choose_next_attempt(
            {target_field<float>(target, 0x88), target_field<float>(target, 0x1a0)}, attempt_shot,
            values.now(), values.enabled(state), origin, direction, runtime.attempt_engine);
        const auto next_side = static_cast<std::uint8_t>(next % 3);
        if (learned && next_side != attempt % 3) {
            target.resolver_policy.impact = {next_side, .65f};
            target.resolver_policy.impact_time = values.now();
            ++target.resolver_policy.revision;
        }
        target.native.resolver_slots[mode].attempt = next;
        if (next != attempt)
            target.native.resolver_status = 0;
    }
    if (shot.shot_flags() & 0x10U)
        target_field(target, 0xd0, values.now());
    if (record.state.record.header.resolver_state == 1) {
        target_field(target, 0xb8, target_field<std::uint32_t>(target, 0xb8) + 1U);
        target_field(target, 0xb4, values.now());
    }
    if (record.state.record.header.resolver_state == 2)
        target_field(target, 0xcc, values.now());
    if ((shot.shot_flags() & 5U) == 4U && mode) {
        for (std::uint32_t age = 0; age < target.history.count; ++age) {
            auto& current = history_record(target, age);
            if (current.header.resolver_index == mode && current.header.resolver_mode == attempt)
                current.header.flags |= 0x40U;
            if (current.header.flags & 0x200U)
                break;
        }
    }
}

template <class Values>
void reconcile_shot_feedback_body(ShotFeedbackState& state, ShotFeedbackRuntime& runtime,
                                  Values& values) {
    auto finish = [&] {
        state.events.feedback.clear();
        state.recent_position_count = 0;
        state.events.has_pending_shots = !state.pending.empty();
    };
    const auto enabled = values.enabled(state);
    state.events.enabled = enabled;
    if (!enabled) {
        state.fire_snapshots.clear();
        state.evidence.clear();
        finish();
        return;
    }
    if (state.pending.empty()) {
        state.fire_snapshots.clear();
        state.evidence.clear();
        finish();
        return;
    }
    collect_shot_evidence(state, runtime.engine);
    const auto command = runtime.engine.current_command();
    std::size_t index = 0;
    while (index < state.pending.size()) {
        auto& record = state.pending[index];
        ShotRecordView shot{record};
        if (command < shot.command())
            break;
        if (!(shot.flags() & 0x100U)) {
            // The life-id check occurs after timing capture and before validity.
            auto& target = target_state(runtime, shot.target());
            shot.flags() |= 0x100U;
            record.words[16] = std::uint32_t(
                lagcomp::time_to_tick(target_field<float>(target, 0x110), values.interval()));
            record.words[17] = target_field<std::uint32_t>(target, 0x1ac);
            for (unsigned axis = 0; axis < 3; ++axis)
                record.words[18 + axis] = bits(target.native.cached_origin[axis]);
            const auto local_index = runtime.engine.local_player_index();
            if (local_index < shot.target()) {
                auto& local = target_state(runtime, runtime.engine.local_player_index());
                const auto target_head = target_field<std::uint32_t>(target, 0x234);
                const auto local_head = target_field<std::uint32_t>(local, 0x234);
                if (target.native.field_238 >= 2 && local.native.field_238 &&
                    packet_sample(target, target_head % 6U).field_18 ==
                        packet_sample(local, local_head % 6U).field_18) {
                    const auto sample = packet_sample(target, (target_head + 1U) % 6U);
                    record.words[16] = std::uint32_t(sample.field_00);
                    record.words[17] = sample.field_1c;
                    for (unsigned axis = 0; axis < 3; ++axis)
                        record.words[18 + axis] = sample.fields_04[axis];
                }
            }
            const auto local = runtime.engine.local_player();
            if (!local.hidden && shot.target_handle() != 0xffffffffU &&
                shot.target_life_id() != -1) {
                const auto entity = runtime.engine.entity_by_handle(shot.target_handle());
                if (entity.exists && entity.life_id != -1 &&
                    entity.life_id > shot.target_life_id()) {
                    if (auto* evidence = find_evidence(state, record))
                        evidence->death = true;
                }
            }
            validate_shot_record(record, runtime, values);
        }
        ++index;
    }
    for (std::size_t slot = 0; slot < state.pending.size();) {
        auto& record = state.pending[slot];
        ShotRecordView shot{record};
        const auto expired = std::fabs(shot.time() - values.now()) >= 0.5f;
        ShotFeedbackEvidence no_events{record.words[5], record.words[1], false, false, false, 0, {}, {}};
        const auto* evidence = find_evidence(state, record);
        if (!evidence)
            evidence = &no_events;
        const bool confirmed_hurt = evidence->hurt && (evidence->fired || expired);
        if (!confirmed_hurt && !expired) {
            ++slot;
            continue;
        }

        auto origin = shot.origin();
        const auto snapshot = std::find_if(state.fire_snapshots.begin(), state.fire_snapshots.end(),
            [&](const auto& capture) { return capture.marker == record.words[3]; });
        if (snapshot != state.fire_snapshots.end() &&
            length(difference(quantize_shot_origin(origin), snapshot->origin)) > 0.5f)
            origin = snapshot->origin;
        const auto direction = normalized(difference(evidence->impact, origin));
        const auto* observed_direction = evidence->impacts ? &direction : nullptr;
        if (!(shot.flags() & 0x20u)) {
            if (confirmed_hurt) {
                const auto& hurt = *evidence->hurt;
                log_feedback_diagnostic(shot, "HIT", values, UINT32_MAX, &origin, observed_direction,
                                        "matched_hurt", int(evidence->impacts),
                                        integer(hurt.payload[2]), integer(hurt.payload[1]));
                notify_hit(state, runtime, shot, hurt);
                if (runtime.engine.entity_by_index(shot.target()).exists)
                    confirm_target_hit(target_state(runtime, shot.target()), record);
            } else {
                rage::diagnostic("RETIRE_CAUSE", false, "id=%u orig_cmd=%u cause=timeout age=%.6f",
                                 record.words[5], record.words[1], values.now() - shot.time());
                classify_shot_ray_body(state, record, &origin, observed_direction, runtime, values,
                                       evidence);
            }
        }
        if (snapshot != state.fire_snapshots.end())
            state.fire_snapshots.erase(snapshot);
        const auto id = record.words[5], original_command = record.words[1];
        std::erase_if(state.evidence, [&](const auto& entry) {
            return entry.id == id && entry.command == original_command;
        });
        erase_shot(state, slot);
    }
    if (state.pending.empty())
        state.fire_snapshots.clear();
    finish();
}

bool shot_record_expired(const ShotRecordView& shot, const client::PlayerState& target,
                         ShotFeedbackRuntime& runtime) {
    SnapshotFeedbackValues values{runtime};
    return shot_record_expired_body(shot, target, runtime, values);
}
bool shot_record_expired(const ShotRecordView& shot, const client::PlayerState& target,
                         ShotFeedbackRuntime& runtime, const rage::FeedbackEntityBindings& values) {
    return shot_record_expired_body(shot, target, runtime, values);
}
void classify_shot_ray(ShotFeedbackState& state, ShotFeedbackRecord& record,
                       const RageVector* origin, const RageVector* direction,
                       ShotFeedbackRuntime& runtime) {
    SnapshotFeedbackValues values{runtime};
    classify_shot_ray_body(state, record, origin, direction, runtime, values);
}
void classify_shot_ray(ShotFeedbackState& state, ShotFeedbackRecord& record,
                       const RageVector* origin, const RageVector* direction,
                       ShotFeedbackRuntime& runtime, const rage::FeedbackEntityBindings& values) {
    classify_shot_ray_body(state, record, origin, direction, runtime, values);
}
void reconcile_shot_feedback(ShotFeedbackState& state, ShotFeedbackRuntime& runtime) {
    SnapshotFeedbackValues values{runtime};
    reconcile_shot_feedback_body(state, runtime, values);
}

void discard_unsent_shot(ShotFeedbackState& state, client::PlayerStateCache& players,
                         std::int32_t original_command) {
    const auto command = std::uint32_t(original_command);
    const auto pending = std::find_if(state.pending.begin(), state.pending.end(),
        [&](const auto& record) { return record.words[1] == command; });
    if (pending == state.pending.end())
        return;
    const ShotRecordView shot{*pending};
    const auto id = pending->words[5];
    if (auto* target = players.find(std::uint32_t(shot.target())))
        for (auto& tracked : target->resolver_policy.shots)
            if (tracked.pending && tracked.id == integer(id) && tracked.command == original_command &&
                tracked.tick == shot.record_tick()) {
                tracked = {};
                break;
            }
    std::erase_if(state.evidence, [&](const auto& entry) {
        return entry.id == id && entry.command == command;
    });
    erase_shot(state, std::size_t(pending - state.pending.begin()), "airborne_rollback");
    state.events.has_pending_shots = !state.pending.empty();
}
void reconcile_shot_feedback(ShotFeedbackState& state, ShotFeedbackRuntime& runtime,
                             const rage::FeedbackEntityBindings& values) {
    reconcile_shot_feedback_body(state, runtime, values);
}
} // namespace skeet
