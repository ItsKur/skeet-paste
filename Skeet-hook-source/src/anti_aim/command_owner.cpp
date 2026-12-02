#include "skeet/anti_aim/command_owner.hpp"
#include "skeet/anti_aim/builder.hpp"
#include <cmath>
#include "skeet/movement/simulation_environment.hpp"
#include "skeet/movement/steering_math.hpp"
#include "skeet/movement/types.hpp"
#include "skeet/client/target_refresh_runtime_owner.hpp"
#include "skeet/lagcomp/native_history_boundaries.hpp"
#include "skeet/core.hpp"
#include "skeet/network/tick_shift_status.hpp"
#include "skeet/rage/resolver_diagnostics.hpp"
#include "skeet/events/registry.hpp"
#include "skeet/movement/collision.hpp"
#include "skeet/movement/command_runtime.hpp"
#include <limits>
#include <algorithm>
#include <numbers>
#include <cstring>

namespace skeet::anti_aim {
namespace {
template <class T> T field(const void* object, std::uint32_t offset) noexcept {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}
template <class T> T& slot(void* object, std::uint32_t offset) noexcept {
    return *reinterpret_cast<T*>(static_cast<std::byte*>(object) + offset);
}
const void* shared_player(const CommandOwner& owner) noexcept {
    return owner.globals.shared_player ? *owner.globals.shared_player : nullptr;
}
std::size_t live_condition(const CommandOwner& owner, void* player,
                           const client::Command& command) noexcept {
    const auto velocity = field<MovementVector>(player, owner.offsets.velocity_36375c23);
    const auto flags = field<std::uint32_t>(player, owner.offsets.player_flags_e2fbe695);
    const auto duck = field<float>(player, owner.offsets.duck_3309c0cf);
    const bool crouching = (flags & 2u) || (command.movement.buttons & 4u) || duck > 0.5f;
    const bool slow = hotkey_active(owner.other.slow_motion_key.value.binding, owner.globals.input);
    return builder_condition((flags & 1u) != 0, crouching, slow,
                             std::hypot(velocity.x, velocity.y));
}
BuilderConfig live_builder_config(const CommandOwner& owner, void* player,
                                  const client::Command& command) noexcept {
    return resolve_builder_config(owner.global, owner.config, owner.extra,
                                  live_condition(owner, player, command));
}
bool shared_guard(const CommandOwner& owner) noexcept {
    const auto* shared = shared_player(owner);
    return shared && field<std::uint8_t>(shared, owner.offsets.guard_d720aea6) != 0;
}
const void* entity_by_handle(void* object, std::int32_t handle) {
    return engine::invoke<const void*>(object, 4, handle);
}
class PlayerEdge final : public EdgeEngine {
    void* player_;
    CommandOwner& owner_;

public:
    PlayerEdge(void* player, CommandOwner& owner) : player_(player), owner_(owner) {}
    const MovementVector& hull_minimum() override {
        return *engine::invoke<const MovementVector*>(player_, 76);
    }
    const MovementVector& hull_maximum() override {
        return *engine::invoke<const MovementVector*>(player_, 77);
    }
    const MovementVector& origin() override {
        return *engine::invoke<const MovementVector*>(player_, 10);
    }
    MovementAngles view_angles() override {
        MovementAngles result;
        engine::invoke<void>(owner_.engine_client, 18, &result);
        return result;
    }
    std::uint32_t point_contents_world(const MovementVector& point, std::uint32_t mask) override {
        return engine::invoke<std::uint32_t>(owner_.engine_trace, 1, &point, mask);
    }
    void trace_ray(const MovementCollisionRay& ray, std::uint32_t mask,
                   MovementCollisionFilter filter, MovementCollisionTrace& trace) override {
        owner_.phase2.collision.trace_ray(ray, mask, filter, trace);
    }
    float surface_friction(std::int16_t property) override {
        return owner_.phase2.collision.surface_friction(property);
    }
};
struct PlayerPitch {
    void* player;
    const CommandOwnerPitchRandomBindings& imports;
    static void seed(void* context, std::int32_t seed_value) {
        const auto& self = *static_cast<PlayerPitch*>(context);
        self.imports.seed(self.imports.context, seed_value);
    }
    static std::int32_t integer(void* context, std::int32_t minimum, std::int32_t maximum) {
        const auto& self = *static_cast<PlayerPitch*>(context);
        return self.imports.integer(self.imports.context, minimum, maximum);
    }
    static std::int32_t code(void* context) {
        return engine::invoke<std::int32_t>(static_cast<PlayerPitch*>(context)->player, 122);
    }
};
AnglePlayer capture_angle_player(const CommandOwner& owner, const client::CommandFrame& frame,
                                 void* player) {
    const auto& o = owner.offsets;
    const auto& entity = owner.phase6.entity_offsets;
    const auto* animation = field<const void*>(player, entity.animation_state);
    AnglePlayer result{};
    if (frame.weapon_kind_124 == 9 || *owner.globals.mode == owner.state.value_158) {
        const auto* weapon = reinterpret_cast<const void*>(std::uintptr_t(frame.weapon_address));
        result.gates.weapon_state_e1df7e9b =
            field<std::uint8_t>(weapon, o.weapon_state_e1df7e9b) != 0;
        result.gates.weapon_time_3b93667b = field<float>(weapon, o.weapon_time_3b93667b);
    }
    result.gates.tick_base_3d10b94c = field<std::int32_t>(player, o.tick_base_3d10b94c);
    result.gates.movement_type_8b5586f6 = field<std::int32_t>(player, o.movement_type_8b5586f6);
    result.gates.field_7fcb7381 = field<std::uint8_t>(player, o.field_7fcb7381) != 0;
    result.gates.has_weapon_3d52a1a7 = animation != nullptr;
    result.gates.entity = reinterpret_cast<ProximityEntity>(player);
    result.edge_scalar_3eb71843 = field<float>(player, o.edge_3eb71843);
    result.state_7501cb91 = field<std::uint8_t>(player, o.movement_type_7501cb91);
    if (animation) {
        result.weapon_pitch_340 = field<float>(animation, 0x340);
        result.animation = {field<float>(animation, 0xA4),  field<float>(animation, 0xF8),
                            field<float>(animation, 0xFC),  field<float>(animation, 0x11C),
                            field<float>(animation, 0x334), field<float>(animation, 0x338)};
        result.feet_yaw_80 = field<float>(animation, 0x80);
    }
    return result;
}
}
namespace {
// Manual-yaw latch state for the local player. Pressing a direction selects
// it; pressing the active direction again clears it.
struct ManualYawRuntime {
    std::int32_t direction = 0; // 0 none, 1 left, 2 right, 3 back, 4 forward
    std::uint32_t previous = 0; // previously-held key bits, for edge detection
};
ManualYawRuntime manual_yaw_runtime;

MovementAngles engine_view_angles(void* engine_client) noexcept {
    MovementAngles angles{};
    engine::invoke<void>(engine_client, 18, &angles);
    return angles;
}
float engine_view_yaw(void* engine_client) noexcept {
    return engine_view_angles(engine_client).yaw;
}
void update_manual_yaw_latch(CommandOwner& owner) {
    const auto& extra = owner.extra;
    const auto& input = owner.globals.input;
    const auto held = [&](const HotkeyConfig& key) {
        return hotkey_active(key.value.binding, input);
    };
    const std::uint32_t bits = (held(extra.manual_left_key) ? 1u : 0u) |
                               (held(extra.manual_right_key) ? 2u : 0u) |
                               (held(extra.manual_back_key) ? 4u : 0u) |
                               (held(extra.manual_forward_key) ? 8u : 0u);
    const std::uint32_t rising = bits & ~manual_yaw_runtime.previous;
    manual_yaw_runtime.previous = bits;
    for (std::int32_t direction = 1; direction <= 4; ++direction) {
        if (!(rising & (1u << (direction - 1))))
            continue;
        manual_yaw_runtime.direction =
            manual_yaw_runtime.direction == direction ? 0 : direction;
        break;
    }
}
// Offset from the engine view yaw for the latched direction; inverter mirrors L/R.
bool manual_yaw_offset(const CommandOwner& owner, float& offset) {
    switch (manual_yaw_runtime.direction) {
    case 1:
        offset = 90.0f;
        break;
    case 2:
        offset = -90.0f;
        break;
    case 3:
        offset = 180.0f;
        break;
    case 4:
        offset = 0.0f;
        break;
    default:
        return false;
    }
    if (hotkey_active(owner.extra.inverter_key.value.binding, owner.globals.input) &&
        (manual_yaw_runtime.direction == 1 || manual_yaw_runtime.direction == 2))
        offset = -offset;
    return true;
}

// ---------------------------------------------------------------------------
// Shared helpers.
std::int32_t feature_random(std::int32_t low, std::int32_t high) noexcept {
    static std::uint32_t x = 0x9E3779B9u;
    if (low > high)
        std::swap(low, high);
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return low + std::int32_t(x % std::uint32_t(high - low + 1));
}
float lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}
float lua_mod(float value, float modulus) noexcept {
    return value - std::floor(value / modulus) * modulus;
}
// Triangle wave in [0, 1] (period 2 / rate seconds) so spin lerps never overshoot.
float ping_pong(float time, float rate) noexcept {
    return 1.0f - std::fabs(lua_mod(time * rate, 2.0f) - 1.0f);
}
MovementVector entity_origin(void* entity) {
    return *engine::invoke<const MovementVector*>(entity, 10);
}
bool entity_dormant(void* entity) {
    return engine::invoke<bool>(static_cast<std::byte*>(entity) + 8, 9);
}
void* entity_at(const CommandOwner& owner, std::int32_t index) {
    return engine::invoke<void*>(owner.entity_list, 3, index);
}
void* threat_entity(const CommandOwner& owner) {
    const auto handle = owner.globals.target.handle;
    if (handle == -1 || !owner.entity_list)
        return nullptr;
    return const_cast<void*>(entity_by_handle(owner.entity_list, handle));
}
float distance(const MovementVector& a, const MovementVector& b) noexcept {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}
std::int32_t team_of(const CommandOwner& owner, const void* entity) {
    return field<std::int32_t>(entity, owner.offsets.movement_type_8b5586f6); // m_iTeamNum
}
bool knife_definition(std::uint16_t id) noexcept {
    return id == 41 || id == 42 || id == 59 || id == 74 || id == 75 || id == 76 || id == 78 ||
           (id >= 500 && id <= 525);
}
// -1 none, 0 double tap, 1 on shot anti-aim. Fake duck disables both.
int active_exploit(const CommandOwner& owner) noexcept {
    if (hotkey_active(owner.globals.height_hotkey, owner.globals.input))
        return -1;
    switch (network::tick_shift_status.mode) {
    case 1:
        return 0;
    case 2:
        return 1;
    default:
        return -1;
    }
}
// Yaw the "At targets" / "Local view" base points at.
float base_yaw(const CommandOwner& owner, const client::CommandFrame& frame,
               const Config& config) {
    if (config.yaw_base.value == 1 && owner.globals.target.handle != -1) {
        const auto& target = owner.globals.target.position;
        const float dx = target[0] - frame.origin_dc[0];
        const float dy = target[1] - frame.origin_dc[1];
        if (dx != 0.0f || dy != 0.0f)
            return std::atan2(dy, dx) * (180.0f / std::numbers::pi_v<float>);
    }
    return engine_view_yaw(owner.engine_client);
}

// ---------------------------------------------------------------------------
// Anti-bruteforce: enemy bullet impacts passing near our head re-roll the
// "AB" delay divisor, exactly like the reference's enemy-shot detector.
struct ImpactRecord {
    std::int32_t attacker;
    MovementVector position;
};
struct ImpactQueue {
    std::array<ImpactRecord, 16> items{};
    std::uint32_t count = 0;
    bool bound = false;
};
ImpactQueue impact_queue;
void impact_listener(void* context, events::GameEventReader& event,
                     events::EventPlayerIndices& players) {
    auto& queue = *static_cast<ImpactQueue*>(context);
    constexpr std::uint32_t userid = 0x8361150Eu;
    constexpr std::uint32_t coordinates[] = {0x6FC60D76u, 0x6EC61305u, 0x6DC60E5Cu};
    events::FieldValue user;
    std::array<events::FieldValue, 3> position;
    if (event.read(userid, events::FieldType::integer, user))
        return;
    for (unsigned axis = 0; axis != 3; ++axis)
        if (event.read(coordinates[axis], events::FieldType::floating, position[axis]))
            return;
    const auto index = players.player_for_user_id(user.integer);
    if (index < 1 || index > 64 || index == players.local_player_index())
        return;
    if (queue.count < queue.items.size())
        queue.items[queue.count++] = {
            index, {position[0].floating, position[1].floating, position[2].floating}};
}
struct BehaviourRuntime {
    std::int32_t tick_base_max = 0;
    bool defensive = false, lag_peek = false, flip = false, pass = true;
    std::int32_t lifetime = 0;
    std::int32_t ventured = 1;
    // On-hit trigger: local health seen last command and when it last dropped.
    std::int32_t last_health = 0;
    float hit_time = -100.0f;
    // On-use state.
    bool use_overridden = false, use_defuse = false;
    std::int32_t use_next = 0;
};
BehaviourRuntime behaviour;

MovementVector closest_segment_point(const MovementVector& point, const MovementVector& from,
                                     const MovementVector& to) noexcept {
    const MovementVector d{to.x - from.x, to.y - from.y, to.z - from.z};
    const float length = d.x * d.x + d.y * d.y + d.z * d.z;
    if (length <= 0.0f)
        return from;
    float t = ((point.x - from.x) * d.x + (point.y - from.y) * d.y + (point.z - from.z) * d.z) /
              length;
    t = std::clamp(t, 0.0f, 1.0f);
    return {from.x + d.x * t, from.y + d.y * t, from.z + d.z * t};
}
void process_enemy_shots(CommandOwner& owner, void* player) {
    if (!impact_queue.bound) {
        owner.defensive.events.add({events::bullet_impact_hash, &impact_queue, impact_listener});
        impact_queue.bound = true;
    }
    const auto count = impact_queue.count;
    impact_queue.count = 0;
    if (!count || !owner.entity_list || !owner.globals.maximum_clients)
        return;
    const auto my_team = team_of(owner, player);
    const auto maximum = (std::min)(*owner.globals.maximum_clients, 64);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto& impact = impact_queue.items[i];
        void* attacker = entity_at(owner, impact.attacker);
        if (!attacker || attacker == player || entity_dormant(attacker) ||
            team_of(owner, attacker) == my_team)
            continue;
        auto enemy_view = entity_origin(attacker);
        enemy_view.z += 64.0f;
        float mine = -1.0f, closest = std::numeric_limits<float>::max();
        for (std::int32_t index = 1; index <= maximum; ++index) {
            void* friendly = entity_at(owner, index);
            if (!friendly || entity_dormant(friendly) || team_of(owner, friendly) != my_team ||
                field<std::int32_t>(friendly, owner.defensive.health) <= 0)
                continue;
            auto head = entity_origin(friendly);
            const auto view = field<MovementVector>(friendly, owner.defensive.view_offset);
            head = {head.x + view.x, head.y + view.y, head.z + view.z};
            const float d =
                distance(head, closest_segment_point(head, enemy_view, impact.position));
            closest = (std::min)(closest, d);
            if (friendly == player)
                mine = d;
        }
        if (mine >= 0.0f && (mine < 40.0f || (closest == mine && mine < 128.0f))) {
            behaviour.ventured = feature_random(1, 4);
            break;
        }
    }
}

