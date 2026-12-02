#include "skeet/menu/anti_aim_extra_menu.hpp"
#include "config_binding.hpp"
#include <algorithm>

namespace skeet::ui {
using namespace menu_detail;
AntiAimOtherMenu::AntiAimOtherMenu(Tab& tab, ConfigRegistries& settings,
                                   WidgetIdentities& identities)
    : tab_(tab), category_(&tab, u"Other", {12, 12, 12, 12}, 13, true, identities) {
    constexpr Requirement required[] = {
        {0x4DF394FFu, ConfigType::boolean}, {0x7293DE2Au, ConfigType::hotkey},
        {0x8F8A4366u, ConfigType::integer}, {0xB2467427u, ConfigType::boolean},
        {0x8F4F3C91u, ConfigType::hotkey},  {0x8494FC0Du, ConfigType::boolean},
        {0xAE772257u, ConfigType::hotkey},
        // Native AA extras.
        {0x9A01000Du, ConfigType::boolean}, {0x9A01000Eu, ConfigType::hotkey},
        {0x9A01000Fu, ConfigType::integer}, {0x9A010010u, ConfigType::boolean},
        {0x9A010011u, ConfigType::boolean}, {0x9A010019u, ConfigType::integer},
        // LBY breaker.
        {0x9A010012u, ConfigType::boolean}, {0x9A010013u, ConfigType::hotkey},
        {0x9A010014u, ConfigType::hotkey},  {0x9A010015u, ConfigType::integer},
        {0x9A010016u, ConfigType::hotkey},  {0x9A010017u, ConfigType::hotkey},
        {0x9A010018u, ConfigType::integer}};
    require_settings(settings, required);
    tab.categories.push_back(&category_);

    add<Checkbox>(category_, 0x4DF394FFu, u"Slow motion",
                  value<BooleanConfig>(settings, 0x4DF394FFu), identities);
    add<HotkeyWidget>(category_, 0x7293DE2Au, value<HotkeyConfig>(settings, 0x7293DE2Au), true,
                      identities);
    auto& legs = add<ComboBox>(category_, 0x8F8A4366u, u"Leg movement",
                               value<IntegerConfig>(settings, 0x8F8A4366u), false, identities);
    legs.set_options({{u"Off", 0}, {u"Always slide", 1}, {u"Never slide", 2}});
    auto& on_shot = add<Checkbox>(category_, 0xB2467427u, u"On shot anti-aim",
                                  value<BooleanConfig>(settings, 0xB2467427u), identities);
    on_shot.color = 0xBB82F0F0u;
    add<HotkeyWidget>(category_, 0x8F4F3C91u, value<HotkeyConfig>(settings, 0x8F4F3C91u), true,
                      identities);
    auto& fake = add<Checkbox>(category_, 0x8494FC0Du, u"Fake peek",
                               value<BooleanConfig>(settings, 0x8494FC0Du), identities);
    fake.color = 0xBB82F0F0u;
    add<HotkeyWidget>(category_, 0xAE772257u, value<HotkeyConfig>(settings, 0xAE772257u), true,
                      identities);

    // --- Defensive anti-aim + LC breaker ---
    auto& defensive = add<Checkbox>(category_, 0x9A01000Du, u"Defensive anti-aim",
                                    value<BooleanConfig>(settings, 0x9A01000Du), identities);
    defensive.color = 0xBB82F0F0u;
    add<HotkeyWidget>(category_, 0x9A01000Eu, value<HotkeyConfig>(settings, 0x9A01000Eu), true,
                      identities);
    defensive_ping_safe_ = &add<Checkbox>(category_, 0x9A010010u, u"Ping-safe",
                                          value<BooleanConfig>(settings, 0x9A010010u), identities);
    defensive_on_shot_ = &add<Checkbox>(category_, 0x9A010011u, u"Allow with on shot anti-aim",
                                        value<BooleanConfig>(settings, 0x9A010011u), identities);
    defensive_triggers_ = &add<MultiSelect>(category_, 0x9A010019u, u"Defensive triggers",
                                            value<IntegerConfig>(settings, 0x9A010019u),
                                            identities, false);
    defensive_triggers_->add_option("On peek (Quick peek assist)", 1);
    defensive_triggers_->add_option("On reload", 2);
    defensive_triggers_->add_option("On hit", 4);
    defensive_triggers_->add_option("If lower", 8);
    defensive_triggers_->add_option("If higher", 16);
    defensive_triggers_->add_option("Hideshots", 32);
    defensive.callbacks.push_back({this, defensive_changed});
    defensive_changed(this, defensive);
    auto& lc = add<MultiSelect>(category_, 0x9A01000Fu, u"LC breaker",
                                value<IntegerConfig>(settings, 0x9A01000Fu), identities, false);
    lc.add_option("Can't shoot", 1);
    lc.add_option("Jumping", 2);
    lc.add_option("Crouching", 4);

    // --- LBY breaker ---
    auto& lby = add<Checkbox>(category_, 0x9A010012u, u"LBY breaker",
                              value<BooleanConfig>(settings, 0x9A010012u), identities);
    lby.color = 0xBB82F0F0u;
    add<HotkeyWidget>(category_, 0x9A010013u, value<HotkeyConfig>(settings, 0x9A010013u), true,
                      identities);
    std::size_t next = 0;
    const auto hotkey_row = [&](const char16_t* text, std::uint32_t hash) {
        lby_widgets_[next++] = &add<Label>(category_, 0, text, identities);
        lby_widgets_[next++] =
            &add<HotkeyWidget>(category_, hash, value<HotkeyConfig>(settings, hash), true, identities);
    };
    hotkey_row(u"Desync inverter", 0x9A010014u);
    lby_widgets_[next++] = &add<Slider>(category_, 0x9A010015u, u"Desync", 0, 65,
                                        value<IntegerConfig>(settings, 0x9A010015u), true, 0u,
                                        1.0f, identities);
    hotkey_row(u"Roll", 0x9A010016u);
    hotkey_row(u"Roll inverter", 0x9A010017u);
    lby_widgets_[next++] = &add<Slider>(category_, 0x9A010018u, u"Roll amount", -50, 50,
                                        value<IntegerConfig>(settings, 0x9A010018u), true, 0u,
                                        1.0f, identities);
    lby.callbacks.push_back({this, lby_changed});
    lby_changed(this, lby);

}
void AntiAimOtherMenu::defensive_changed(void* context, Widget& source) {
    auto& self = *static_cast<AntiAimOtherMenu*>(context);
    const auto& checkbox = static_cast<Checkbox&>(source);
    const bool on = checkbox.value && *checkbox.value != 0;
    self.defensive_ping_safe_->set_visible(on);
    self.defensive_on_shot_->set_visible(on);
    self.defensive_triggers_->set_visible(on);
}
void AntiAimOtherMenu::lby_changed(void* context, Widget& source) {
    auto& self = *static_cast<AntiAimOtherMenu*>(context);
    const auto& checkbox = static_cast<Checkbox&>(source);
    const bool on = checkbox.value && *checkbox.value != 0;
    for (auto* widget : self.lby_widgets_)
        if (widget)
            widget->set_visible(on);
}
AntiAimOtherMenu::~AntiAimOtherMenu() {
    std::erase(tab_.categories, &category_);
}
} // namespace skeet::ui
