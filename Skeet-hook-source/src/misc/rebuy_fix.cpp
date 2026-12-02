#include "skeet/misc/rebuy_fix.hpp"
#include "skeet/engine/interface_call.hpp"
#include "skeet/events/engine_event.hpp"
#include "skeet/misc/config.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#pragma STDC FENV_ACCESS ON

namespace skeet::misc {
namespace {
template <class T> T field(const void* object, std::uint32_t offset) {
    T output;
    std::memcpy(&output, static_cast<const std::byte*>(object) + offset, sizeof output);
    return output;
}
std::uint32_t cvar_integer(void* variable) {
    for (;;) {
        auto* parent = field<void*>(variable, 0x1C);
        if (variable == parent)
            break;
        variable = parent;
    }
    return field<std::uint32_t>(variable, 0x30) ^
           static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(variable));
}
constexpr std::uint32_t spawn_hash = 0xC90B4171, purchase_hash = 0xD6CAA6ED;
// Same definition set as the anti-aim defensive check: bare knives, both default knives and
// the econ knife range.
bool knife_definition(std::uint16_t id) noexcept {
    return id == 41 || id == 42 || id == 59 || id == 74 || id == 75 || id == 76 || id == 78 ||
           (id >= 500 && id <= 525);
}
}

bool RebuyFixRuntime::local_event(events::GameEventReader& event) {
    events::FieldValue user;
    if (event.read(0x8361150E, events::FieldType::integer, user) || user.integer == 0xFFFFFFFF)
        return false;
    const auto index = engine::invoke<std::int32_t>(engine, 9, user.integer);
    return index == engine::invoke<std::int32_t>(engine, 12);
}
void RebuyFixRuntime::player_spawn(events::GameEventReader& event) {
    if (!local_event(event))
        return;
    buybot.reset();
    if (!*enabled)
        return;
    blocked = false;
}
void RebuyFixRuntime::item_purchase(events::GameEventReader& event) {
    if (local_player_cell)
        local_player = *local_player_cell;
    item_purchase(event, local_player);
}
void RebuyFixRuntime::item_purchase(events::GameEventReader& event, void* local) {
    if (!*enabled || !local_event(event))
        return;
    if (!(std::fabs(last_buy_time - *current_time) > 0.25f))
        return;
    inventory.clear();
    for (std::uint32_t offset = 0; offset != 0xC0; offset += 4) {
        const auto handle = field<std::uint32_t>(local, offsets.inventory + offset);
        if (handle == 0xFFFFFFFF)
            continue;
        auto* weapon = engine::invoke<void*>(entity_list, 4, handle);
        if (!weapon)
            continue;
        auto* data = engine::invoke<void*>(weapon, 461);
        const auto identifier = field<std::int32_t>(data, 0xA8);
        if (identifier > 0)
            inventory.push_back(identifier);
    }
    if (field<std::int32_t>(local, offsets.armor) > 0)
        inventory.push_back(field<std::uint8_t>(local, offsets.helmet) ? 33 : 32);
}
void RebuyFixRuntime::update(const UserCommand& command) {
    if (local_player_cell)
        local_player = *local_player_cell;
    update_buybot();
    const auto process = [&] {
        if (!*enabled)
            return;
        const auto anywhere = cvar_integer(buy_anywhere_cvar);
        if (anywhere != 1 && anywhere != field<std::uint32_t>(local_player, offsets.team) &&
            !field<std::uint8_t>(local_player, offsets.buy_zone))
            return;
        if (blocked || !field<std::uint8_t>(local_player, offsets.field_f7df3858 + 4))
            return;
        if (!(command.buttons & 0x2000) || (previous_buttons & 0x2000))
            return;
        last_buy_time = static_cast<float>(*time_4347a500 + *time_4347b118) + *current_time;
        // The native loop snapshots its end pointer. Engine calls do not extend
        // this inventory; item_purchase is time-gated during the command batch.
        const auto count = inventory.size();
        for (std::size_t index = 0; index != count; ++index) {
            const auto identifier = inventory[index];
            if (static_cast<std::uint32_t>(identifier) - 8 < 18) {
                if (engine::invoke<void*>(local_player, 264, 0))
                    continue;
            } else if (identifier == 2)
                continue;
            char text[32];
            std::snprintf(text, sizeof text, "buy %d %d", identifier, identifier);
            engine::invoke<void>(engine, 6, text, true);
        }
        engine::invoke<void>(engine, 114, "buymenu 0", true);
    };
    process();
    previous_buttons = command.buttons;
}
void RebuyFixRuntime::round_listener(void* owner, events::GameEventReader&,
                                    events::EventPlayerIndices&) {
    static_cast<RebuyFixRuntime*>(owner)->buybot.reset();
}
void RebuyFixRuntime::update_buybot() {
    if (!settings || !settings->buybot_enabled.value || !local_player || !current_time ||
        !offsets.life_state || !offsets.team || !offsets.buy_zone || !offsets.inventory ||
        !offsets.item_definition || !offsets.armor || !offsets.helmet || !offsets.defuser) {
        buybot.reset();
        return;
    }
    BuybotSnapshot snapshot;
    snapshot.time = *current_time;
    snapshot.player = reinterpret_cast<std::uintptr_t>(local_player);
    snapshot.team = field<int>(local_player, offsets.team);
    snapshot.alive = field<std::uint8_t>(local_player, offsets.life_state) == 0;
    const auto anywhere = buy_anywhere_cvar ? cvar_integer(buy_anywhere_cvar) : 0;
    snapshot.buy_allowed = anywhere == 1 || anywhere == static_cast<unsigned>(snapshot.team) ||
                              field<std::uint8_t>(local_player, offsets.buy_zone);
    if (snapshot.alive && snapshot.buy_allowed && (snapshot.team == 2 || snapshot.team == 3)) {
        if (offsets.money)
            snapshot.money = field<int>(local_player, offsets.money);
        snapshot.armor = field<int>(local_player, offsets.armor);
        snapshot.helmet = field<std::uint8_t>(local_player, offsets.helmet) != 0;
        snapshot.defuser = field<std::uint8_t>(local_player, offsets.defuser) != 0;
        if (offsets.active_weapon) {
            const auto handle = field<std::uint32_t>(local_player, offsets.active_weapon);
            if (handle && handle != 0xFFFFFFFFu)
                if (auto* held = engine::invoke<void*>(entity_list, 4, handle))
                    snapshot.knife_held =
                        knife_definition(field<std::uint16_t>(held, offsets.item_definition));
        }
        for (std::size_t i = 0; i < snapshot.weapons.size(); ++i) {
            const auto handle = field<std::uint32_t>(local_player, offsets.inventory + i * 4);
            if (!handle || handle == 0xFFFFFFFFu)
                continue;
            if (auto* weapon = engine::invoke<void*>(entity_list, 4, handle))
                snapshot.weapons[i] = field<std::uint16_t>(weapon, offsets.item_definition);
        }
    }
    BuybotSelection selection;
    selection.enabled = true;
    selection.primary = settings->buybot_primary.value;
    selection.secondary = settings->buybot_secondary.value;
    selection.utility = settings->buybot_utility.value;
    selection.cancel_unavailable = settings->buybot_cancel_unavailable.value != 0;
    selection.remember_blocked = settings->buybot_remember_blocked.value != 0;
    const auto command = buybot.update(selection, snapshot);
    if (!command.empty())
        engine::invoke<void>(engine, 114, command.c_str(), true);
}
void RebuyFixRuntime::spawn_listener(void* owner, events::GameEventReader& event,
                                     events::EventPlayerIndices&) {
    static_cast<RebuyFixRuntime*>(owner)->player_spawn(event);
}
void RebuyFixRuntime::purchase_listener(void* owner, events::GameEventReader& event,
                                        events::EventPlayerIndices& players) {
    //The production EventMaster supplies EngineEventPlayers around the local
    //entity captured once after its pre-event observers, as in native EDX.
    const auto local = static_cast<events::EngineEventPlayers&>(players).local_entity();
    static_cast<RebuyFixRuntime*>(owner)->item_purchase(event, local);
}
void RebuyFixRuntime::bind_spawn(events::EventRegistry& registry, bool connected) {
    registry.add({spawn_hash, this, spawn_listener}, connected);
}
void RebuyFixRuntime::bind_spawn(events::EventRegistry& registry) {
    registry.add({spawn_hash, this, spawn_listener});
}
void RebuyFixRuntime::sync_purchase_subscription(events::EventRegistry& registry, bool connected) {
    const auto value = *enabled;
    if (value == purchase_subscription)
        return;
    purchase_subscription = value;
    const events::EventListener listener{purchase_hash, this, purchase_listener};
    if (value)
        registry.add(listener, connected);
    else
        registry.remove(listener, connected);
}
void RebuyFixRuntime::sync_purchase_subscription(events::EventRegistry& registry) {
    const auto value = *enabled;
    if (value == purchase_subscription)
        return;
    purchase_subscription = value;
    const events::EventListener listener{purchase_hash, this, purchase_listener};
    if (value)
        registry.add(listener);
    else
        registry.remove(listener);
}
void RebuyFixRuntime::disable_purchase_subscription(events::EventRegistry& registry) {
    if (!purchase_subscription)
        return;
    purchase_subscription = 0;
    registry.remove({purchase_hash, this, purchase_listener});
}
void RebuyFixRuntime::unbind_events(events::EventRegistry& registry, bool connected) {
    registry.remove({spawn_hash, this, spawn_listener}, connected);
    registry.remove({purchase_hash, this, purchase_listener}, connected);
    purchase_subscription = 0;
}
} // namespace skeet::misc