// Delay tick: the modifier/body switch only advances when this passes.
bool restrict_switch(const BuilderExtras& extras) {
    const auto delay = extras.delay;
    if (delay == 1)
        return true;
    const auto lifetime = behaviour.lifetime;
    switch (delay) {
    case 15:
        return lifetime % feature_random(1, 4) == 0;
    case 16:
        return lifetime % feature_random(2, 6) == 0;
    case 17:
        return lifetime % (std::max)(1, behaviour.ventured) == 0;
    default:
        return lifetime % delay == 0;
    }
}
// Defensive detection (tick base dropping >3 below the maximum seen, or the
// simulation time running backwards) plus the per-cycle lifetime/switch.
void track_behaviour(CommandOwner& owner, void* player, const BuilderExtras& extras,
                     int exploit) {
    auto& r = behaviour;
    const auto tick_base = field<std::int32_t>(player, owner.offsets.tick_base_3d10b94c);
    const auto difference = tick_base - r.tick_base_max;
    const bool was_defensive = r.defensive;
    r.defensive = difference < -3;
    const auto health = field<std::int32_t>(player, owner.defensive.health);
    if (health > 0 && r.last_health > health)
        r.hit_time = *owner.globals.current_time;
    r.last_health = health;
    if (std::abs(difference) > 64)
        r.tick_base_max = 0;
    r.tick_base_max = (std::max)(tick_base, r.tick_base_max);
    const auto& entity = owner.phase6.entity_offsets;
    const bool was_lag_peek = r.lag_peek;
    r.lag_peek = field<float>(player, entity.simulation_time) <
                 field<float>(player, entity.old_simulation_time);
    // Diagnostic (SKEET_DIAGNOSTICS): answers whether the tick-base drop is
    // ever visible at this sample point. Logged only when a state flips or a
    // large drop is seen, so it is silent in normal operation.
    if (rage::diagnostic_active() &&
        (r.defensive != was_defensive || r.lag_peek != was_lag_peek || difference < -3))
        rage::diagnostic("DEFENSIVE_TRACE", false,
                         "tick_base=%d max=%d diff=%d defensive=%d lag_peek=%d exploit=%d "
                         "choked=%d sched=%08X ts_mode=%d ts_ready=%d movement_owner=%d",
                         tick_base, r.tick_base_max, difference, int(r.defensive),
                         int(r.lag_peek), exploit, int(*owner.globals.choked),
                         unsigned(owner.globals.scheduler_flags), int(network::tick_shift_status.mode),
                         int(network::tick_shift_status.charged), int(owner.movement_owner != nullptr));
    if (*owner.globals.choked == 0) {
        ++r.lifetime;
        r.pass = restrict_switch(extras);
        if (r.pass)
            r.flip = !r.flip;
    }
}

