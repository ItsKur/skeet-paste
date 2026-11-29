#include "skeet/anti_aim/extra_settings.hpp"

namespace skeet::anti_aim {

void initialize_anti_aim_extra_settings(ConfigRegistries& registries,
                                        AntiAimExtraSettings& settings) noexcept {
    auto& registry = registries.descriptors;

    // Anti-aimbot angles general extras.
    initialize_integer_config(registry, settings.condition, 0x9A000001u, 0);
    const auto bytes = [&](BooleanArrayConfig& item, std::uint32_t hash) {
        item.hash = hash;
        item.serialized_size = 9;
        item.type = ConfigType::integer_array;
        item.value.fill(0);
        append_config_link(registry, item);
    };
    bytes(settings.override_global, 0x9A020001u);
    for (std::uint32_t i = 0; i < settings.builder_values.size(); ++i)
        initialize_integer_array_config(registry, settings.builder_values[i], 0x9A020010u + i, 0);
    for (std::uint32_t i = 0; i < settings.builder_flags.size(); ++i)
        bytes(settings.builder_flags[i], 0x9A020020u + i);
    for (std::uint32_t i = 0; i < settings.builder_yaw_offsets.size(); ++i)
        initialize_integer_array_config(registry, settings.builder_yaw_offsets[i],
                                        0x9A020030u + i, i == 1 ? -12 : i == 3 ? 80 : 0);
    for (std::uint32_t i = 0; i < settings.builder_body_offsets.size(); ++i)
        initialize_integer_array_config(registry, settings.builder_body_offsets[i], 0x9A020040u + i, 0);
    initialize_hotkey_config(registries, settings.inverter_key, 0x9A000003u, 0x1Bu,
                             HotkeyMode::toggle);
    initialize_hotkey_config(registries, settings.manual_left_key, 0x9A000004u, 0x1Bu,
                             HotkeyMode::hold);
    initialize_hotkey_config(registries, settings.manual_right_key, 0x9A000005u, 0x1Bu,
                             HotkeyMode::hold);
    initialize_hotkey_config(registries, settings.manual_back_key, 0x9A000006u, 0x1Bu,
                             HotkeyMode::hold);
    initialize_hotkey_config(registries, settings.manual_forward_key, 0x9A000007u, 0x1Bu,
                             HotkeyMode::hold);
    initialize_hotkey_config(registries, settings.manual_reset_key, 0x9A000008u, 0x1Bu,
                             HotkeyMode::hold);
    initialize_integer_config(registry, settings.safe_head, 0x9A000009u, 0);
    initialize_boolean_config(registry, settings.anti_backstab, 0x9A00000Au);
    initialize_boolean_config(registry, settings.on_use_aa, 0x9A00000Bu);
    initialize_boolean_config(registry, settings.static_manual_yaw, 0x9A000013u);
    initialize_hotkey_config(registries, settings.edge_yaw_key, 0x9A000014u, 0x1Bu,
                             HotkeyMode::always);
    initialize_boolean_config(registry, settings.warmup_aa, 0x9A000015u);

    initialize_integer_config(registry, settings.jitter_ways, 0x9A00000Cu, 3);
    settings.builder_values[8].value.fill(3);

    // Other: Defensive snap + LC breaker.
    initialize_boolean_config(registry, settings.defensive_snap, 0x9A01000Du);
    initialize_hotkey_config(registries, settings.defensive_snap_key, 0x9A01000Eu, 0x1Bu,
                             HotkeyMode::always);
    initialize_integer_config(registry, settings.lc_breaker, 0x9A01000Fu, 0);
    initialize_boolean_config(registry, settings.defensive_ping_safe, 0x9A010010u);
    initialize_boolean_config(registry, settings.defensive_on_shot, 0x9A010011u);
    initialize_integer_config(registry, settings.defensive_triggers, 0x9A010019u, 0);
    // Other: LBY breaker.
    initialize_boolean_config(registry, settings.lby_breaker, 0x9A010012u);
    initialize_hotkey_config(registries, settings.lby_breaker_key, 0x9A010013u, 0x1Bu,
                             HotkeyMode::always);
    initialize_hotkey_config(registries, settings.lby_inverter_key, 0x9A010014u, 0x1Bu,
                             HotkeyMode::toggle);
    initialize_integer_config(registry, settings.lby_desync, 0x9A010015u, 63);
    initialize_hotkey_config(registries, settings.lby_roll_key, 0x9A010016u, 0x1Bu,
                             HotkeyMode::toggle);
    initialize_hotkey_config(registries, settings.lby_roll_inverter_key, 0x9A010017u, 0x1Bu,
                             HotkeyMode::toggle);
    initialize_integer_config(registry, settings.lby_roll, 0x9A010018u, 0);
    constexpr std::int32_t defensive_defaults[] = {0, 0, -45, -45, 0, 180};
    for (std::uint32_t i = 0; i < settings.defensive_values.size(); ++i)
        initialize_integer_array_config(registry, settings.defensive_values[i], 0x9A020050u + i,
                                        defensive_defaults[i]);
    settings.defensive_values[0].value[0] = 1; // Global defaults to Off
    for (std::uint32_t i = 0; i < settings.builder_extra_flags.size(); ++i)
        bytes(settings.builder_extra_flags[i], 0x9A020080u + i);
    for (std::uint32_t i = 0; i < settings.builder_way_values.size(); ++i)
        initialize_integer_array_config(registry, settings.builder_way_values[i], 0x9A020090u + i, 0);
    for (std::uint32_t i = 0; i < settings.builder_extra_values.size(); ++i)
        initialize_integer_array_config(registry, settings.builder_extra_values[i], 0x9A0200A0u + i,
                                        i == 5 ? 1 : 0);
}

} // namespace skeet::anti_aim
