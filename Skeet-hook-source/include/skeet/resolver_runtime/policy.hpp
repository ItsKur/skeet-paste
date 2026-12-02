#pragma once
#include "skeet/config.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace skeet::resolver_runtime {
enum class Mode : int { legacy, automatic, hybrid, formula, bruteforce };
enum class Setting : unsigned {
    mode, auto_brute, classifier, formula, trace, selection, learning, disagreement,
    brute_sequence, feedback, body, logs, display, miss_threshold, confidence, body_hp, count
};
constexpr unsigned setting_count = unsigned(Setting::count);
constexpr std::uint32_t setting_hash(unsigned index) noexcept { return 0xDA730100u + index; }
inline constexpr std::array<int, setting_count> setting_defaults{
    0, 1, 2, 2, 2, 1, 2, 1, 2, 1, 0, 1, 0, 2, 60, 30};
inline constexpr std::array<int, setting_count> setting_maximum{
    4, 1, 2, 2, 2, 1, 2, 2, 2, 1, 3, 2, 3, 10, 100, 100};
struct Options {
    std::array<int, setting_count> values = setting_defaults;
    int operator[](Setting key) const noexcept { return values[unsigned(key)]; }
    Mode mode() const noexcept { return Mode((*this)[Setting::mode]); }
    bool active() const noexcept { return mode() != Mode::legacy; }
    bool operator==(const Options&) const = default;
};
// Fixed resolver profile used by the ragebot. The per-setting menu controls were
// removed; saved config values are still parsed for compatibility but ignored.
inline constexpr Options fixed_profile{{2, 1, 2, 2, 2, 1, 2, 2, 2, 1, 1, 2, 0, 2, 60, 30}};
struct ResolverSettings {
    std::array<IntegerConfig, setting_count> cells = [] {
        std::array<IntegerConfig, setting_count> result{};
        for (unsigned i = 0; i < setting_count; ++i)
            result[i] = {{{nullptr, nullptr, setting_hash(i)}, 4, ConfigType::integer, 0},
                         setting_defaults[i]};
        return result;
    }();
    Options snapshot() const noexcept;
};
void register_settings(ConfigRegistries&, ResolverSettings&) noexcept;
constexpr bool valid_steam_identity(std::uint64_t id) noexcept {
    return (id >> 56) == 1 && ((id >> 52) & 15) == 1 &&
           ((id >> 32) & 0xFFFFF) == 1 && std::uint32_t(id) != 0;
}
enum class Movement : unsigned { stand, run, slowwalk, air, crouch, crouchwalk, air_crouch, count };
enum class AntiAim : unsigned { unknown, static_yaw, jitter, jitter_alt, jitter_random, spin, switch_yaw, count };
enum class Signal : unsigned { trace, memory, last_hit, pose, lby, impact, movement, count };
constexpr unsigned signal_count = unsigned(Signal::count);
struct Vote {
    unsigned attempt = 3; float weight = 0;
    bool valid() const noexcept;
    bool operator==(const Vote&) const = default;
};
struct ResolverObservation {
    std::uint64_t identity = 0; // validated SteamID, zero means session-only
    std::uintptr_t entity = 0;
    int tick = -1, receive_tick = -1, choke = 1;
    float time = 0, eye = 0, feet = 0, max_yaw = 0, speed = 0, duck = 0, lby = 0;
    float pose = 0, playback = 0;
    bool grounded = true, has_pose = false, has_playback = false, discontinuity = false;
    std::array<Vote, signal_count> signals{};
    std::optional<float> pre_flick_yaw;
};
struct ResolverDecision {
    unsigned attempt = 3;
    float yaw = 0, confidence = 0;
    Movement movement = Movement::stand;
    AntiAim aa = AntiAim::unknown;
    unsigned signature = 0;
    bool applied = false, trackable = false, brute = false, freestanding = false;
    const char* reason = "legacy";
    std::array<Vote, signal_count> votes{};
};
struct Effectiveness {
    std::array<float, 3> hits{}, misses{};
    std::array<float, 3> brute_hits{}, brute_misses{};
    std::array<float, 3> recency{};
};
struct SignatureMemory {
    std::uint32_t used = 0;
    unsigned signature = 0;
    std::array<Effectiveness, unsigned(Movement::count)> states{};
    std::array<float, signal_count> signal_hits{}, signal_misses{};
    std::array<float, signal_count * signal_count> agreement{}, disagreement{};
    std::array<float, 5> mode_hits{}, mode_misses{};
    std::uint64_t updated = 0;
};
struct PlayerMemory {
    std::uint64_t identity = 0, updated = 0;
    std::array<SignatureMemory, 32> signatures{};
};
struct FiredDecision {
    int id = -1, command = -1, tick = -1;
    std::uint64_t identity = 0, epoch = 0;
    ResolverDecision decision{};
    Options settings{};
    int expected_damage = 0, expected_group = 0;
    bool pending = false;
};
struct RecordedDecision {
    int tick = -1, receive_tick = -1;
    ResolverDecision decision{};
    Options settings{};
    std::optional<float> pre_flick_yaw;
};
struct PolicyState {
    Options settings{};
    ResolverObservation observation{};
    ResolverDecision decision{};
    PlayerMemory memory{};
    std::uintptr_t entity = 0;
    std::uint64_t identity = 0, epoch = 0, revision = 0, cached_revision = ~0ull;
    std::array<float, 16> yaws{};
    unsigned yaw_count = 0, yaw_next = 0, misses = 0;
    unsigned last_hit = 3, next_shot = 0;
    unsigned missed_mask = 0; // attempts that verified-missed since the last hit

    float last_hit_time = -1000;
    Vote impact{};
    float impact_time = -1000;
    std::array<FiredDecision, 64> shots{};
    std::array<RecordedDecision, 32> records{};
    unsigned next_record = 0;
    unsigned cached_fallback = 3;
    bool memory_loaded = false;
};
Movement classify_movement(const ResolverObservation&) noexcept;
void reset_policy(PolicyState&) noexcept;
void reset_policy_life(PolicyState&) noexcept;
AntiAim classify_aa(const PolicyState&) noexcept;
ResolverDecision resolve(PolicyState&, const ResolverObservation&, const Options&,
                         unsigned fallback_attempt) noexcept;
const FiredDecision* remember_shot(PolicyState&, int id, int command, int tick, int record_tick,
                   unsigned record_attempt, int damage, int group, int receive_tick = -1) noexcept;
bool tracked_shot(const PolicyState&, int id, int command, int tick) noexcept;
bool feedback(PolicyState&, int id, int command, int tick, bool hit, unsigned reason,
              int damage = 0, int group = 0) noexcept;
bool body_aim(const Options&, int health, int body_damage) noexcept;
const char* aa_name(AntiAim) noexcept;
const char* movement_name(Movement) noexcept;
} // namespace skeet::resolver_runtime