// ---------------------------------------------------------------------------
// On use anti-aim: lets the first use tick through, then strips IN_USE so the
// anti-aim keeps running, unless defusing / at the planted bomb / planting.
bool on_use_anti_aim(CommandOwner& owner, const client::CommandFrame& frame, void* player,
                     client::Command& command) {
    auto& r = behaviour;
    if (!owner.extra.on_use_aa.value || !frame.weapon_address) {
        r.use_overridden = r.use_defuse = false;
        return false;
    }
    auto& buttons = command.movement.buttons;
    const bool using_key = (buttons & 0x20u) != 0;
    const bool in_bomb_zone = field<std::uint8_t>(player, owner.offsets.field_7fcb7381) != 0;
    const bool counter_terrorist = team_of(owner, player) == 3;
    if (in_bomb_zone || counter_terrorist) {
        auto& proximity = owner.phase4.angles.proximity;
        if (const auto* list = proximity.list(); list && list->count > 0) {
            const auto bomb = list->entities[list->count - 1];
            if (bomb && proximity.active(bomb)) {
                const auto a = proximity.origin(bomb);
                const auto b = entity_origin(player);
                const float dx = a[0] - b.x, dy = a[1] - b.y, dz = a[2] - b.z;
                if (std::sqrt(dx * dx + dy * dy + dz * dz) < 61.0f)
                    r.use_defuse = true;
            }
        }
    }
    if (field<std::uint8_t>(player, owner.offsets.cached_a15c3105)) // m_bIsDefusing
        r.use_defuse = true;
    const bool block = r.use_defuse || (frame.weapon_id_d8 == 49 && in_bomb_zone);
    if (using_key) {
        if (!r.use_overridden) {
            r.use_next = command.number + 1;
            r.use_overridden = true;
        }
        if (command.number >= r.use_next && !block)
            buttons &= ~0x20u;
    } else {
        r.use_overridden = r.use_defuse = false;
    }
    return using_key && !block;
}
// Anti-backstab: a knife-wielding threat within 256 units -> face it, pitch up.
bool backstab_threat(const CommandOwner& owner, void* player) {
    if (!owner.extra.anti_backstab.value)
        return false;
    void* threat = threat_entity(owner);
    if (!threat || entity_dormant(threat))
        return false;
    if (distance(entity_origin(threat), entity_origin(player)) >= 256.0f)
        return false;
    const auto weapon_handle =
        field<std::int32_t>(threat, owner.phase6.entity_offsets.weapon_handle);
    if (weapon_handle == -1)
        return false;
    const void* weapon = entity_by_handle(owner.entity_list, weapon_handle);
    return weapon && knife_definition(field<std::uint16_t>(weapon, owner.defensive.item_definition));
}
// Safe head (Air melee / Height difference).
bool safe_head(CommandOwner& owner, const client::CommandFrame& frame, void* player,
               const client::Command& command) {
    const auto mask = std::uint32_t(owner.extra.safe_head.value);
    if (!mask)
        return false;
    void* threat = threat_entity(owner);
    if (!threat || entity_dormant(threat))
        return false;
    const auto mine = entity_origin(player);
    const auto theirs = entity_origin(threat);
    const float height = mine.z - theirs.z;
    const bool grounded =
        (field<std::uint32_t>(player, owner.offsets.player_flags_e2fbe695) & 1u) != 0;
    const bool jumping = !grounded || (command.movement.buttons & 2u);
    const bool melee = frame.weapon_address && frame.weapon_kind_124 == 0;
    if ((mask & 1u) && jumping && melee && height > -32.0f)
        return true;
    if (!(mask & 2u) || height <= 64.0f)
        return false;
    if (distance(mine, theirs) < 1024.0f)
        return true;
    const auto view = field<MovementVector>(player, owner.defensive.view_offset);
    const MovementVector eye{mine.x + view.x, mine.y + view.y, mine.z + view.z};
    const MovementVector end{theirs.x, theirs.y, theirs.z + 56.0f};
    const auto ray = make_movement_hull_ray(eye, end, {0, 0, 0}, {0, 0, 0});
    MovementCollisionTrace trace{};
    trace.fraction = 1.0f;
    trace.hitgroup = -1;
    trace.hitbox = -1;
    owner.phase2.collision.trace_ray(
        ray, 0x4600400Bu,
        {MovementCollisionFilterKind::skip_player,
         static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(player)), 0, 0},
        trace);
    return trace.entity == static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(threat));
}

