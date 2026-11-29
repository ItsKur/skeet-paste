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
        next_ = s.time + 0.25;
        const auto has = [&](int id) {
            if (!id) return false;
            for (auto weapon : s.weapons)
                if (weapon == id) return true;
            return false;
        };
        const bool ct = s.team == 3;
        using namespace BuybotUtility;
        struct Want { std::string alias, alt; int price; bool owned, weapon; };
        std::array<Want, 10> wants{};
        const auto weapon = [&](int index, int choice, auto& table) {
            if (choice <= 0 || choice >= static_cast<int>(std::size(table))) return;
            const auto& it = table[choice];
            const auto& ids = ct ? it.ct_ids : it.t_ids;
            const char* alt = ct ? it.ct_alt : it.t_alt;
            wants[index] = {ct ? it.ct_alias : it.t_alias, alt ? alt : "", it.price,
                            has(ids[0]) || has(ids[1]) || has(ids[2]), true};
        };
        // Strict priority, top down: primary, secondary, then gear.
        weapon(0, p.primary, primaries);
        weapon(1, p.secondary, secondaries);
        if (p.utility & helmet)
            wants[2] = {"vesthelm", {}, s.armor >= 100 ? 350 : 1000, s.armor >= 100 && s.helmet, false};
        else if (p.utility & armor)
            wants[2] = {"vest", {}, 650, s.armor >= 100, false};
        if (p.utility & he) wants[3] = {"hegrenade", {}, 300, has(44), false};
        if (p.utility & fire)
            wants[4] = {ct ? "incgrenade" : "molotov", {}, ct ? 600 : 400, has(46) || has(48), false};
        if (p.utility & smoke) wants[5] = {"smokegrenade", {}, 300, has(45), false};
        if (p.utility & flash) wants[6] = {"flashbang", {}, 200, has(43), false};
        if ((p.utility & defuser) && ct) wants[7] = {"defuser", {}, 400, s.defuser, false};
        if (p.utility & taser) wants[8] = {"taser", {}, 200, has(31), false};
        if (p.utility & decoy) wants[9] = {"decoy", {}, 50, has(47), false};
        int budget = s.money;
        for (std::size_t i = 0; i < wants.size(); ++i) {
            const auto& w = wants[i];
            if (w.alias.empty() || (confirmed_ >> i & 1)) continue;
            if (w.owned) { confirmed_ |= 1u << i; continue; }
            if (w.weapon && p.cancel_unavailable && p.remember_blocked && blocked_.count(w.alias))
                continue;
            // Shared loadout slots (Five-SeveN/Tec-9/CZ75, Deagle/R8, ...): servers that do not
            // remap the alias to the equipped item refuse it, so alternate with the slot's
            // other alias. One alias per tick: never two purchases into the same slot.
            const int tries = w.alt.empty() ? 3 : 6;
            if (requests_[i] >= tries) { // refused while affordable: restricted by the server
                if (w.weapon && p.cancel_unavailable) blocked_.insert(w.alias);
                continue;
            }
            if (s.money >= 0 && budget < w.price) {
                // Not affordable (yet). Hold every lower item back while funds may still arrive.
                if (s.time - last_rise_ < 4.0) break;
                continue;
            }
            const bool use_alt = !w.alt.empty() && (requests_[i] & 1);
            ++requests_[i];
            budget -= w.price;
            return "buy " + (use_alt ? w.alt : w.alias) + ";"; // one purchase per tick keeps the order strict
        }
        return {};
    }
    // Whole-state reset (leaving the map) additionally forgets servers' refused items.
    void forget() noexcept { reset(); blocked_.clear(); }
private:
    struct Item {
        const char* t_alias; const char* ct_alias;
        int t_ids[3]; int ct_ids[3]; int price;
        const char* t_alt; const char* ct_alt; // same-slot fallback alias (null: none)
    };
    // Menu index -> item. Indices keep their meaning in saved configs; new ones are appended.
    static constexpr Item primaries[] = {
        {},
        {"awp", "awp", {9}, {9}, 4750, nullptr, nullptr},
        {"ssg08", "ssg08", {40}, {40}, 1700, nullptr, nullptr},
        {"g3sg1", "scar20", {11}, {38}, 5000, nullptr, nullptr},
        {"ak47", "m4a1", {7}, {16, 60}, 2700, nullptr, "m4a1_silencer"},
        {"sg556", "aug", {39}, {8}, 3000, nullptr, nullptr},
        {"mac10", "mp9", {17}, {34}, 1050, nullptr, nullptr},
        {"negev", "negev", {28}, {28}, 1700, nullptr, nullptr},
        {"mp7", "mp7", {33, 23}, {33, 23}, 1500, "mp5sd", "mp5sd"},
        {"ump45", "ump45", {24}, {24}, 1200, nullptr, nullptr},
        {"p90", "p90", {19}, {19}, 2350, nullptr, nullptr},
        {"galilar", "famas", {13}, {10}, 2050, nullptr, nullptr},
        {"xm1014", "xm1014", {25}, {25}, 2000, nullptr, nullptr},
        {"nova", "nova", {35}, {35}, 1050, nullptr, nullptr},
        {"m249", "m249", {14}, {14}, 5200, nullptr, nullptr},
    };
    static constexpr Item secondaries[] = {
        {},
        {"deagle", "deagle", {1, 64}, {1, 64}, 700, "revolver", "revolver"},
        {"elite", "elite", {2}, {2}, 300, nullptr, nullptr},
        {"p250", "p250", {36}, {36}, 300, nullptr, nullptr},
        {"hkp2000", "hkp2000", {32, 61, 4}, {32, 61, 4}, 200, "glock", "usp_silencer"},
        {"tec9", "fiveseven", {30, 63}, {3, 63}, 500, "cz75a", "cz75a"},
    };
    std::set<std::string> blocked_;
    std::uintptr_t player_ = 0;
    int team_ = 0;
    unsigned confirmed_ = 0;
    std::array<int, 10> requests_{};
    bool started_ = false;
    int last_money_ = -1;
    double previous_time_ = 0, next_ = 0, deadline_ = 0, last_rise_ = 0;
};
} // namespace skeet::misc
