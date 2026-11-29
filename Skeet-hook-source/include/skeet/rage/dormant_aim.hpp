#pragma once
#include <array>
#include <cstdint>
#include <optional>

// Native (non-skeet) dormant aimbot. Skeet's own targeting rejects dormant
// players outright; this module is consulted only when the stock pipeline found
// no live candidate on a tick where the weapon can fire.
namespace skeet {
namespace events {
struct EventRegistry;
}
namespace misc {
class NormalLog;
}
} // namespace skeet

namespace skeet::rage {
struct ScanContext;
struct TargetBindings;

inline constexpr std::uint32_t dormant_aimbot_hash = 0x9A030001u;
inline constexpr std::uint32_t dormant_aimbot_key_hash = 0x9A030002u;
inline constexpr std::uint32_t dormant_logs_hash = 0x9A030006u;
inline constexpr std::uint32_t dormant_indicator_hash = 0x9A030007u;

enum class DormantHitbox : std::uint8_t { head, chest, stomach, legs };

// Position tracking. ESP sound/radar consumers feed it while tracking is on,
// even when Player ESP > Dormant is off. A sample's accuracy starts at 1 and
// decays at the dormant ESP fade rate (0.25/s) until refreshed.
void set_dormant_tracking(bool enabled) noexcept;
bool dormant_tracking() noexcept;
void record_dormant_position(std::int32_t index, const std::array<float, 3>& origin) noexcept;
void clear_dormant_positions() noexcept;

struct DormantShot {
    std::int32_t index = 0;
    std::array<float, 3> point{};
    std::int32_t damage = 0;
    DormantHitbox hitbox = DormantHitbox::stomach;
    std::uint8_t side = 0; // 0 middle, 1 left, 2 right
    float accuracy = 0.0f; // 0..1
};
struct DormantAimRequest {
    const ScanContext& scanner;
    void* weapon;
    std::uint8_t* trace_flag;
};
// Once per command tick (the Lua's target cycling): refreshes live samples,
// rebuilds the list of dormant enemies and advances the cycling index. Returns the
// entity index being examined this tick, 0 when the cycled slot is empty.
std::int32_t update_dormant_targets(const ScanContext& scanner, std::int32_t tick) noexcept;
// True while the round start freeze (+1 s) is running (round_prestart).
bool dormant_round_blocked() noexcept;
// Evaluates the cycled target: the first of its hitbox points (Legs, Head, Chest,
// Stomach, each Middle/Left/Right) that deals more than the fixed minimum damage
// through walls and is not visible.
std::optional<DormantShot> find_dormant_shot(const DormantAimRequest&, std::int32_t target);

// Render-side state (ESP "DA" flag and the feature indicator). Both expire
// shortly after the command thread stops refreshing them.
void set_dormant_aim_target(std::int32_t index) noexcept; // 0 = none
bool dormant_aim_targeting(std::int32_t index) noexcept;
enum class DormantIndicator { idle, targeting, no_targets };
// Lua paint callback: red with no dormant enemies, green while aiming, else white.
DormantIndicator dormant_indicator_state() noexcept;
const char* dormant_side_name(std::uint8_t side) noexcept;
const char* dormant_hitbox_name(DormantHitbox hitbox) noexcept;

// Shot logs. note_dormant_shot is called on the tick the attack is issued;
// poll_dormant_shot_log resolves a miss once weapon_fire saw no player_hurt.
void note_dormant_shot(const DormantShot&, bool log) noexcept;
void poll_dormant_shot_log() noexcept;

// player_hurt / weapon_fire / round_start listeners for logs and sample reset.
class DormantAimEvents {
public:
    DormantAimEvents(events::EventRegistry&, misc::NormalLog&, void* const& cvar);
    ~DormantAimEvents();
    DormantAimEvents(const DormantAimEvents&) = delete;
    DormantAimEvents& operator=(const DormantAimEvents&) = delete;

private:
    events::EventRegistry& registry_;
};
} // namespace skeet::rage