// ---------------------------------------------------------------------------
// Defensive anti-aim + LC breaker.
bool lc_breaker_requested(const CommandOwner& owner, const client::CommandFrame& frame,
                          void* player, const client::Command& command) {
    const auto mask = std::uint32_t(owner.extra.lc_breaker.value);
    if (!mask || !frame.weapon_address)
        return false;
    if (mask & 1u) { // Can't shoot
        const auto* weapon = reinterpret_cast<const void*>(std::uintptr_t(frame.weapon_address));
        const float interval = *owner.globals.interval;
        const float simulation =
            field<float>(player, owner.phase6.entity_offsets.simulation_time);
        const auto ticks = [&](float time) {
            return interval > 0.0f ? std::int32_t(std::floor(0.5f + time / interval)) : 0;
        };
        const auto attack =
            ticks(field<float>(player, owner.defensive.next_attack) - simulation) - 1;
        const auto shot =
            ticks(field<float>(weapon, owner.defensive.next_primary_attack) - simulation) - 1;
        if (frame.weapon_kind_124 != 9 && (attack > 0 || shot > 0))
            return true;
    }
    const bool grounded =
        (field<std::uint32_t>(player, owner.offsets.player_flags_e2fbe695) & 1u) != 0;
    const bool jumping = !grounded || (command.movement.buttons & 2u);
    const bool crouching = (command.movement.buttons & 4u) != 0;
    return ((mask & 2u) && jumping) || ((mask & 4u) && crouching && grounded);
}
bool quick_peeking(const CommandOwner& owner) noexcept {
    const auto* movement = owner.movement_owner;
    return movement && movement->quick_peek_config.enabled.value &&
           hotkey_active(movement->quick_peek_config.hotkey.value.binding, owner.globals.input);
}

