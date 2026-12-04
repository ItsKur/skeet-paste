#include "skeet/anti_aim/config.hpp"
#include "skeet/config_storage/storage.hpp"
#include "skeet/menu/anti_aim_extra_menu.hpp"
#include "skeet/menu/anti_aim_menu.hpp"
#include "skeet/network/packet_control.hpp"
#include <array>
#include <cassert>

int main() {
    using namespace skeet;
    using namespace skeet::ui;

    StandaloneConfigRegistries registry;
    anti_aim::GlobalConfig global;
    anti_aim::Config config;
    anti_aim::register_global_config(registry, global);
    anti_aim::initialize_config(registry, config);

    MenuInput input;
    Tab tab;
    tab.menu_input = &input;
    WidgetIdentities identities;
    AntiAimMenu menu(tab, registry, identities);

    constexpr std::array stock_hashes{
        0x96C0EF29u, 0x6D5F1172u, 0x01DE265Eu, 0x1D43759Bu, 0xF2D408F3u,
        0xFE49974Du, 0x177D7470u, 0xDCA4B692u, 0x4D6D88C6u, 0x8DFD54BDu,
        0x2716923Fu, 0x8C526C4Fu, 0x86C04DC4u, 0x697E8050u, 0xA1DFC38Du,
    };
    assert(menu.controls().size() == stock_hashes.size());
    for (std::size_t i = 0; i < stock_hashes.size(); ++i)
        assert(menu.controls()[i].config_hash == stock_hashes[i]);

    auto& yaw = *static_cast<ComboBox*>(menu.find(0xF2D408F3u));
    auto& yaw_offset = *static_cast<Slider*>(menu.find(0xFE49974Du));
    auto& jitter = *static_cast<ComboBox*>(menu.find(0x177D7470u));
    assert(jitter.options.size() == 5);

    // Lua ui.set uses these same widget setters.
    yaw.set_value(1);
    yaw_offset.set_value(31);
    yaw.set_value(5);
    yaw_offset.set_value(44);
    jitter.set_value(2);
    assert(global.yaw.value == 5 && config.yaw_jitter.value == 2);
    assert(config.yaw_offsets.value[1] == 31 && config.yaw_offsets.value[5] == 44);

    // An old config can still contain a removed native setting.
    IntegerConfig legacy_condition;
    initialize_integer_config(registry.descriptors, legacy_condition, 0x9A000001u, 3);
    ConfigBytes bytes;
    assert(serialize_config_registry(registry.descriptors, bytes));

    StandaloneConfigRegistries loaded;
    anti_aim::GlobalConfig loaded_global;
    anti_aim::Config loaded_config;
    anti_aim::register_global_config(loaded, loaded_global);
    anti_aim::initialize_config(loaded, loaded_config);
    deserialize_config_registry(loaded.descriptors, bytes, false);
    assert(loaded_global.yaw.value == 5 && loaded_config.yaw_jitter.value == 2);
    assert(loaded_config.yaw_offsets.value[1] == 31 && loaded_config.yaw_offsets.value[5] == 44);

    anti_aim::FakeLagSettings lag;
    anti_aim::initialize_fake_lag_settings(registry, lag);
    FakeLagMenu lag_menu(tab, registry, identities);
    auto* air_lag = static_cast<Checkbox*>(lag_menu.find(anti_aim::air_lag_config_hash));
    assert(air_lag && lag.air_lag.value == 0);
    air_lag->set_value(true);
    assert(lag.air_lag.value == 1);

    const InputBitmap input_keys{};
    network::FakeLagActivation activation{lag.enabled.value, lag.hotkey.value.binding, input_keys};
    assert(!network::fake_lag_active(activation));
    activation.air_lag_active = true;
    assert(network::fake_lag_active(activation));
    activation.air_lag_active = false;
    lag.enabled.value = 1;
    assert(network::fake_lag_active(activation));

    const std::int32_t zero = 0;
    network::FakeLagState state{zero, zero, zero};
    network::PacketFrame frame{};
    frame.limit = 3;
    frame.choked = 2;
    std::uint8_t send = 1;
    network::apply_fake_lag_send_gate(state, frame, 0, send);
    assert(send == 1);
    network::apply_fake_lag_send_gate(state, frame, 0x200U, send, true);
    assert(send == 1);
    network::apply_fake_lag_send_gate(state, frame, 0, send, true);
    assert(send == 0);
    send = 1;
    frame.choked = frame.limit;
    network::apply_fake_lag_send_gate(state, frame, 0, send, true);
    assert(send == 1);

    anti_aim::FakeLagSettings loaded_lag;
    anti_aim::initialize_fake_lag_settings(loaded, loaded_lag);
    deserialize_config_registry(loaded.descriptors, bytes, false);
    assert(loaded_lag.air_lag.value == 0);
    assert(serialize_config_registry(registry.descriptors, bytes));
    deserialize_config_registry(loaded.descriptors, bytes, false);
    assert(loaded_lag.air_lag.value == 1);

    assert(loaded_global.defensive_flick.value == 0);
    anti_aim::OtherGlobalSettings other;
    anti_aim::initialize_other_global_settings(registry, other);
    BooleanConfig slow_motion{}, on_shot{}, fake_peek{};
    HotkeyConfig on_shot_key{}, fake_peek_key{};
    initialize_boolean_config(registry.descriptors, slow_motion, 0x4DF394FFu);
    initialize_boolean_config(registry.descriptors, on_shot, 0xB2467427u);
    initialize_boolean_config(registry.descriptors, fake_peek, 0x8494FC0Du);
    initialize_hotkey_config(registry, on_shot_key, 0x8F4F3C91u, 0x1Bu, HotkeyMode::hold);
    initialize_hotkey_config(registry, fake_peek_key, 0xAE772257u, 0x1Bu, HotkeyMode::hold);
    AntiAimOtherMenu other_menu(tab, registry, identities);
    auto* flick = static_cast<Checkbox*>(other_menu.find(anti_aim::defensive_flick_config_hash));
    assert(flick && global.defensive_flick.value == 0);
    flick->set_value(true);
    assert(global.defensive_flick.value == 1);
    assert(serialize_config_registry(registry.descriptors, bytes));
    deserialize_config_registry(loaded.descriptors, bytes, false);
    assert(loaded_global.defensive_flick.value == 1);
}
