#include "skeet/input/runtime.hpp"
#include <array>
#include <bit>
#include <mutex>
#include <stdexcept>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace skeet::input {
namespace {
struct ScriptRect {
    std::int32_t x = 0, y = 0, w = 0, h = 0;
    ULONGLONG expires = 0;
};
// Scripts register from the paint thread; the window procedure reads on the game thread.
std::mutex script_rects_lock;
std::array<ScriptRect, 32> script_rects{};
// Buttons pressed inside a script rect stay hidden from the skeet windows until released,
// because window_mouse_move derives presses from the button bits of move messages.
std::uint16_t script_held_buttons = 0;
constexpr ULONGLONG script_rect_lifetime_ms = 150;

bool cursor_in_script_rect(const ui::WindowMessage& message) {
    POINT cursor{};
    if (!GetCursorPos(&cursor) || !ScreenToClient(reinterpret_cast<HWND>(message.window), &cursor))
        return false;
    return script_mouse_blocked(cursor.x, cursor.y);
}
} // namespace

void block_script_mouse(std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h) {
    if (w <= 0 || h <= 0)
        return;
    const auto now = GetTickCount64();
    std::lock_guard guard(script_rects_lock);
    auto* slot = &script_rects[0];
    for (auto& rect : script_rects) {
        if (rect.x == x && rect.y == y && rect.w == w && rect.h == h) {
            slot = &rect;
            break;
        }
        if (rect.expires < slot->expires)
            slot = &rect;
    }
    *slot = {x, y, w, h, now + script_rect_lifetime_ms};
}
bool script_mouse_blocked(std::int32_t x, std::int32_t y) {
    const auto now = GetTickCount64();
    std::lock_guard guard(script_rects_lock);
    for (const auto& rect : script_rects)
        if (rect.expires > now && x >= rect.x && y >= rect.y && x < rect.x + rect.w &&
            y < rect.y + rect.h)
            return true;
    return false;
}

bool Runtime::dispatch(ui::WindowMessage& original) { // 0x43405C69
    const auto previous_mouse_buttons = mouse_buttons;
    if (disabled)
        return false;
    auto message = original;
    auto& input = message.input;
    // These messages are filtered out below, but they terminate a resize even
    // when Windows sends no WM_LBUTTONUP to the game window.
    if (input.message == 8 || input.message == 0x1f || input.message == 0x215 ||
        (input.message == 0x1c && !input.parameter))
        for (auto* window = windows; window; window = window->next)
            window->finish_resize();
    switch (input.message) {
    case 0x203:
        input.message = 0x201;
        break;
    case 0x206:
        input.message = 0x204;
        break;
    case 0x209:
        input.message = 0x207;
        break;
    case 0x20d:
        input.message = 0x20b;
        break;
    case 8:
        if (keys[0] & (1u << 18)) {
            input.message = 0x101;
            input.parameter = 18;
            input.key_data = 0x8000;
        }
        break;
    case 0x104:
        input.message = 0x100;
        break;
    case 0x105:
        input.message = 0x101;
        break;
    }
    if (input.message == 0x100) {
        if (!menu_hotkey)
            throw std::logic_error("Input menu hotkey is not bound to its registered setting");
        if (input.parameter == menu_hotkey->binding.packed >> 2)
            toggle_menu();
    }
    if (input.message - 0x200 > 14 &&
        (input.message < 0x100 || (input.message > 0x102 && input.message != 0xa090)))
        return false;
    const auto previous_keys = keys;
    bool consumed = false;
    auto routed = message;
    if (input.message - 0x200 < 15) {
        const auto buttons = static_cast<std::uint16_t>(input.parameter & 0x1f);
        const bool press = input.message == 0x201 || input.message == 0x204 ||
                           input.message == 0x207 || input.message == 0x20b;
        const bool wheel = input.message == 0x20a || input.message == 0x20e;
        if ((press || wheel) && cursor_in_script_rect(message)) {
            script_held_buttons |= static_cast<std::uint16_t>(buttons & ~previous_mouse_buttons);
            consumed = true;
        }
        script_held_buttons &= buttons;
        routed.input.parameter &= ~std::uint32_t(script_held_buttons);
    }
    if (!consumed) {
        for (auto* window = windows; window; window = window->next) {
            if (window->dispatch(routed)) {
                consumed = true;
                break;
            }
        }
    }
    update_keys(input, consumed);
    const auto newly_pressed_mouse =
        static_cast<std::uint16_t>((mouse_buttons ^ previous_mouse_buttons) & mouse_buttons);
    if (consumed) {
        captured_mouse_buttons = static_cast<std::uint16_t>(
            (newly_pressed_mouse | captured_mouse_buttons) & mouse_buttons);
        return true;
    }
    captured_mouse_buttons =
        static_cast<std::uint16_t>(~newly_pressed_mouse & captured_mouse_buttons & mouse_buttons);
    if (captured_mouse_buttons &&
        (input.message == 0x200 || input.message == 0x201 || input.message == 0x202 ||
         input.message == 0x204 || input.message == 0x205 || input.message == 0x207 ||
         input.message == 0x208 || input.message == 0x20b || input.message == 0x20c))
        original.input.parameter &= ~std::uint32_t(captured_mouse_buttons);
    if (input.message == 0x100 && is_typing_key(input.parameter) && interfaces.in_game() &&
        (interfaces.chat_active() || interfaces.console_visible()))
        return false;
    if (input.message != 0x100 && input.message != 0x201 && input.message != 0x204 &&
        input.message != 0x207 && input.message != 0x20b)
        return false;
    auto current_keys = keys;
    constexpr std::uint8_t mouse_keys[]{1, 2, 16, 17, 4, 5, 6};
    for (std::uint32_t i = 0; i < std::size(mouse_keys); ++i)
        if (captured_mouse_buttons & (1u << i))
            current_keys[mouse_keys[i] >> 5] &= ~(1u << (mouse_keys[i] & 31));
    for (std::uint32_t word = 0; word < current_keys.size(); ++word) {
        auto pressed = (previous_keys[word] ^ current_keys[word]) & current_keys[word];
        while (pressed) {
            const auto bit = static_cast<std::uint32_t>(std::countr_zero(pressed));
            const auto key = word * 32 + bit;
            if (key != 0 && key != 27 &&
                ((key != 1 && key != 2) || !(main_menu->input.mouse_flags & 1))) {
                if (hotkey_registry) {
                    for (auto* link = hotkey_registry->next; link && link != hotkey_registry;
                         link = link->next) {
                        auto* hotkey = static_cast<RegisteredHotkey*>(link);
                        if (hotkey->binding.packed >> 2 != key)
                            continue;
                        hotkey->binding.packed ^= 2;
                        if (hotkey->callback_object)
                            hotkey->callback(hotkey->callback_object, *hotkey);
                    }
                }
            }
            pressed &= ~(1u << bit);
        }
    }
    return false;
}
}