bool defensive_command_triggers_met(const CommandOwner& owner, void* player,
                                    const client::Command& command, int exploit) {
    const auto mask = std::uint32_t(owner.extra.defensive_triggers.value);
    if (!mask)
        return true;
    float height_delta = 0.0f;
    if ((mask & 24u) && owner.globals.target.handle != -1)
        height_delta = entity_origin(player).z - owner.globals.target.position[2];
    return defensive_triggers_met(
        mask, {(mask & 1u) && quick_peeking(owner), (command.movement.buttons & 0x2000u) != 0,
               *owner.globals.current_time - behaviour.hit_time < 0.5f, height_delta, exploit == 1});
}

bool defensive_ping_allowed(const CommandOwner& owner) {
    const auto& extra = owner.extra;
    const auto handle = owner.globals.target.handle;
    if (extra.defensive_ping_safe.value && handle != -1) {
        const void* resource =
            owner.defensive.player_resource ? *owner.defensive.player_resource : nullptr;
        if (!resource)
            return false;
        const auto index = std::uint32_t(handle) & 0xFFFu;
        const auto ping = field<std::int32_t>(resource, owner.defensive.ping + index * 4u);
        if (ping > 90) // only high ping is unsafe; LAN/low ping is fine
            return false;
    }
    return true;
}
void defensive_snap_angles(const CommandOwner& owner, const DefensiveSnapConfig& snap,
                           float base, AngleOverride& result) {
    const auto& r = behaviour;
    const float now = *owner.globals.current_time;
    float pitch = 0.0f;
    switch (snap.pitch_mode) {
    case 1:
        pitch = float(r.lifetime % 2 == 0 ? snap.pitch_max : snap.pitch_min);
        break;
    case 2:
        pitch = float(feature_random(snap.pitch_min, snap.pitch_max));
        break;
    case 3:
        pitch = lerp(float(snap.pitch_min), float(snap.pitch_max), ping_pong(now, 6.0f));
        break;
    default:
        break;
    }
    if (snap.pitch_mode != 0) { // None keeps the regular pitch
        result.pitch = true;
        result.pitch_value = std::clamp(pitch, -89.0f, 89.0f);
    }
    if (snap.yaw_mode == 0)
        return; // None keeps the regular yaw and its modifier
    const float degree = float(snap.yaw_degree);
    float yaw = 0.0f;
    switch (snap.yaw_mode) {
    case 1:
        yaw = 0.5f * (r.flip ? degree : -degree);
        break;
    case 2:
        yaw = 0.5f * float(feature_random(-snap.yaw_degree, snap.yaw_degree));
        break;
    default:
        yaw = 0.5f * lerp(-degree, degree, ping_pong(now, 3.0f));
        break;
    }
    result.yaw = true;
    result.yaw_value = normalize_movement_angle(base + 180.0f + yaw);
    result.skip_modifier = true;
    result.over_edge = true;
}

