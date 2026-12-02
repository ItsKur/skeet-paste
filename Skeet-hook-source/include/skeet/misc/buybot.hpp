#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <utility>
#include <string>

namespace skeet::misc {
// Standalone policy; the adapter supplies resolved netvars, never guessed offsets.
namespace BuybotUtility {
constexpr int armor = 1, helmet = 2, he = 4, fire = 8, smoke = 16,
              flash = 32, defuser = 64, taser = 128, decoy = 256;
}
struct BuybotSelection {
    bool enabled = false;
    int primary = 0, secondary = 0, utility = 0;
    // A weapon refused three times while affordable (restrict plugin) is dropped.
    bool cancel_unavailable = false;
    bool remember_blocked = false; // refused items are skipped until forget()
};
struct BuybotSnapshot {
    double time = 0;
    std::uintptr_t player = 0;
    int team = 0, armor = 0;
    int money = -1; // -1: netvar unresolved, affordability is not checked
    bool alive = false, buy_allowed = false, helmet = false, defuser = false;
    bool knife_held = false; // the batch re-selects the knife when it is the active weapon
    std::array<std::uint16_t, 48> weapons{};
};
class BuybotState {
public:
    // Round-level reset: refused items stay remembered until forget().
    void reset() noexcept {
        auto blocked = std::move(blocked_);
        *this = {};
        blocked_ = std::move(blocked);
    }
    std::string update(const BuybotSelection& p, const BuybotSnapshot& s) {
        if (!p.enabled || !s.player || !s.alive || (s.team != 2 && s.team != 3) ||
            !std::isfinite(s.time)) {
            reset();
            return {};
        }
        if (player_ != s.player || team_ != s.team || s.time < previous_time_)
            reset();
        player_ = s.player;
        team_ = s.team;
        previous_time_ = s.time;
        if (!s.buy_allowed)
            return {};
        if (!started_) {
            started_ = true;
            deadline_ = s.time + 10.0;
            next_ = last_rise_ = s.time;
            last_money_ = s.money;
        }
        // Servers that hand out round money late: remember when funds last grew so the
        // wishlist keeps waiting for them instead of buying around the expensive items.
        if (s.money > last_money_ && last_money_ >= 0) {
            last_rise_ = s.time;
            deadline_ = std::max(deadline_, s.time + 6.0);
        }
        last_money_ = s.money;
        if (s.time > deadline_ || s.time < next_)
            return {};
        next_ = s.time + 0.25; // retry gap only: the inventory needs a tick to acknowledge
        const auto has = [&](int id) {
            if (!id) return false;
            for (auto weapon : s.weapons)
                if (weapon == id) return true;
            return false;
        };
        const bool ct = s.team == 3;
        using namespace BuybotUtility;
        struct Want { int position, price; bool owned, weapon; };
        std::array<Want, 10> wants{};
        const auto weapon = [&](int index, int choice, auto& table) {
            if (choice <= 0 || choice >= static_cast<int>(std::size(table))) return;
            const auto& it = table[choice];
            const auto& ids = ct ? it.ct_ids : it.t_ids;
            wants[index] = {it.position, it.price, has(ids[0]) || has(ids[1]) || has(ids[2]),
                            true};
        };
        // Strict priority, top down: primary, secondary, then gear.
        weapon(0, p.primary, primaries);
        weapon(1, p.secondary, secondaries);
        if (p.utility & helmet)
            wants[2] = {33, s.armor >= 100 ? 350 : 1000, s.armor >= 100 && s.helmet, false};
        else if (p.utility & armor)
            wants[2] = {32, 650, s.armor >= 100, false};
        if (p.utility & he) wants[3] = {29, 300, has(44), false};
        if (p.utility & fire) wants[4] = {26, ct ? 600 : 400, has(46) || has(48), false};
        if (p.utility & smoke) wants[5] = {30, 300, has(45), false};
        if (p.utility & flash) wants[6] = {28, 200, has(43), false};
        if ((p.utility & defuser) && ct) wants[7] = {35, 400, s.defuser, false};
        if (p.utility & taser) wants[8] = {34, 200, has(31), false};
        if (p.utility & decoy) wants[9] = {27, 50, has(47), false};
        std::string command;
        int budget = s.money;
        for (std::size_t i = 0; i < wants.size(); ++i) {
            const auto& w = wants[i];
            if (!w.position || (confirmed_ >> i & 1)) continue;
            if (w.owned) { confirmed_ |= 1u << i; continue; }
            if (w.weapon && p.cancel_unavailable && p.remember_blocked &&
                blocked_.count(w.position))
                continue;
            if (requests_[i] >= 3) { // refused while affordable: restricted by the server
                if (w.weapon && p.cancel_unavailable) blocked_.insert(w.position);
                continue;
            }
            if (s.money >= 0 && budget < w.price) {
                // Not affordable (yet). Hold every lower item back while funds may still arrive.
                if (s.time - last_rise_ < 4.0) break;
                continue;
            }
            ++requests_[i];
            budget -= w.price;
            // Loadout position, never an alias: a slot shared by several weapons (Five-SeveN /
            // Tec-9 / CZ75, Deagle / R8, M4A4 / M4A1-S, MP7 / MP5-SD) only accepts the alias of
            // the item actually equipped in that slot, so the whole wishlist goes out by
            // position, in one batch, in priority order.
            const auto slot = std::to_string(w.position);
            command += "buy " + slot + " " + slot + ";";
        }
        // Every purchase takes the hands. Re-select the knife after the batch so holding it
        // survives the buy.
        if (!command.empty() && s.knife_held)
            command += "slot3;";
        return command;
    }
    // Whole-state reset (leaving the map) additionally forgets servers' refused items.
    void forget() noexcept { reset(); blocked_.clear(); }
private:
    // Loadout positions exactly as the game's own buy table defines them (the server.dll table
    // that pairs every buy alias with its slot): SECONDARY0..4 = 2..6, SMG0..4 = 8..12,
    // RIFLE0..5 = 14..19, HEAVY0..4 = 20..24, GRENADE0..4 = 26..30, EQUIPMENT0..4 = 32..36.
    struct Item {
        int position;
        int t_ids[3]; int ct_ids[3]; int price;
    };
    // Menu index -> item. Indices keep their meaning in saved configs; new ones are appended.
    static constexpr Item primaries[] = {
        {},
        {18, {9}, {9}, 4750},          // AWP
        {16, {40}, {40}, 1700},        // SSG 08
        {19, {11}, {38}, 5000},        // G3SG1 / SCAR-20
        {15, {7}, {16, 60}, 2700},     // AK-47 / M4A4, M4A1-S
        {17, {39}, {8}, 3000},         // SG 553 / AUG
        {8, {17}, {34}, 1050},         // MAC-10 / MP9
        {24, {28}, {28}, 1700},        // Negev
        {9, {33, 23}, {33, 23}, 1500}, // MP7 / MP5-SD
        {10, {24}, {24}, 1200},        // UMP-45
        {11, {19}, {19}, 2350},        // P90
        {14, {13}, {10}, 2050},        // Galil AR / FAMAS
        {21, {25, 29}, {25}, 2000},    // XM1014 / Sawed-Off
        {20, {35}, {35}, 1050},        // Nova
        {23, {14}, {14}, 5200},        // M249
    };
    static constexpr Item secondaries[] = {
        {},
        {6, {1, 64}, {1, 64}, 700},         // Desert Eagle / R8 Revolver
        {3, {2}, {2}, 300},                 // Dual Berettas
        {4, {36}, {36}, 300},               // P250
        {2, {32, 61, 4}, {32, 61, 4}, 200}, // P2000 / USP-S / Glock
        {5, {30, 63}, {3, 63}, 500},        // Tec-9 / Five-SeveN / CZ75-Auto
    };
    std::set<int> blocked_;
    std::uintptr_t player_ = 0;
    int team_ = 0;
    unsigned confirmed_ = 0;
    std::array<int, 10> requests_{};
    bool started_ = false;
    int last_money_ = -1;
    double previous_time_ = 0, next_ = 0, deadline_ = 0, last_rise_ = 0;
};
} // namespace skeet::misc
