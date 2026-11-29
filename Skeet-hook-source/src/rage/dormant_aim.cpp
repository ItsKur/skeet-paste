#include "skeet/rage/dormant_aim.hpp"
#include "skeet/rage/scanning.hpp"
#include "skeet/rage/targeting.hpp"
#include "skeet/rage/targeting_commit.hpp"
#include "skeet/rage/point_penetration.hpp"
#include "skeet/rage_damage.hpp"
#include "skeet/engine/interface_call.hpp"
#include "skeet/events/engine_event.hpp"
#include "skeet/events/hit_log.hpp"
#include "skeet/events/registry.hpp"
#include "skeet/misc/logs.hpp"
#include "skeet/script/cvar_api.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>

namespace skeet::rage {
namespace {
struct Sample {
    std::array<float, 3> origin{};
    double time = 0.0;
    bool valid = false;
};
std::array<Sample, 65> samples{};
bool tracking = false;

// Dormant ESP fades a refreshed player's alpha by 0.25 per second; the
// accuracy of a sample follows the same curve.
constexpr double accuracy_decay_per_second = 0.25;
// Render-side state expires when the command thread stops refreshing it
// (rage disabled, local player dead, ...).
constexpr double render_state_lifetime = 0.25;

// Fixed Lua settings: "Dormant aimbot accuracy" 90 %, "Dormant minimum damage" 10, every
// hitbox (an empty "Dormant target hitbox" selection).
constexpr std::int32_t accuracy_setting = 90;
constexpr std::int32_t minimum_damage_setting = 10;

std::array<std::int32_t, 65> dormant_list{};
std::int32_t dormant_count = 0;
std::int32_t cycle_index = 1;
std::atomic<double> blocked_until{0.0};
void* const* freezetime_cvar = nullptr;
std::atomic<std::int32_t> aimed_target{0};
std::atomic<bool> enemies_present{false};
std::atomic<double> render_state_time{0.0};

double now_seconds() noexcept {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}
template <class T> T field(const void* object, std::ptrdiff_t offset) noexcept {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}
bool valid_index(std::int32_t index) noexcept {
    return index >= 1 && index <= 64;
}
// target_is_eligible without its dormant rejection (networkable slot 9).
bool eligible(const TargetBindings& bindings, void* target, std::int32_t index) {
    if (!target || !engine::invoke<bool>(target, 158))
        return false;
    const auto& rejection = bindings.offsets.rejection_bytes;
    if (field<std::uint8_t>(target, rejection[0]) || field<std::uint8_t>(target, rejection[1]) ||
        field<std::uint8_t>(target, rejection[2]) || field<std::uint8_t>(target, rejection[3]))
        return false;
    if (engine::invoke<std::int32_t>(target, 122) <= 0)
        return false;
    if (bindings.player_adjustments.records[std::uint32_t(index)].adjustments.whitelist != 0)
        return false;
    return target_is_enemy(bindings, target);
}
float sample_accuracy(const Sample& sample, double now) noexcept {
    return float(std::clamp(1.0 - (now - sample.time) * accuracy_decay_per_second, 0.0, 1.0));
}

// Hitbox heights above the origin and the sideways multipoint spread.
struct HitboxPoint {
    DormantHitbox hitbox;
    float height, scale;
    std::int32_t hitgroup;
};
// The Lua's list is stomach, chest, head, legs; with nothing selected each entry is
// inserted at the front, so the scan order is the reverse.
constexpr HitboxPoint hitbox_points[] = {
    {DormantHitbox::legs, 20.0f, 4.0f, 6},
    {DormantHitbox::head, 58.0f, 3.0f, 1},
    {DormantHitbox::chest, 50.0f, 6.0f, 2},
    {DormantHitbox::stomach, 40.0f, 5.0f, 3},
};

// ---- shot log state (game thread only) -----------------------------------
struct PendingShot {
    bool active = false, log = false, fired = false;
    std::int32_t index = 0;
    DormantHitbox hitbox = DormantHitbox::stomach;
    std::uint8_t side = 0;
    float accuracy = 0.0f;
    double created = 0.0, fire_time = 0.0;
    std::array<char, 128> name{};
};
PendingShot pending{};
misc::NormalLog* log_output = nullptr;

constexpr const char* hitgroup_names[] = {"generic", "head",      "chest",     "stomach",
                                          "left arm", "right arm", "left leg", "right leg",
                                          "neck",     "?",         "gear"};
// Hitgroup -> dormant hitbox category, -1 for none.
constexpr int hitgroup_category[] = {-1, 0, 1, 2, 1, 1, 3, 3, 0, -1, -1};

int percent(float accuracy) noexcept {
    return int(std::lround(accuracy * 100.0f));
}
} // namespace

void set_dormant_tracking(bool enabled) noexcept {
    if (tracking && !enabled)
        samples = {};
    tracking = enabled;
}
bool dormant_tracking() noexcept {
    return tracking;
}
void record_dormant_position(std::int32_t index, const std::array<float, 3>& origin) noexcept {
    if (!tracking || !valid_index(index))
        return;
    samples[std::size_t(index)] = {origin, now_seconds(), true};
}
void clear_dormant_positions() noexcept {
    samples = {};
    aimed_target.store(0, std::memory_order_relaxed);
}

std::int32_t update_dormant_targets(const ScanContext& scanner, std::int32_t tick) noexcept {
    const auto& targeting = scanner.targeting;
    dormant_count = 0;
    if (!targeting.entity_list)
        return 0;
    const auto now = now_seconds();
    for (std::int32_t index = 1; index <= 64; ++index) {
        void* player = engine::invoke<void*>(targeting.entity_list, 3, index);
        if (!player || player == targeting.local_player) {
            samples[std::size_t(index)].valid = false;
            continue;
        }
        const bool dormant = engine::invoke<bool>(static_cast<std::byte*>(player) + 8, 9);
        if (!dormant) {
            // Visible: the stock aimbot owns this player. Keep its last live
            // origin so the first dormant ticks have a position.
            if (engine::invoke<bool>(player, 158) && engine::invoke<std::int32_t>(player, 122) > 0)
                samples[std::size_t(index)] = {
                    field<RageVector>(player, scanner.model_offsets.network_origin), now, true};
            else
                samples[std::size_t(index)].valid = false;
            continue;
        }
        // Connected, dormant, an enemy and not on the whitelist.
        if (targeting.player_adjustments.records[std::uint32_t(index)].adjustments.whitelist != 0 ||
            !target_is_enemy(targeting, player))
            continue;
        dormant_list[std::size_t(dormant_count++)] = index;
    }
    enemies_present.store(dormant_count != 0, std::memory_order_relaxed);
    render_state_time.store(now, std::memory_order_relaxed);
    // `if tickcount % #dormant ~= 0 then index = index + 1 else index = 1 end`
    if (dormant_count == 0) {
        cycle_index = 1;
        return 0;
    }
    if (tick % dormant_count != 0)
        ++cycle_index;
    else
        cycle_index = 1;
    return cycle_index <= dormant_count ? dormant_list[std::size_t(cycle_index - 1)] : 0;
}
bool dormant_round_blocked() noexcept {
    return now_seconds() < blocked_until.load(std::memory_order_relaxed);
}

std::optional<DormantShot> find_dormant_shot(const DormantAimRequest& request, std::int32_t index) {
    const auto& scanner = request.scanner;
    const auto& targeting = scanner.targeting;
    if (!request.weapon || !targeting.entity_list || !valid_index(index))
        return std::nullopt;
    void* player = engine::invoke<void*>(targeting.entity_list, 3, index);
    // Not in the Lua, which would trace at a dead player: never shoot at the dead.
    if (!eligible(targeting, player, index))
        return std::nullopt;
    const auto now = now_seconds();
    const RageVector eye = scanner.origin;
    // Dormant targets are almost always behind cover: always penetrate.
    auto query = prepare_target_bullet(request.weapon, scanner.weapon_item_offset, true);
    const auto pellets = std::max<std::int32_t>(1, std::int32_t(query.reserved));
    const auto& sample = samples[std::size_t(index)];
    if (!sample.valid)
        return std::nullopt;
    const auto accuracy = sample_accuracy(sample, now);
    if (accuracy <= 0.0f || !(int(std::floor(accuracy * 100.0f)) + 5 > accuracy_setting))
        return std::nullopt;
    // Lua: `minimum < damage`.
    const std::int32_t minimum = minimum_damage_setting + 1;
    // Last networked armour of the dormant player.
    const auto info = scanner.ballistics.entity_info(
        BallisticEntity(reinterpret_cast<std::uintptr_t>(player)));
    for (const auto& hitbox : hitbox_points) {
        const RageVector center{sample.origin[0], sample.origin[1],
                                sample.origin[2] + hitbox.height};
        // Left/right spread perpendicular to the line of fire.
        const auto yaw = std::atan2(center[1] - eye[1], center[0] - eye[0]) + 1.57079632679f;
        const RageVector offset{std::cos(yaw) * hitbox.scale, std::sin(yaw) * hitbox.scale, 0.0f};
        const RageVector points[] = {
            center,
            {center[0] + offset[0], center[1] + offset[1], center[2]},
            {center[0] - offset[0], center[1] - offset[1], center[2]},
        };
        for (std::uint8_t side = 0; side < 3; ++side) {
            auto trace = query;
            if (trace_point_penetration(scanner.ballistics, eye, points[side], minimum, trace,
                                        request.trace_flag) <= 0)
                continue;
            const auto damage =
                final_bullet_damage(trace.damage, trace.armor_ratio, pellets, trace.weapon_id,
                                    hitbox.hitgroup, info.armor, info.helmet);
            if (damage < minimum)
                continue;
            // The first point that deals the damage is final. No wall between us and it:
            // the player would be networked if they were really there, so the Lua gives up.
            if (trace.point_count == 0)
                return std::nullopt;
            return DormantShot{index, points[side], damage, hitbox.hitbox, side, accuracy};
        }
    }
    return std::nullopt;
}

void set_dormant_aim_target(std::int32_t index) noexcept {
    aimed_target.store(index, std::memory_order_relaxed);
    render_state_time.store(now_seconds(), std::memory_order_relaxed);
}
bool dormant_aim_targeting(std::int32_t index) noexcept {
    if (now_seconds() - render_state_time.load(std::memory_order_relaxed) > render_state_lifetime)
        return false;
    return index != 0 && aimed_target.load(std::memory_order_relaxed) == index;
}
DormantIndicator dormant_indicator_state() noexcept {
    if (now_seconds() - render_state_time.load(std::memory_order_relaxed) > render_state_lifetime)
        return DormantIndicator::idle;
    // The red "no dormant enemies" test runs last in the Lua and wins over green.
    if (!enemies_present.load(std::memory_order_relaxed))
        return DormantIndicator::no_targets;
    if (aimed_target.load(std::memory_order_relaxed) != 0)
        return DormantIndicator::targeting;
    return DormantIndicator::idle;
}
const char* dormant_side_name(std::uint8_t side) noexcept {
    constexpr const char* names[] = {"Middle", "Left", "Right"};
    return side < 3 ? names[side] : "?";
}
const char* dormant_hitbox_name(DormantHitbox hitbox) noexcept {
    constexpr const char* names[] = {"Head", "Chest", "Stomach", "Legs"};
    return names[std::size_t(hitbox) & 3];
}

void note_dormant_shot(const DormantShot& shot, bool log) noexcept {
    pending = {};
    pending.active = true;
    pending.log = log;
    pending.index = shot.index;
    pending.hitbox = shot.hitbox;
    pending.side = shot.side;
    pending.accuracy = shot.accuracy;
    pending.created = now_seconds();
}
void poll_dormant_shot_log() noexcept {
    if (!pending.active)
        return;
    const auto now = now_seconds();
    if (!pending.fired) {
        // The attack never left the barrel.
        if (now - pending.created > 1.0)
            pending = {};
        return;
    }
    if (now - pending.fire_time < 0.03)
        return;
    if (pending.log && log_output)
        log_output->format("[DA] Missed %s's %s (mp=%s) (%d%% accuracy)", pending.name.data(),
                           dormant_hitbox_name(pending.hitbox), dormant_side_name(pending.side),
                           percent(pending.accuracy));
    pending = {};
}

namespace {
constexpr std::uint32_t field_userid = 0x8361150Eu;
constexpr std::uint32_t field_attacker = 0x455B4DBFu;
constexpr std::uint32_t field_hitgroup = 0xB8B40BACu;
constexpr std::uint32_t field_damage = 0x32130FCFu;
constexpr std::uint32_t field_health = 0xF952B07Eu;

void weapon_fire(void*, events::GameEventReader& event, events::EventPlayerIndices& players) {
    if (!pending.active || pending.fired)
        return;
    events::FieldValue user;
    if (event.read(field_userid, events::FieldType::integer, user))
        return;
    if (players.player_for_user_id(user.integer) != players.local_player_index())
        return;
    pending.fired = true;
    pending.fire_time = now_seconds();
    pending.name =
        events::player_log_name(pending.index, static_cast<events::HitLogPlayerInfo&>(players));
}
void player_hurt(void*, events::GameEventReader& event, events::EventPlayerIndices& players) {
    if (!pending.active)
        return;
    events::FieldValue attacker, victim, group, damage, health;
    if (event.read(field_attacker, events::FieldType::integer, attacker) ||
        event.read(field_userid, events::FieldType::integer, victim) ||
        event.read(field_hitgroup, events::FieldType::integer, group) ||
        event.read(field_damage, events::FieldType::integer, damage) ||
        event.read(field_health, events::FieldType::integer, health))
        return;
    if (players.player_for_user_id(attacker.integer) != players.local_player_index())
        return;
    if (players.player_for_user_id(victim.integer) != pending.index)
        return;
    if (pending.log && log_output) {
        const auto name =
            events::player_log_name(pending.index, static_cast<events::HitLogPlayerInfo&>(players));
        const auto hitgroup = std::min<std::uint32_t>(group.integer, 10);
        const auto hit = std::bit_cast<std::int32_t>(damage.integer);
        const auto remaining = std::bit_cast<std::int32_t>(health.integer);
        if (hitgroup_category[hitgroup] == int(pending.hitbox))
            log_output->format("[DA] Hit %s in the %s for %d damage (%d health remaining) "
                               "(%d%% accuracy)",
                               name.data(), hitgroup_names[hitgroup], hit, remaining,
                               percent(pending.accuracy));
        else
            log_output->format("[DA] Hit %s in the %s for %d damage (%d health remaining) "
                               "aimed=%s (%d%% accuracy)",
                               name.data(), hitgroup_names[hitgroup], hit, remaining,
                               dormant_hitbox_name(pending.hitbox), percent(pending.accuracy));
    }
    pending = {};
}
void round_start(void*, events::GameEventReader&, events::EventPlayerIndices&) {
    clear_dormant_positions();
    pending = {};
}
void round_prestart(void*, events::GameEventReader&, events::EventPlayerIndices&) {
    float freeze = 0.0f;
    if (freezetime_cvar && *freezetime_cvar)
        if (auto* variable = script::find_cvar(*freezetime_cvar, "mp_freezetime"))
            freeze = script::cvar_float(variable);
    blocked_until.store(now_seconds() + double(freeze) + 1.0, std::memory_order_relaxed);
}
std::uint32_t round_prestart_hash() noexcept {
    static const auto hash = events::event_hash("round_prestart");
    return hash;
}
std::uint32_t round_start_hash() noexcept {
    static const auto hash = events::event_hash("round_start");
    return hash;
}
} // namespace

DormantAimEvents::DormantAimEvents(events::EventRegistry& registry, misc::NormalLog& log,
                                   void* const& cvar)
    : registry_(registry) {
    log_output = &log;
    freezetime_cvar = &cvar;
    registry_.add({round_prestart_hash(), this, round_prestart});
    registry_.add({events::weapon_fire_hash, this, weapon_fire});
    registry_.add({events::player_hurt_hash, this, player_hurt});
    registry_.add({round_start_hash(), this, round_start});
}
DormantAimEvents::~DormantAimEvents() {
    registry_.remove({events::weapon_fire_hash, this, weapon_fire});
    registry_.remove({events::player_hurt_hash, this, player_hurt});
    registry_.remove({round_start_hash(), this, round_start});
    registry_.remove({round_prestart_hash(), this, round_prestart});
    log_output = nullptr;
    freezetime_cvar = nullptr;
    pending = {};
}
} // namespace skeet::rage