// ---------------------------------------------------------------------------
// LBY breaker (native port of "LBY Breaker for GS"). On the first command of
// each choke cycle the yaw is offset by the desync amount and that command is
// choked; roll has its own hotkey/inverter. Phase 2's alternating micro move
// replaces the script's fixed 0.1 forward move.
bool lby_breaker_active(const CommandOwner& owner) noexcept {
    const auto& extra = owner.extra;
    return extra.lby_breaker.value &&
           hotkey_active(extra.lby_breaker_key.value.binding, owner.globals.input) &&
           !hotkey_active(owner.globals.height_hotkey, owner.globals.input); // not in fake duck
}
bool lby_roll_active(const CommandOwner& owner) noexcept {
    return lby_breaker_active(owner) &&
           hotkey_active(owner.extra.lby_roll_key.value.binding, owner.globals.input);
}
client::ScriptCommandEnvironment live_roll_guard(const CommandOwner& owner) noexcept {
    auto guard = owner.phase2.roll_guard;
    guard.shared_player = owner.globals.shared_player;
    guard.player_guard = owner.offsets.rule_bf567619;
    return guard;
}
void apply_lby_breaker(const CommandOwner& owner, const client::CommandFrame& frame, void* player,
                       client::Command& command, std::uint8_t& send_packet, bool defensive_active) {
    if (!lby_breaker_active(owner) || defensive_active || behaviour.defensive)
        return;
    // DT shifting/recharging ticks belong to the tick shift owner.
    if (network::tick_shift_status.mode == 1 && !network::tick_shift_status.charged)
        return;
    const auto move_type = field<std::uint8_t>(player, owner.offsets.movement_type_7501cb91);
    if (move_type == 8 || move_type == 9) // noclip / ladder
        return;
    if (!frame.weapon_address || frame.weapon_kind_124 == 9) // grenades
        return;
    const auto& extra = owner.extra;
    if (*owner.globals.choked == 0 && !(command.movement.buttons & 1u)) {
        const float desync = float(std::clamp(extra.lby_desync.value, 0, 65));
        const bool inverted = hotkey_active(extra.lby_inverter_key.value.binding, owner.globals.input);
        command.angles[1] = normalize_movement_angle(command.angles[1] - (inverted ? desync : -desync));
        send_packet = 0;
    }
    if (lby_roll_active(owner) && !(command.movement.buttons & 0x801u) &&
        !client::command_roll_blocked(live_roll_guard(owner))) {
        const float roll = float(std::clamp(extra.lby_roll.value, -50, 50));
        command.angles[2] =
            hotkey_active(extra.lby_roll_inverter_key.value.binding, owner.globals.input) ? roll
                                                                                          : -roll;
    }
}
} // namespace
AngleFrame capture_angle_frame(const client::CommandFrame& frame) noexcept {
    return {{frame.flags, frame.previous_command.movement.buttons, frame.choke_limit_fc,
             frame.choked_15c, frame.weapon_id_d8, frame.state_104, frame.weapon_kind_124,
             frame.previous_command.angles[0], frame.previous_command.angles[1]},
            frame.scalar_c0,
            frame.previous_command.movement.forward_move,
            frame.height_164,
            field<float>(&frame, 0x9C),
            frame.angle_b8,
            field<float>(&frame, 0xA0),
            frame.velocity_150[2],
            frame.origin_10c,
            frame.origin_168,
            frame.origin_dc,
            frame.command_number_ac};
}
void command_owner_phase2(CommandOwner& owner, void* player, void* weapon, client::Command& command,
                          const std::array<float, 3>& incoming_angles, std::uint8_t& send_packet) {
    auto effective = live_builder_config(owner, player, command);
    // LBY breaker: keep phase 2's still-standing micro move/choke running even
    // without body yaw (not while quick peeking), and leave roll to the breaker.
    if (lby_breaker_active(owner)) {
        if (!effective.global.body_yaw.value && !quick_peeking(owner))
            effective.global.body_yaw.value = 1;
        if (lby_roll_active(owner))
            effective.config.roll.value = 0;
    }
    const auto& global = effective.global;
    const auto& config = effective.config;
    (void)weapon; // native phase2's first stack argument is unused
    if (!global.enabled.value) {
        owner.state.flags_130 &= ~2u;
        return;
    }
    const auto& o = owner.offsets;
    const auto* animation = field<const void*>(player, owner.phase6.entity_offsets.animation_state);
    const PrecalculationPlayer snapshot{
        field<std::uint32_t>(player, o.player_flags_e2fbe695),
        animation != nullptr,
        animation && *owner.globals.choked == 0 ? field<float>(animation, 0x80) : 0.0f,
        shared_guard(owner),
        field<std::uint8_t>(player, o.movement_type_7501cb91),
        field<MovementVector>(player, o.velocity_36375c23),
        field<float>(player, o.duck_3309c0cf),
        field<float>(player, o.rate_fb7e3404),
        field<std::uint8_t>(player, o.ducking_6b1a59b5) != 0};
    const auto& base = owner.phase2;
    auto live_environment = owner.environment;
    live_environment.interval = owner.globals.interval;
    live_environment.entity_list = owner.entity_list;
    live_environment.engine_trace_flag = owner.globals.trace_flag;
    const MovementCaptureInput movement{owner.movement.offsets, owner.movement.convars,
                                        *owner.globals.interval, &live_environment};
    auto roll_guard = base.roll_guard;
    roll_guard.shared_player = owner.globals.shared_player;
    roll_guard.player_guard = owner.offsets.rule_bf567619;
    const PrecalculationLiveFields live{o.duck_3309c0cf,       o.rate_fb7e3404,
                                        o.ducking_6b1a59b5,    o.player_flags_e2fbe695,
                                        &owner.globals.choked, &owner.globals.interval};
    const LivePrecalculationBindings bindings{
        player, movement, live_environment, base.collision, base.workspace, roll_guard, live};
    precalculate_live_command_angles(global, config, owner.precalculation, snapshot,
                                     *owner.globals.choked, command, incoming_angles, send_packet,
                                     bindings);
}
void command_owner_phase4(CommandOwner& owner, client::CommandFrame& frame, void* player,
                          client::Command& command, std::uint8_t& send_packet) {
    const auto condition = live_condition(owner, player, command);
    auto effective = resolve_builder_config(owner.global, owner.config, owner.extra, condition);
    auto& global = effective.global;
    auto& config = effective.config;
    const auto& extras = effective.extras;
    const auto& extra = owner.extra;
    const int exploit = active_exploit(owner);
    const auto defensive = resolve_defensive_snap(extra, condition);
    const bool defensive_available =
        defensive.enabled && (defensive.pitch_mode || defensive.yaw_mode) && exploit >= 0 &&
        extra.defensive_snap.value && (exploit != 1 || extra.defensive_on_shot.value) &&
        hotkey_active(extra.defensive_snap_key.value.binding, owner.globals.input);
    if (!global.enabled.value || (frame.secondary_flags & 4u) ||
        (!global.pitch.value && !global.yaw.value && !global.body_yaw.value &&
         !defensive_available)) {
        update_command_flags(frame.flags, owner.state.flags_130);
        return;
    }
    process_enemy_shots(owner, player);
    track_behaviour(owner, player, extras, exploit);
    update_manual_yaw_latch(owner);
    // Warmup: no body yaw while the warmup period runs.
    if (extra.warmup_aa.value) {
        const auto* rules = shared_player(owner);
        if (rules && field<std::uint8_t>(rules, owner.defensive.warmup) != 0)
            global.body_yaw.value = 0;
    }
    const bool regular_angles = global.pitch.value || global.yaw.value || global.body_yaw.value;
    // Strip IN_USE before any use gating sees it.
    bool using_anti_aim = regular_angles && on_use_anti_aim(owner, frame, player, command);
    // Edge yaw hotkey gates the stock Edge yaw toggle.
    if (config.edge_yaw.value && !hotkey_active(extra.edge_yaw_key.value.binding,
                                                owner.globals.input))
        config.edge_yaw.value = 0;

    const auto* shared = shared_player(owner);
    const bool guard = shared_guard(owner);
    const EligibilityGuard eligibility_guard{
        shared != nullptr, guard, guard ? field<float>(shared, owner.offsets.clock_9f8e7f71) : 0.0f,
        *owner.globals.current_time};
    const auto& eligibility_source = owner.phase4.eligibility;
    const EligibilityBindings eligibility{
        eligibility_source.input_system, eligibility_source.engine_client,
        eligibility_source.hud_context, eligibility_source.find_hud};
    if (!command_eligible(
            {true, global.pitch.value, global.yaw.value, global.body_yaw.value, defensive_available},
            {frame.flags, frame.secondary_flags}, eligibility_guard, owner.state.value_1c4,
            eligibility, owner.state.flags_130))
        return;

    if (config.yaw_base.value == 1 || config.freestanding.value ||
        config.freestanding_body_yaw.value || extra.safe_head.value || extra.anti_backstab.value ||
        (defensive_available &&
         (extra.defensive_ping_safe.value || (extra.defensive_triggers.value & 24))))
        owner.phase4.target_refresh.refresh(owner.globals.target, player, command,
                                            frame.previous_command.movement.buttons,
                                            field<float>(&frame, 0x11C));
    const bool defensive_allowed =
        defensive_available && defensive_command_triggers_met(owner, player, command, exploit) &&
        defensive_ping_allowed(owner);
    if (!regular_angles) {
        if (!defensive_allowed)
            return;
        using_anti_aim = on_use_anti_aim(owner, frame, player, command);
    }
    const auto cached = command_uses_cached_angles(
        field<std::uint8_t>(player, owner.offsets.cached_a15c3105) != 0,
        field<std::int32_t>(player, owner.offsets.movement_type_8b5586f6), frame.flags,
        command.movement.buttons, owner.phase4.angles.proximity,
        reinterpret_cast<ProximityEntity>(player));
    const auto previous_phase = owner.state.value_190;
    AngleCycleState cycle{owner.state.flags_130, owner.state.value_190, owner.state.saved_yaw_198};
    begin_angle_cycle(cached, frame.choked_15c, config.yaw_offsets.value[3], cycle);
    owner.state.flags_130 = cycle.flags_130;
    owner.state.value_190 = cycle.phase_190;
    owner.state.saved_yaw_198 = cycle.saved_yaw_198;
    // Delay tick: hold the modifier/body switch until the delay passes.
    if (owner.state.value_190 != previous_phase && !behaviour.pass)
        owner.state.value_190 = previous_phase;

    if (frame.state_104 == 8)
        return;
    owner.state.reference_yaw_258 = field<float>(owner.finisher.animation_1d8.data(), 0x80);

    // Feature overrides, in the reference priority: use > backstab > manual,
    // then defensive angles and safe head when neither manual nor use is active.
    AngleOverride override_angles;
    const auto view = engine_view_angles(owner.engine_client);
    float manual_offset = 0.0f;
    const bool manual = !using_anti_aim && manual_yaw_offset(owner, manual_offset);
    const bool backstab = !using_anti_aim && backstab_threat(owner, player);
    const bool defensive_active = defensive_allowed && !manual && !using_anti_aim && !backstab;
    if (!regular_angles && !defensive_active)
        return;
    if (using_anti_aim) {
        override_angles.yaw = true;
        override_angles.yaw_value = normalize_movement_angle(view.yaw);
        override_angles.pitch = true;
        override_angles.pitch_value = view.pitch;
    } else if (backstab) {
        override_angles.yaw = true;
        override_angles.yaw_value = normalize_movement_angle(base_yaw(owner, frame, config));
        override_angles.pitch = true;
        override_angles.pitch_value = -89.0f;
    } else if (manual) {
        override_angles.yaw = true;
        override_angles.yaw_value = normalize_movement_angle(view.yaw + manual_offset);
        override_angles.skip_modifier = override_angles.static_body =
            extra.static_manual_yaw.value != 0;
    }
    if (manual || using_anti_aim)
        config.freestanding.value = 0;
    if (!manual && !using_anti_aim) {
        if (defensive_active)
            defensive_snap_angles(owner, defensive, base_yaw(owner, frame, config), override_angles);
        if (safe_head(owner, frame, player, command)) {
            override_angles.yaw = true;
            override_angles.yaw_value =
                normalize_movement_angle(base_yaw(owner, frame, config) + 180.0f + 20.0f);
            override_angles.skip_modifier = true;
            override_angles.body = true;
            override_angles.body_value = 1.0f;
            override_angles.pitch = true;
            override_angles.pitch_value = 89.0f;
        }
    }

    auto angle_frame = capture_angle_frame(frame);
    const auto angle_player = capture_angle_player(owner, frame, player);
    const auto& base = owner.phase4.angles;
    const FreestandingContext freestanding{
        owner.globals.scheduler_flags, owner.globals.height_hotkey,
        owner.globals.input,           owner.globals.target.handle,
        owner.globals.target.position, {owner.entity_list, entity_by_handle}};
    const BodyFreestandingContext body_context{owner.globals.target.handle,
                                               owner.globals.target.position,
                                               owner.globals.shot_position, freestanding.entities};
    LiveBodyFreestandingSource body_bones{player, owner.phase6.bones,
                                          owner.phase6.entity_offsets.eye_angles,
                                          owner.phase6.entity_offsets.pose_parameters};
    const LiveBodyYawFreestandingBindings body{
        {config.yaw_base.value, owner.parameters.value_148},
        body_context,
        body_bones,
        base.body_math,
        base.clipper,
        base.workspace};
    PlayerEdge edge(player, owner);
    PlayerPitch pitch_context{player, base.pitch};
    const PitchInterfaces pitch{&pitch_context, PlayerPitch::seed, PlayerPitch::integer,
                                PlayerPitch::code};
    const LiveAngleStageBindings angles{base.proximity,
                                        edge,
                                        base.ballistics,
                                        freestanding,
                                        body,
                                        pitch,
                                        base.random,
                                        owner.globals.trace_flag,
                                        owner.globals.last_body_command,
                                        owner.globals.shot_command,
                                        owner.globals.last_sent_command,
                                        owner.globals.shot_correction != 0,
                                        hotkey_active(extra.inverter_key.value.binding,
                                                      owner.globals.input),
                                        effective.jitter_ways,
                                        &extras,
                                        &override_angles};
    ActionGateGlobals globals{*owner.globals.mode,         *owner.globals.choked,
                              *owner.globals.interval,     owner.globals.scheduler_flags,
                              owner.globals.target.handle, freestanding.entities};
    const bool anti_aim_applied =
        process_angle_stage(global, config, owner.parameters, owner.state,
                            angle_frame, angle_player, globals, command, send_packet, angles);
    frame.flags = angle_frame.gates.flags;
    owner.globals.scheduler_flags = globals.command_flags;
    // LC breaker: request a defensive tick-base shift (consumed by tick shift).
    // A configured defensive snap requests the shift itself, so it no longer
    // depends on an LC breaker condition happening to fire.
    if (exploit >= 0 && (defensive_active || lc_breaker_requested(owner, frame, player, command)))
        owner.globals.scheduler_flags |= 0x80000u;
    if (anti_aim_applied)
        apply_lby_breaker(owner, frame, player, command, send_packet, defensive_active);
}
void command_owner_phase6(CommandOwner& owner, client::CommandFrame& frame, void* player,
                          client::Command& command, std::uint8_t& send_packet) {
    const auto effective = live_builder_config(owner, player, command);
    const auto& global = effective.global;
    if (!global.enabled.value || !global.body_yaw.value || !send_packet)
        return;
    const auto& base = owner.phase6;
    if (!field<const void*>(player, base.entity_offsets.animation_state))
        return;
    const auto& o = owner.offsets;
    const animation::AnimationAngleHistory history{owner.globals.pending_angles_active != 0,
                                                   *owner.globals.mode,
                                                   owner.globals.pending_angles};
    const animation::AnimationUpdateTiming timing{
        *owner.globals.sequence, *owner.globals.current_time, *owner.globals.interval, nullptr,
        &base.reset_byte};
    const auto update = lagcomp::native_history_animation_engine(base.animation_update);
    const LiveFinisherBindings bindings{player,
                                        slot<void*>(player, base.entity_offsets.animation_state),
                                        slot<float>(player, base.entity_offsets.field_a2a8247f),
                                        base.simulation_time,
                                        owner.state.build_bones_12c,
                                        slot<RageVector>(player, base.entity_offsets.eye_angles),
                                        base.final_angles,
                                        base.entity_offsets,
                                        history,
                                        timing,
                                        update,
                                        base.set_absolute_angles,
                                        base.bones};
    const FinisherPlayer snapshot{
        static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(player)),
        field<std::uint32_t>(player, o.flags_38ca5228),
        field<std::uint8_t>(player, o.field_043fa575),
        field<std::uint8_t>(player, o.field_334b460c), field<float>(player, o.field_86a5f8b3 - 4u)};
    finish_command_angles(global.enabled.value != 0, global.body_yaw.value,
                          owner.finisher, snapshot, frame.command_number_ac, command, send_packet,
                          bindings);
}
} // namespace skeet::anti_aim
