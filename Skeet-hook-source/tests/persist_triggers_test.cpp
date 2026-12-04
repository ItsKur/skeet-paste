#include "skeet/config_storage/settings_owner.hpp"
#include "skeet/config_storage/settings_persistence.hpp"
#include "skeet/hotkey_widget.hpp"
#include "skeet/menu/misc_menu.hpp"
#include "skeet/menu/window_lifetime.hpp"
#include "skeet/menu_window.hpp"
#include "skeet/misc/settings_runtime.hpp"
#include <array>
#include <cstdio>
#include <exception>
#include <memory>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
using namespace skeet;
using namespace skeet::ui;

namespace {
int failures = 0;
void check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct CapturingBackend final : SettingsPersistenceBackend {
    int writes = 0;
    void enumerate_loaded_modules(ModuleVisitor, void*) override {}
    void write_registry_value(std::uint32_t, std::u16string_view, std::u16string_view,
                              std::uint32_t, std::span<const std::byte>) override {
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

struct MenuValues {
    RegisteredHotkey menu_key{};
    std::uint32_t menu_color = 0;
    std::int32_t dpi_scale = 0;
    std::uint8_t lock_layout = 1, multithreading = 0;
    std::int32_t maximum_unlag = 200, maximum_usercmd_ticks = 16, clock_correction = 0;
    std::uint8_t hold_aim = 0, fix_viewmodel_lag = 0, fix_networking = 0, fix_animations = 0,
                 faster_grenade_toss = 0;
    SettingsMenuValues view() {
        return {menu_key,        menu_color,     dpi_scale,         lock_layout,
                multithreading,  maximum_unlag,  maximum_usercmd_ticks, clock_correction,
                hold_aim,        fix_viewmodel_lag, fix_networking, fix_animations,
                faster_grenade_toss};
    }
};

HotkeyWidget* menu_key_widget(SettingsMenu& menu) {
    for (auto* element : menu.category().elements)
        if (element->kind == 9)
            return static_cast<HotkeyWidget*>(element);
    return nullptr;
}

void menu_key_change_persists_once() {
    StandaloneConfigRegistries settings;
    std::array<BooleanConfig, 4> booleans{};
    constexpr std::array<std::uint32_t, 4> hashes{0x851E6ABE, 0x526A2BF4, 0x643364E6, 0x740C32AE};
    for (std::size_t i = 0; i < hashes.size(); ++i)
        initialize_boolean_config(settings.descriptors, booleans[i], hashes[i]);
    MenuValues values;
    values.menu_key.binding = {0x2Eu << 2, HotkeyMode::hold};

    NativeOwner owner;
    CapturingBackend backend;
    SettingsPersistence persistence(backend, *owner.state, u"settings", [&] {
        SettingsPersistenceInputs inputs;
        inputs.menu_key = values.menu_key.binding.packed;
        inputs.menu_mode = values.menu_key.binding.mode;
        return inputs;
    });
    misc::SettingsRuntime runtime;
    runtime.persistence = &persistence;
    Tab tab;
    WidgetIdentities identities;
    SettingsMenu menu(tab, settings, identities, values.view(), runtime);
    auto* widget = menu_key_widget(menu);
    check(widget != nullptr, "the Settings category has a menu key widget");
    if (!widget)
        return;
    check(backend.writes == 0, "constructing the menu does not persist");

    widget->config_loaded();
    check(backend.writes == 0, "a startup/preset refresh with an unchanged key does not persist");

    widget->capturing = true;
    widget->keyboard({WM_KEYDOWN, VK_F6, 0});
    std::printf("menu key F6 captured: writes=%d saved key=0x%X\n", backend.writes,
                owner.state->menu_binding.packed >> 2);
    check(backend.writes == 1, "one menu key change performs exactly one persist");
    check((owner.state->menu_binding.packed >> 2) == VK_F6, "the persisted record holds the new key");

    widget->capturing = true;
    widget->keyboard({WM_KEYDOWN, VK_F6, 0});
    check(backend.writes == 1, "re-capturing the same key does not persist again");

    widget->capturing = true;
    widget->keyboard({WM_KEYDOWN, VK_F7, 0});
    check(backend.writes == 2, "a second distinct change persists once more");
}

struct ResizeFixture {
    WindowEventState state{0};
    MenuWindow window{state};
    WindowCallbackStorage callbacks;
    Tab tab;
    NativeOwner owner;
    CapturingBackend backend;
    std::unique_ptr<SettingsPersistence> persistence;
    misc::SettingsRuntime runtime;
    ResizeFixture() {
        initialize_menu_window(window, callbacks, 0, {400, 300});
        window.transition_state = 0;
        tab.navigation = &window.navigation;
        window.tabs = {&tab};
        window.geometry.size = {600, 400};
        persistence = std::make_unique<SettingsPersistence>(
            backend, *owner.state, u"settings", [this] {
                SettingsPersistenceInputs inputs;
                inputs.menu_width = window.geometry.size.x;
                inputs.menu_height = window.geometry.size.y;
                return inputs;
            });
        runtime.persistence = persistence.get();
        runtime.main_menu = &window;
        window.resize_finished = {&runtime, [](void* context) {
            static_cast<misc::SettingsRuntime*>(context)->persistence->persist();
        }};
    }
    ~ResizeFixture() {
        window.tabs.clear();
        destroy_menu_window(window, callbacks);
    }
    static WindowMessage message(std::uint32_t id, std::uint32_t buttons, Point cursor) {
        const auto packed = std::uint32_t(std::uint16_t(cursor.x)) |
                            (std::uint32_t(std::uint16_t(cursor.y)) << 16);
        return {0, {id, buttons, packed}};
    }
    void press(Point at) {
        auto down = message(WM_LBUTTONDOWN, MK_LBUTTON, at);
        window.dispatch(down);
    }
    void move(Point at, std::uint32_t buttons) {
        auto moved = message(WM_MOUSEMOVE, buttons, at);
        window.dispatch(moved);
    }
    void release(Point at) {
        auto up = message(WM_LBUTTONUP, 0, at);
        window.dispatch(up);
    }
};

void resize_drag_persists_once_at_release() {
    ResizeFixture fixture;

    Point cursor{595, 395};
    fixture.press(cursor);
    check((fixture.window.input.mouse_flags & 8) != 0, "a press on the grip starts a resize");
    constexpr int frames = 40;
    for (int frame = 0; frame < frames; ++frame) {
        cursor = {cursor.x + 2, cursor.y + 1};
        fixture.move(cursor, MK_LBUTTON);
    }
    std::printf("resize drag of %d frames: size=%dx%d writes before release=%d\n", frames,
                fixture.window.geometry.size.x, fixture.window.geometry.size.y,
                fixture.backend.writes);
    check(fixture.window.geometry.size.x == 680 && fixture.window.geometry.size.y == 440,
          "the drag resized the window");
    check(fixture.backend.writes == 0, "no persist happens during the drag frames");
    fixture.release(cursor);
    std::printf("after release: writes=%d persisted size=%dx%d\n", fixture.backend.writes,
                fixture.owner.state->menu_width,
                fixture.owner.state->menu_height);
    check(fixture.backend.writes == 1, "the release commits exactly one persist");
    check(fixture.owner.state->menu_width == 680 &&
              fixture.owner.state->menu_height == 440,
          "the committed record holds the released size");
    fixture.move({cursor.x + 5, cursor.y + 5}, 0);
    fixture.release(cursor);
    check(fixture.backend.writes == 1, "a later move or stray release does not persist again");
}

void release_seen_by_mouse_move_persists_once() {
    ResizeFixture fixture;
    Point cursor{595, 395};
    fixture.press(cursor);
    for (int frame = 0; frame < 10; ++frame) {
        cursor = {cursor.x + 1, cursor.y + 1};
        fixture.move(cursor, MK_LBUTTON);
    }
    fixture.move(cursor, 0);
    fixture.release(cursor);
    check(fixture.backend.writes == 1,
          "a release first seen in WM_MOUSEMOVE and then WM_LBUTTONUP persists once");
}

void category_move_persists_at_release() {
    ResizeFixture fixture;
    WidgetIdentities identities;
    Point next{};
    Tab tab(fixture.window.navigation, fixture.window.input, fixture.window.geometry, u"Layout",
            next, identities);
    tab.identity = 0;
    Category category(&tab, u"Tile", {0, 12, 0, 12}, 0, true, identities);
    Widget child;
    category.elements.push_back(&child);
    tab.categories.push_back(&category);
    fixture.window.tabs.front() = &tab;
    category.geometry.bounds = {100, 100, 200, 150};

    fixture.press({120, 105});
    fixture.move({150, 105}, MK_LBUTTON);
    check(category.column == 1, "dragging a category changes its grid position");
    check(fixture.backend.writes == 0, "the category does not save while dragging");
    fixture.move({180, 105}, 0);
    check(category.column == 1, "a mouse move without the button does not move the tile");
    fixture.release({150, 105});
    check(fixture.backend.writes == 1, "the category saves once when released");
}

void unchanged_or_locked_resize_does_not_persist() {
    ResizeFixture fixture;
    const Point grip{595, 395};
    fixture.press(grip);
    fixture.release(grip);
    check(fixture.backend.writes == 0, "a click on the grip without a size change does not persist");

    fixture.press(grip);
    fixture.move({grip.x + 3, grip.y + 3}, MK_LBUTTON);
    fixture.move(grip, MK_LBUTTON);
    fixture.release(grip);
    check(fixture.backend.writes == 0, "a drag that returns to the starting size does not persist");

    fixture.press({100, 100});
    fixture.move({150, 120}, MK_LBUTTON);
    fixture.release({150, 120});
    check(fixture.backend.writes == 0, "moving the window does not persist");

    fixture.state.window_size_locked = 1;
    fixture.press(grip);
    fixture.move({grip.x + 20, grip.y + 20}, MK_LBUTTON);
    fixture.release({grip.x + 20, grip.y + 20});
    check(fixture.backend.writes == 0, "a locked layout cannot resize and does not persist");
}
} // namespace

int main() {
    try {
        menu_key_change_persists_once();
        resize_drag_persists_once_at_release();
        release_seen_by_mouse_move_persists_once();
        category_move_persists_at_release();
        unchanged_or_locked_resize_does_not_persist();
    } catch (const std::exception& error) {
        std::printf("FAIL: exception: %s\n", error.what());
        return 2;
    }
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("Persist trigger tests passed");
    return 0;
}
