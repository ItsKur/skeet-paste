#include "skeet/menu/misc_menu.hpp"
#include "skeet/misc/runtime.hpp"
#include "skeet/misc/config.hpp"
#include "skeet/misc/restriction_tests.hpp"
#include "skeet/rage/resolver_diagnostics.hpp"
#include <cstdio>
#include <cstdlib>
using namespace skeet;
using namespace skeet::ui;
static void require(bool value, const char* message) {
    if (!value) { std::printf("FAIL: %s\n", message); std::exit(1); }
}
void buybot_menu_test() {
    StandaloneConfigRegistries registry;
    misc::RebuyConfig settings;
    misc::initialize_rebuy_config(registry, settings);
    misc::RestrictionTestConfig restriction_tests;
    misc::initialize_restriction_test_config(registry, restriction_tests);
    std::array<BooleanConfig, 32> booleans{};
    std::array<IntegerConfig, 32> integers{};
    std::array<HotkeyConfig, 32> hotkeys{};
    unsigned b = 0, i = 0, k = 0;
    initialize_integer_config(registry.descriptors, integers[i++], 0xFC225A4F, 0);
    initialize_integer_config(registry.descriptors, integers[i++], 0xCA80F9ED, 0);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x7A5909EE);
    initialize_integer_config(registry.descriptors, integers[i++], 0xA7C81D9B, 0);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x2E314CE2);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x3D5DE026);
    initialize_integer_config(registry.descriptors, integers[i++], 0x3952AAA6, 0);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x0D634908);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x30E0CFE7);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0xD351D519);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x141F80B7);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x9F6C4676);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x5086BCF5);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x0CE14F5A);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x969EEF1F);
    initialize_hotkey_config(registry, hotkeys[k++], 0xDB791DB8, 0, HotkeyMode::hold);
    initialize_integer_config(registry.descriptors, integers[i++], 0x510F682D, 0);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x37A61386);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x916F47DA);
    initialize_hotkey_config(registry, hotkeys[k++], 0x3C4135FF, 0, HotkeyMode::hold);
    initialize_integer_config(registry.descriptors, integers[i++], 0xC5290E81, 0);
    initialize_hotkey_config(registry, hotkeys[k++], 0x77D31850, 0, HotkeyMode::hold);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x245CEDB5);
    initialize_hotkey_config(registry, hotkeys[k++], 0x473CC2DE, 0, HotkeyMode::hold);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x177AB88C);
    initialize_boolean_config(registry.descriptors, booleans[b++], 0x52EADF91);
    misc::RuntimeInterfaces interfaces;
    engine::VtableHookMetadata metadata{};
    misc::AutoAcceptPatchState patch{metadata};
    client::ChannelHookState channel{};
    misc::Runtime runtime(interfaces, patch, channel);
    Tab tab;
    WidgetIdentities identities;
    std::uint8_t tablet = 0;
    MiscellaneousMenu menu(tab, registry, identities, runtime, tablet, false);
    auto* probe = dynamic_cast<ComboBox*>(menu.find(misc::restriction_test_hash));
    require(probe && probe->value == reinterpret_cast<std::uint32_t*>(&restriction_tests.mode.value),
            "restriction selector binds the persisted runtime setting");
    require(restriction_tests.mode.value == 0, "restriction probes default off");
    require(!menu.category().elements.empty() && menu.category().elements.front() == probe,
            "restriction selector is first in Miscellaneous");
    require(probe->options.size() == 5, "all four probes and Off are selectable");
    probe->set_value(4);
    require(restriction_tests.mode.value == 4, "menu selection reaches the live probe setting");
    restriction_tests.mode.value = 2;
    probe->config_loaded();
    require(probe->selected_item == 2, "config reload restores selected probe");
    auto* toggle = dynamic_cast<Checkbox*>(menu.find(0xD8E1771D));
    auto* primary = dynamic_cast<ComboBox*>(menu.find(0x9F5D261F));
    auto* secondary = dynamic_cast<ComboBox*>(menu.find(0x290243C5));
    auto* utility = dynamic_cast<MultiSelect*>(menu.find(0xFBC97BFE));
    require(toggle && primary && secondary && utility, "all native buybot controls exist");
    require(toggle->value == &settings.buybot_enabled.value, "toggle binds persisted setting");
    require(!primary->visible && !secondary->visible && !utility->visible, "disabled options hidden");
    toggle->set_value(true);
    require(primary->visible && secondary->visible && utility->visible, "all three dependencies appear");
    toggle->set_value(false);
    require(!primary->visible && !secondary->visible && !utility->visible, "all dependencies hide");
    settings.buybot_enabled.value = 1;
    tab.config_loaded();
    require(primary->visible && secondary->visible && utility->visible, "config load restores visibility");
    std::puts("PASS: actual Misc buybot controls, setting binding and visibility chain");
    rage::diagnostic_stop();
}
