#include "skeet/menu/rage_menu.hpp"
#include "skeet/rage/settings.hpp"
#include "skeet/config_storage/storage.hpp"
#include <cstdio>
#include <cstdlib>
using namespace skeet;
using namespace skeet::ui;
using namespace skeet::resolver_runtime;
namespace {
void check(bool ok, const char* why) {
    if (!ok) { std::printf("FAIL: %s\n", why); std::exit(1); }
}
}
int main() {
    StandaloneConfigRegistries registry;
    rage::Settings settings{};
    rage::initialize_settings(registry, settings);
    Tab tab;
    MenuInput input;
    tab.menu_input = &input;
    WidgetIdentities identities;
    RageOtherMenu menu(tab, registry, identities);
    for (unsigned i = 0; i < setting_count; ++i)
        check(!menu.find(setting_hash(i)), "resolver tuning controls are not exposed in the menu");
    check(dynamic_cast<Checkbox*>(menu.find(0xA4D31376)), "Anti-aim correction remains the resolver toggle");
    settings.global.resolver.cells[0].value = 0;
    settings.global.resolver.cells[unsigned(Setting::body)].value = 3;
    check(settings.global.resolver.snapshot() == fixed_profile, "saved values are ignored in favour of fixed profile");
    ConfigBytes stream;
    check(serialize_config_registry(registry.descriptors, stream), "legacy resolver fields still serialize");
    ConfigBytes old;
    initialize_config_stream(old);
    StandaloneConfigRegistries next_registry;
    ResolverSettings next;
    register_settings(next_registry, next);
    deserialize_config_registry(next_registry.descriptors, old, false);
    check(next.snapshot() == fixed_profile, "old configs load and use fixed profile");
    std::puts("PASS: resolver controls hidden, master toggle kept, fixed profile applied");
}
