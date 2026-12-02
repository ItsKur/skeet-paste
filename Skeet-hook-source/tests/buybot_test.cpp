#include "skeet/misc/buybot.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
using namespace skeet::misc;
void check(bool ok, const char* text) { if (!ok) { std::fprintf(stderr, "FAIL: %s\n", text); std::exit(1); } }
#ifdef SKEET_BUYBOT_INTEGRATION
void buybot_menu_test();
#include "skeet/misc/config.hpp"
#include "skeet/misc/rebuy_fix.hpp"
#include <cstring>
namespace {
std::string issued;
std::array<std::byte, 64> weapon;
void __thiscall execute(void*, const char* text, bool) { issued += text; }
void* __thiscall resolve(void*, std::uint32_t handle) { return handle == 1 ? weapon.data() : nullptr; }
template<class T, std::size_t N> void put(std::array<std::byte, N>& data, unsigned offset, T value) {
    std::memcpy(data.data() + offset, &value, sizeof value);
}
void adapter_test() {
    skeet::StandaloneConfigRegistries registry;
    RebuyConfig settings;
    initialize_rebuy_config(registry, settings);
    check(skeet::find_config(registry.descriptors, 0xD8E1771D) == &settings.buybot_enabled,
          "buybot enabled config registered at stable address");
    check(skeet::find_config(registry.descriptors, 0x9F5D261F) == &settings.buybot_primary &&
          skeet::find_config(registry.descriptors, 0x290243C5) == &settings.buybot_secondary &&
          skeet::find_config(registry.descriptors, 0xFBC97BFE) == &settings.buybot_utility,
          "selection configs registered for persistence");
    settings.buybot_enabled.value = 1;
    settings.buybot_primary.value = 1;
    std::array<void*, 115> engine_table{};
    engine_table[114] = reinterpret_cast<void*>(&execute);
    auto* engine_ptr = engine_table.data();
    std::array<void*, 5> entity_table{};
    entity_table[4] = reinterpret_cast<void*>(&resolve);
    auto* entity_ptr = entity_table.data();
    std::array<std::byte, 512> local{};
    put(local, 4, 3); put(local, 8, std::uint8_t(1));
    float time = 1;
    RebuyFixRuntime runtime;
    runtime.settings = &settings; runtime.enabled = &settings.enabled.value;
    runtime.engine = &engine_ptr; runtime.entity_list = &entity_ptr;
    runtime.local_player = local.data(); runtime.current_time = &time;
    runtime.offsets = {4, 8, 12, 64, 16, 20, 24, 25, 32};
    skeet::UserCommand command{};
    runtime.update(command);
    check(issued == "buy 18 18;", "actual command-owner path executes with Rebuy fix disabled");
    issued.clear(); time += .4f;
    runtime.update(command);
    check(issued == "buy 18 18;", "actual adapter retries");
    issued.clear(); time += .4f;
    put(local, 64, std::uint32_t(1)); put(weapon, 32, std::uint16_t(9));
    runtime.update(command);
    check(issued.empty(), "adapter resolves inventory handles and definition netvar");
    put(local, 64, std::uint32_t(0)); time += .4f; runtime.update(command);
    check(issued.empty(), "adapter latches inventory acknowledgement");
    runtime.buybot.reset(); runtime.offsets.life_state = 0; runtime.update(command);
    check(issued.empty(), "unresolved required netvar fails closed");
    {
        // Owner built before a match: the live local-player cell is null, then filled in.
        runtime.offsets = {4, 8, 12, 64, 16, 20, 24, 25, 32};
        runtime.buybot.reset(); put(local, 64, std::uint32_t(0));
        void* cell = nullptr;
        runtime.local_player = nullptr; runtime.local_player_cell = &cell;
        time += .4f; runtime.update(command);
        check(issued.empty(), "no local entity yet: nothing is bought");
        cell = local.data(); time += .4f; runtime.update(command);
        check(issued == "buy 18 18;", "local entity appearing after construction is picked up");
        cell = nullptr; runtime.local_player_cell = nullptr;
    }
    {
        // Holding the knife: the adapter resolves m_hActiveWeapon and the batch restores it.
        runtime.offsets = {4, 8, 12, 64, 16, 20, 24, 25, 32, 0, 300};
        runtime.buybot.forget(); put(local, 64, std::uint32_t(0));
        put(local, 300, std::uint32_t(1)); put(weapon, 32, std::uint16_t(42));
        issued.clear(); time += .4f; runtime.update(command);
        check(issued == "buy 18 18;slot3;", "a held knife keeps the hands after the batch");
        put(local, 300, std::uint32_t(0)); put(weapon, 32, std::uint16_t(0));
    }
    std::puts("PASS: x86 native adapter, engine-command ABI, inventory and config registration");
}
}
#endif
int main() {
#ifdef SKEET_BUYBOT_INTEGRATION
    adapter_test();
    buybot_menu_test();
#endif
    BuybotState bot;
    BuybotSnapshot s{};
    BuybotSelection p{true, 3, 1, BuybotUtility::helmet | BuybotUtility::fire | BuybotUtility::defuser};
    s.time = 10; s.player = 1; s.team = 3;
    check(bot.update(p, s).empty(), "wait for alive player, not just spawn event");
    s.alive = true;
    check(bot.update(p, s).empty(), "wait for buy zone");
    const auto step = [&] { s.time += .3; return bot.update(p, s); };
    s.time = 15; s.buy_allowed = true;
    // Loadout positions: SCAR-20 slot 19, Deagle 6, helmet 33, incendiary 26, defuser 35.
    const std::string batch = "buy 19 19;buy 6 6;buy 33 33;buy 26 26;buy 35 35;";
    check(bot.update(p, s) == batch, "CT: the whole wishlist in one tick, in priority order");
    s.time += .1;
    check(bot.update(p, s).empty(), "throttle retries");
    s.time += .2;
    check(bot.update(p, s) == batch, "retry whatever the inventory has not acknowledged");
    s.weapons[0] = 38; s.weapons[1] = 1; s.armor = 100; s.helmet = true;
    check(step() == "buy 26 26;buy 35 35;", "acknowledged items drop out of the batch");
    s.weapons[2] = 48; s.defuser = true;
    check(step().empty(), "inventory confirms success");
    s.weapons = {}; s.armor = 80;
    check(step().empty(), "never rebuy a thrown or dropped confirmed item");
    bot.reset(); s.weapons = {}; s.armor = 0; s.helmet = false; s.defuser = false; s.time = 25;
    s.knife_held = true;
    check(bot.update(p, s) == batch + "slot3;", "a held knife is re-selected after the batch");
    s.knife_held = false;
    bot.reset(); s.team = 2; s.time = 30;
    check(bot.update(p, s) == "buy 19 19;buy 6 6;buy 33 33;buy 26 26;",
          "T: the same loadout slots, no defuser");
    s.weapons[0] = 11; s.weapons[1] = 1;
    check(step() == "buy 33 33;buy 26 26;", "T inventory identities confirm the shared slots");
    s.armor = 100; s.helmet = true; s.weapons[2] = 46;
    check(step().empty(), "T molotov confirmed");
    s.weapons = {}; s.armor = 0; s.helmet = false;
    s.time = 50;
    check(bot.update(p, s).empty(), "bounded retry window");
    s.time = 1;
    check(!bot.update(p, s).empty(), "clock rewind rearms after map change");
    p.enabled = false; s.time += .4;
    check(bot.update(p, s).empty(), "disable cancels immediately");
    p.enabled = true; s.time += .4;
    check(!bot.update(p, s).empty(), "enable mid-life without spawn callback");
    s.alive = false; s.time += .4; bot.update(p, s);
    s.alive = true; s.time += .4;
    check(!bot.update(p, s).empty(), "respawn rearms without event");
    s.player = 2; s.time += .4;
    check(!bot.update(p, s).empty(), "new local entity rearms");
    s.team = 1; s.time += .4;
    check(bot.update(p, s).empty(), "spectator never buys");
    s.team = 3; s.time += .4; p.primary = 99; p.secondary = -1; p.utility = 0;
    check(bot.update(p, s).empty(), "invalid saved options cannot inject commands");
    bot.reset(); p.primary = 4; p.secondary = 5; p.utility = BuybotUtility::armor | BuybotUtility::helmet;
    s.armor = 0; s.helmet = false; s.weapons = {};
    check(bot.update(p, s) == "buy 15 15;buy 5 5;buy 33 33;", "rifle, shared pistol slot, helmet");
    s.weapons[0] = 60;
    check(step() == "buy 5 5;buy 33 33;", "the silenced M4 satisfies the rifle slot");
    s.weapons[1] = 63;
    check(step() == "buy 33 33;", "the CZ75 the shared slot actually gave satisfies it");
    s.armor = 100; s.helmet = true; check(step().empty(), "no duplicate armor");
    bot.reset(); p.primary = 1; p.secondary = 0; p.utility = 0; s.weapons = {}; s.weapons[0] = 9;
    check(bot.update(p, s).empty(), "keep an existing selected primary");
    bot.reset(); s.weapons = {}; s.time = 100;
    check(!bot.update(p, s).empty(), "first retry batch");
    s.buy_allowed = false; s.time = 101; check(bot.update(p, s).empty(), "stop outside buy zone");
    s.buy_allowed = true; s.time = 111; check(bot.update(p, s).empty(), "leaving zone never extends deadline");
    {
        BuybotState b;
        BuybotSelection q;
        q.enabled = true; q.primary = 1; q.secondary = 3; // AWP slot 18, P250 slot 4
        q.cancel_unavailable = true; q.remember_blocked = true;
        BuybotSnapshot t{};
        t.time = 200; t.player = 7; t.team = 3; t.alive = true; t.buy_allowed = true; t.money = 16000;
        t.weapons[1] = 36; // the P250 arrives, the AWP never does
        for (int n = 0; n < 3; ++n, t.time += .4)
            check(b.update(q, t) == "buy 18 18;", "requests the primary while affordable");
        check(b.update(q, t).empty(), "refused 3x -> the primary is dropped");
        b.reset(); t.weapons = {}; t.time = 300;
        check(b.update(q, t) == "buy 4 4;", "blocked item remembered across rounds, the rest buys");
        b.forget(); t.time = 400;
        check(b.update(q, t) == "buy 18 18;buy 4 4;", "forget() clears blocked items");
        // Pistol round: the rifle is out of reach, so after the grace period the pistol is bought.
        b.reset(); t.weapons = {}; t.time = 500; t.money = 800;
        check(b.update(q, t).empty(), "unaffordable primary holds lower priorities back");
        t.time = 502;
        check(b.update(q, t).empty(), "still waiting for funds");
        t.time = 504.5;
        check(b.update(q, t) == "buy 4 4;", "primary skipped after the grace period");
        t.money = 500; t.weapons[1] = 36; t.time = 505;
        check(b.update(q, t).empty(), "nothing else affordable");
        t.money = 5000; t.time = 506;
        check(b.update(q, t) == "buy 18 18;", "late funds go to the primary first");
        // Delayed round money: gear must not be bought around an item still out of reach.
        b.reset(); t.weapons = {}; t.time = 600; t.money = 0;
        q.utility = BuybotUtility::he | BuybotUtility::smoke;
        check(b.update(q, t).empty(), "no funds yet");
        t.time = 601; t.money = 5000;
        check(b.update(q, t) == "buy 18 18;", "the AWP leaves too little for the pistol: gear waits");
        b.reset(); t.weapons = {}; t.time = 700; t.money = 16000;
        check(b.update(q, t) == "buy 18 18;buy 4 4;buy 29 29;buy 30 30;",
              "full funds: primary, secondary and gear in one batch");
        b.reset(); t.time = 750; t.money = -1; q.utility = 0;
        check(b.update(q, t) == "buy 18 18;buy 4 4;", "unknown money skips the affordability check");
        q.cancel_unavailable = false; b.forget(); t.time = 800; t.money = 16000;
        for (int n = 0; n < 3; ++n, t.time += .4)
            check(b.update(q, t) == "buy 18 18;buy 4 4;", "cancel off keeps asking");
        check(b.update(q, t).empty(), "three refusals end the attempts for this round");
        q.primary = 14; q.secondary = 0; b.forget(); t.time = 900; t.money = 16000;
        check(b.update(q, t) == "buy 23 23;", "extended primary list");
    }
    std::puts("PASS: native buybot join/readiness/retry/inventory/lifecycle/team/option fixtures");
}
