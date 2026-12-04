#include "skeet/config_storage/settings_owner.hpp"
#include "skeet/config_storage/settings_persistence.hpp"
#include "skeet/input/runtime.hpp"
#include "skeet/menu/root_menu.hpp"
#include "skeet/menu/startup_registry.hpp"
#include <array>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <vector>
using namespace skeet;

namespace {
int failures = 0;
void check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct CapturingBackend final : SettingsPersistenceBackend {
    ConfigBytes written;
    int writes = 0;
    void enumerate_loaded_modules(ModuleVisitor, void*) override {}
    void write_registry_value(std::uint32_t, std::u16string_view, std::u16string_view,
                              std::uint32_t, std::span<const std::byte> data) override {
        written.assign(data.begin(), data.end());
        ++writes;
    }
};

struct NativeOwner {
    StandaloneConfigRegistries registries;
    alignas(8) std::array<std::byte, settings_owner_size> bytes{};
    std::unique_ptr<SettingsPersistenceState> state;
    NativeOwner() {
        construct_settings_owner(bytes.data(), registries);
        state = std::make_unique<SettingsPersistenceState>(bytes.data(), bytes.size());
    }
};

ConfigBytes save(const SettingsPersistenceInputs& inputs) {
    NativeOwner owner;
    CapturingBackend backend;
    SettingsPersistence persistence(backend, *owner.state, u"settings", [&] { return inputs; });
    check(persistence.persist(), "persist writes a snapshot");
    check(backend.writes == 1, "persist performs exactly one registry write");
    return backend.written;
}

constexpr std::uint32_t default_key = 0x2E;
constexpr std::uint32_t saved_key = 0x78;

SettingsPersistenceInputs saved_inputs() {
    SettingsPersistenceInputs inputs;
    inputs.global_value = 0x11223344;
    inputs.menu_key = saved_key << 2;
    inputs.menu_mode = HotkeyMode::toggle;
    inputs.input_mode = 0;
    inputs.dpi_scale = 1;
    inputs.menu_width = 760;
    inputs.menu_height = 540;
    for (std::size_t i = 0; i < inputs.menu_control_values.size(); ++i)
        inputs.menu_control_values[i] = std::int32_t(0x01020300 + i);
    return inputs;
}

void key_mode_and_size_round_trip() {
    const auto stream = save(saved_inputs());
    NativeOwner next;
    RegisteredHotkey live{};
    input::initialize_menu_hotkey(next.registries, live);
    check((live.binding.packed >> 2) == default_key && live.binding.mode == HotkeyMode::hold,
          "native default menu key is 0x2E in hold mode");

    const auto records = ui::restore_startup_settings_records(*next.state, stream);
    for (std::size_t index : {0, 1, 2, 3, 4, 5, 6, 8, 9})
        check(records[index], "settings record is present after the round trip");

    apply_restored_menu_binding(live, next.state->menu_binding);
    std::printf("restored key=0x%X mode=%u (saved key=0x%X mode=%u)\n", live.binding.packed >> 2,
                unsigned(live.binding.mode), saved_key, unsigned(HotkeyMode::toggle));
    check((live.binding.packed >> 2) == saved_key, "restored menu key equals the saved key");
    check(live.binding.mode == HotkeyMode::toggle, "restored menu mode equals the saved mode");

    check(next.state->menu_width == 760 && next.state->menu_height == 540,
          "existing dedicated size records round trip");

    const auto& controls = next.state->menu_controls;
    check(controls[0] == 9, "menu_controls[0] keeps its marker");
    for (std::size_t i = 0; i < 15; ++i)
        check(controls[i + 1] == std::int32_t(0x01020300 + i), "layout slots 1..15 round trip");
    check(controls[19] == std::int32_t(0x01020300 + 15), "layout slot 19 round trips");
    check(controls[20] == std::int32_t(0x01020300 + 16), "layout slot 20 round trips");
    check(controls[16] == 0, "layout slot 16 keeps its previous contents");
}

void runtime_bits_stay_with_the_live_node() {
    NativeOwner next;
    RegisteredHotkey live{};
    input::initialize_menu_hotkey(next.registries, live);
    live.binding.packed |= 2u;
    HotkeyBinding saved{(saved_key << 2) | 1u, HotkeyMode::inverse_hold};
    apply_restored_menu_binding(live, saved);
    check((live.binding.packed & 3u) == 2u, "live packed bits 0..1 are not replaced by saved bits");
    check((live.binding.packed >> 2) == saved_key, "key bits come from the saved binding");
    check(live.binding.mode == HotkeyMode::inverse_hold, "mode comes from the saved binding");
}

void category_layout_round_trip() {
    ui::RootMenuLayoutTargets targets;
    std::array<ui::Category, 17> categories;
    std::array<std::int32_t, 21> layout{};
    std::array<std::uint32_t, 2> player_defaults{};
    for (std::size_t i = 0; i < categories.size(); ++i) {
        targets.categories[i] = &categories[i];
        categories[i].column = std::int8_t(i);
        categories[i].column_span = 6;
        categories[i].row = 2;
        categories[i].row_span = 10;
    }
    ui::capture_menu_layout(targets, layout, false, player_defaults);
    auto inputs = saved_inputs();
    for (std::size_t i = 0; i < 15; ++i)
        inputs.menu_control_values[i] = layout[i + 1];
    inputs.menu_control_values[15] = layout[19];
    inputs.menu_control_values[16] = layout[20];

    std::array<ui::Category, 17> restored;
    for (std::size_t i = 0; i < restored.size(); ++i)
        targets.categories[i] = &restored[i];
    NativeOwner next;
    const auto records = ui::restore_startup_settings_records(*next.state, save(inputs));
    check(records[8], "the category layout record is restored");
    ui::restore_menu_layout(targets, next.state->menu_controls);
    for (std::size_t i = 0; i < restored.size(); ++i) {
        const auto& category = restored[i];
        check(category.column == std::int8_t(i) && category.column_span == 6 &&
                  category.row == 2 && category.row_span == 10,
              "each category restores its own grid position and size");
    }
}

void corrupt_mode_is_ignored() {
    NativeOwner next;
    RegisteredHotkey live{};
    input::initialize_menu_hotkey(next.registries, live);
    HotkeyBinding saved{saved_key << 2, HotkeyMode(77)};
    apply_restored_menu_binding(live, saved);
    check(live.binding.mode == HotkeyMode::hold, "an out-of-range saved mode keeps the live mode");
    check((live.binding.packed >> 2) == saved_key, "the key still restores beside a corrupt mode");
}

} // namespace

int main() {
    try {
        key_mode_and_size_round_trip();
        category_layout_round_trip();
        runtime_bits_stay_with_the_live_node();
        corrupt_mode_is_ignored();
    } catch (const std::exception& error) {
        std::printf("FAIL: exception: %s\n", error.what());
        return 2;
    }
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("Menu persistence tests passed");
    return 0;
}
