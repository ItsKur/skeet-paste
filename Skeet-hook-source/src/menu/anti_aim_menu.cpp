#include "skeet/menu/anti_aim_menu.hpp"
#include "skeet/anti_aim/config.hpp"
#include "config_binding.hpp"
#include <algorithm>
#include "skeet/multiselect.hpp"
#include <stdexcept>

namespace skeet::ui {
using namespace menu_detail;
namespace {
constexpr Requirement settings_required[] = {
    {0x96C0EF29u, ConfigType::boolean}, {0x6D5F1172u, ConfigType::integer},
    {0x01DE265Eu, ConfigType::integer}, {0x1D43759Bu, ConfigType::integer},
    {0xF2D408F3u, ConfigType::integer}, {0xFE49974Du, ConfigType::integer_array},
    {0x177D7470u, ConfigType::integer}, {0xDCA4B692u, ConfigType::integer},
    {0x4D6D88C6u, ConfigType::integer}, {0x8DFD54BDu, ConfigType::integer_array},
    {0x2716923Fu, ConfigType::boolean}, {0x8C526C4Fu, ConfigType::boolean},
    {0x86C04DC4u, ConfigType::boolean}, {0x697E8050u, ConfigType::hotkey},
    {0xA1DFC38Du, ConfigType::integer},
    // Native AA general extras.
    {0x9A000001u, ConfigType::integer}, {0x9A020001u, ConfigType::integer_array},
    {0x9A000003u, ConfigType::hotkey},  {0x9A000004u, ConfigType::hotkey},
    {0x9A000005u, ConfigType::hotkey},  {0x9A000006u, ConfigType::hotkey},
    {0x9A000007u, ConfigType::hotkey},  {0x9A000008u, ConfigType::hotkey},
    {0x9A000009u, ConfigType::integer}, {0x9A00000Au, ConfigType::boolean},
    {0x9A00000Bu, ConfigType::boolean}, {0x9A00000Cu, ConfigType::integer},
    // Per-condition defensive anti-aim.
    {0x9A020050u, ConfigType::integer_array}, {0x9A020051u, ConfigType::integer_array},
    {0x9A020052u, ConfigType::integer_array}, {0x9A020053u, ConfigType::integer_array},
    {0x9A020054u, ConfigType::integer_array}, {0x9A020055u, ConfigType::integer_array},
    {0x9A020020u, ConfigType::integer_array}, {0x9A020021u, ConfigType::integer_array},
    {0x9A000013u, ConfigType::boolean}, {0x9A000014u, ConfigType::hotkey},
    {0x9A000015u, ConfigType::boolean},
    {0x9A020080u, ConfigType::integer_array}, {0x9A020081u, ConfigType::integer_array},
    {0x9A020082u, ConfigType::integer_array}, {0x9A020083u, ConfigType::integer_array},
    {0x9A020090u, ConfigType::integer_array}, {0x9A020097u, ConfigType::integer_array},
    {0x9A0200A0u, ConfigType::integer_array}, {0x9A0200A8u, ConfigType::integer_array},
};
}
AntiAimMenu::AntiAimMenu(Tab& tab, ConfigRegistries& settings, WidgetIdentities& identities)
    : settings_(settings), tab_(tab), category_(&tab, u"Anti-aimbot angles", {0, 12, 0, 24}, 10, true, identities) {
    require_settings(settings, settings_required);
    if (descriptor(settings, 0xFE49974Du).serialized_size != 24 ||
        descriptor(settings, 0x8DFD54BDu).serialized_size != 16)
        throw std::invalid_argument("Anti-aim requires its six-yaw and four-body offset arrays");
    yaw_offsets_ = value<anti_aim::YawOffsetsConfig>(settings, 0xFE49974Du)->data();
    body_offsets_ = value<anti_aim::BodyYawOffsetsConfig>(settings, 0x8DFD54BDu)->data();
    storage_.reserve(15);
    bindings_.reserve(15);
    tab.categories.push_back(&category_);
    auto checkbox = [&](std::uint32_t hash, std::u16string_view label) -> Checkbox& {
        return add<Checkbox>(category_, hash, label, value<BooleanConfig>(settings, hash),
                             identities);
    };
    auto combobox = [&](std::uint32_t hash, std::u16string_view label) -> ComboBox& {
        return add<ComboBox>(category_, hash, label, value<IntegerConfig>(settings, hash), false,
                             identities);
    };
    auto slider = [&](std::uint32_t hash, std::int32_t* setting, int minimum,
                      int maximum) -> Slider& {
        return add<Slider>(category_, hash, u"", minimum, maximum, setting, true, 0xB0u, 1.0f,
                           identities);
    };
    checkbox(0x96C0EF29u, u"Enabled");
    condition_ = &combobox(0x9A000001u, u"Condition");
    condition_->set_options({{u"Global", 0},
                             {u"Standing", 1},
                             {u"Running", 2},
                             {u"Walking", 3},
                             {u"In-air", 4},
                             {u"Air-crouching", 5},
                             {u"Crouching", 6},
                             {u"Sneaking", 7}});
    override_global_ = &add<Checkbox>(category_, 0x9A020001u, u"Override global",
        value<BooleanArrayConfig>(settings, 0x9A020001u)->data(), identities);
    auto& pitch = combobox(0x6D5F1172u, u"Pitch");
    pitch_ = &pitch;
    pitch.set_options({{u"Off", 0},
                       {u"Default", 1},
                       {u"Up", 5},
                       {u"Down", 2},
                       {u"Minimal", 3},
                       {u"Random", 4},
                       {u"Custom", 6}});
    pitch_offset_ = &slider(0x01DE265Eu, value<IntegerConfig>(settings, 0x01DE265Eu), -89, 89);
    pitch_offset_->set_visible(false);
    yaw_base_ = &combobox(0x1D43759Bu, u"Yaw base");
    yaw_base_->set_options({{u"Local view", 0}, {u"At targets", 1}});
    yaw_ = &combobox(0xF2D408F3u, u"Yaw");
    yaw_->set_options(
        {{u"Off", 0}, {u"180", 1}, {u"Spin", 3}, {u"Static", 5}, {u"180 Z", 2}, {u"Crosshair", 4}});
    yaw_offset_ = &slider(0xFE49974Du, yaw_offsets_, -180, 180);
    yaw_offset_->set_visible(false);
    jitter_ = &combobox(0x177D7470u, u"Yaw jitter");
    jitter_->set_options(
        {{u"Off", 0}, {u"Offset", 1}, {u"Center", 2}, {u"Random", 3}, {u"Skitter", 4}, {u"X-way", 5}, {u"Rotate", 6}});
    jitter_->set_visible(false);
    jitter_offset_ = &slider(0xDCA4B692u, value<IntegerConfig>(settings, 0xDCA4B692u), -180, 180);
    jitter_offset_->set_visible(false);
    jitter_ways_ = &add<Slider>(category_, 0x9A00000Cu, u"Ways", 2, 8,
                               value<IntegerConfig>(settings, 0x9A00000Cu), true, 0, 1.0f, identities);
    // Per-condition modifier extras (bound to the selected condition's cells).
    const auto flag_cell = [&](std::uint32_t hash) {
        return value<BooleanArrayConfig>(settings, hash)->data();
    };
    const auto number_cell = [&](std::uint32_t hash) {
        return value<IntegerArrayConfig>(settings, hash)->data();
    };
    const auto labeled = [&](std::uint32_t hash, std::u16string_view label, int low, int high,
                             std::uint32_t unit) -> Slider& {
        return add<Slider>(category_, hash, label, low, high, number_cell(hash), true, unit, 1.0f,
                           identities);
    };
    manual_ways_ = &add<Checkbox>(category_, 0x9A020080u, u"Manual ways", flag_cell(0x9A020080u),
                                  identities);
    for (std::uint32_t i = 0; i < way_values_.size(); ++i)
        way_values_[i] = &labeled(0x9A020090u + i, i == 0 ? u"Each way" : u"", -180, 180, 0xB0u);
    range_ = &add<Checkbox>(category_, 0x9A020081u, u"Range", flag_cell(0x9A020081u), identities);
    range_min_ = &labeled(0x9A0200A0u, u"Range min/max", -180, 180, 0xB0u);
    range_max_ = &labeled(0x9A0200A1u, u"", -180, 180, 0xB0u);
    add_yaw_ = &add<Checkbox>(category_, 0x9A020082u, u"Add yaw", flag_cell(0x9A020082u),
                              identities);
    add_left_ = &labeled(0x9A0200A2u, u"Add left/right", -180, 180, 0xB0u);
    add_right_ = &labeled(0x9A0200A3u, u"", -180, 180, 0xB0u);
    auto& body = combobox(0x4D6D88C6u, u"Body yaw");
    body_ = &body;
    body.set_options({{u"Off", 0}, {u"Opposite", 1}, {u"Jitter", 2}, {u"Static", 3}});
    body_offset_ = &slider(0x8DFD54BDu, body_offsets_, -180, 180);
    body_offset_->set_visible(false);
    freestanding_body_ = &checkbox(0x2716923Fu, u"Freestanding body yaw");
    freestanding_body_->set_visible(false);
    body_side_ = &add<ComboBox>(category_, 0x9A0200A6u, u"Body yaw side",
                                number_cell(0x9A0200A6u), false, identities);
    body_side_->set_options({{u"Default", 0}, {u"Side-based", 1}, {u"Auto", 2}});
    body_left_ = &labeled(0x9A0200A7u, u"Body left/right", -180, 180, 0xB0u);
    body_right_ = &labeled(0x9A0200A8u, u"", -180, 180, 0xB0u);
    relative_xway_ = &add<Checkbox>(category_, 0x9A020083u, u"Relative X-way",
                                    flag_cell(0x9A020083u), identities);
    labeled(0x9A0200A4u, u"Irregularity", 0, 100, 0x25u);
    labeled(0x9A0200A5u, u"Delay tick", 1, 17, 0x74u);
    // The inline hotkey must directly follow its checkbox: layout draws it on the
    // last visible row, and ui.reference returns a control plus the unnamed
    // controls after it, so an intervening named checkbox steals both.
    checkbox(0x8C526C4Fu, u"Edge yaw");
    add<HotkeyWidget>(category_, 0x9A000014u, value<HotkeyConfig>(settings, 0x9A000014u), true,
                      identities);
    disable_edge_ = &add<Checkbox>(category_, 0x9A020020u, u"Disable edge yaw in state",
                                   flag_cell(0x9A020020u), identities);
    checkbox(0x86C04DC4u, u"Freestanding");
    add<HotkeyWidget>(category_, 0x697E8050u, value<HotkeyConfig>(settings, 0x697E8050u), true,
                      identities);
    disable_freestanding_ = &add<Checkbox>(category_, 0x9A020021u, u"Disable freestanding in state",
                                           flag_cell(0x9A020021u), identities);
    add<Slider>(category_, 0xA1DFC38Du, u"Roll", -45, 45,
                value<IntegerConfig>(settings, 0xA1DFC38Du), true, 0xB0u, 1.0f, identities);

    // General extras.
    add<Label>(category_, 0, u"Inverter", identities);
    add<HotkeyWidget>(category_, 0x9A000003u, value<HotkeyConfig>(settings, 0x9A000003u), true,
                      identities);
    // One labeled row per manual direction; each inline hotkey binds to its label.
    const auto manual_row = [&](const char16_t* text, std::uint32_t hash) {
        add<Label>(category_, 0, text, identities);
        add<HotkeyWidget>(category_, hash, value<HotkeyConfig>(settings, hash), true, identities);
    };
    manual_row(u"Manual left", 0x9A000004u);
    manual_row(u"Manual right", 0x9A000005u);
    manual_row(u"Manual back", 0x9A000006u);
    manual_row(u"Manual forward", 0x9A000007u);
    checkbox(0x9A000013u, u"Static manual yaw");
    auto& safe_head = add<MultiSelect>(category_, 0x9A000009u, u"Safe head",
                                       value<IntegerConfig>(settings, 0x9A000009u), identities,
                                       false);
    safe_head.add_option("Air melee", 1);
    safe_head.add_option("Height difference", 2);
    checkbox(0x9A00000Au, u"Anti-backstab");
    checkbox(0x9A00000Bu, u"On use anti-aim");
    checkbox(0x9A000015u, u"Warmup anti-aim");

    // Defensive angles for the selected condition (enabled in Other).
    const auto snap_cell = [&](std::uint32_t column) {
        return &(*value<IntegerArrayConfig>(settings, 0x9A020050u + column))[0];
    };
    defensive_mode_ = &add<ComboBox>(category_, 0x9A020050u, u"Defensive anti-aim", snap_cell(0),
                                     false, identities);
    defensive_mode_->set_options({{u"Off", 1}, {u"Custom", 2}});
    defensive_pitch_ = &add<ComboBox>(category_, 0x9A020051u, u"Defensive pitch", snap_cell(1),
                                      false, identities);
    defensive_pitch_->set_options({{u"None", 0}, {u"Switch", 1}, {u"Random", 2}, {u"Spin", 3}});
    defensive_pitch_min_ = &slider(0x9A020052u, snap_cell(2), -89, 89);
    defensive_pitch_max_ = &slider(0x9A020053u, snap_cell(3), -89, 89);
    defensive_yaw_ = &add<ComboBox>(category_, 0x9A020054u, u"Defensive yaw", snap_cell(4),
                                    false, identities);
    defensive_yaw_->set_options({{u"None", 0}, {u"Switch", 1}, {u"Random", 2}, {u"Spin", 3}});
    defensive_yaw_degree_ = &slider(0x9A020055u, snap_cell(5), 0, 360);

    condition_->callbacks.push_back({this, condition_changed});
    override_global_->callbacks.push_back({this, override_changed});
    yaw_base_->callbacks.push_back({this, yaw_base_changed});
    pitch.callbacks.push_back({this, pitch_changed}); // 0x433CF43F
    yaw_->callbacks.push_back({this, yaw_changed}); // 0x433CC833
    jitter_->callbacks.push_back({this, jitter_changed}); // 0x433598F4
    body.callbacks.push_back({this, body_changed}); // 0x433C65CC
    defensive_mode_->callbacks.push_back({this, defensive_changed});
    for (Widget* widget : std::initializer_list<Widget*>{manual_ways_, range_, add_yaw_, body_side_,
                                                         jitter_ways_})
        widget->callbacks.push_back({this, extras_changed});
    defensive_pitch_->callbacks.push_back({this, defensive_changed});
    defensive_yaw_->callbacks.push_back({this, defensive_changed});
    refresh_condition();
}
AntiAimMenu::~AntiAimMenu() {
    std::erase(tab_.categories, &category_);
}
anti_aim::MenuDependencies AntiAimMenu::dependencies() {
    return {*pitch_offset_,
            *yaw_offset_,
            *jitter_,
            *jitter_offset_,
            *body_offset_,
            *freestanding_body_,
            std::span<std::int32_t, 6>(yaw_offsets_, 6),
            std::span<std::int32_t, 4>(body_offsets_, 4)};
}
void AntiAimMenu::pitch_changed(void* context, Widget& source) {
    auto bindings = static_cast<AntiAimMenu*>(context)->dependencies();
    anti_aim::pitch_changed(bindings, static_cast<ComboBox&>(source));
}
void AntiAimMenu::yaw_changed(void* context, Widget& source) {
    auto bindings = static_cast<AntiAimMenu*>(context)->dependencies();
    anti_aim::yaw_changed(bindings, static_cast<ComboBox&>(source));
    auto& self = *static_cast<AntiAimMenu*>(context);
    self.refresh_offsets();
    jitter_changed(context, *self.jitter_);
}
void AntiAimMenu::jitter_changed(void* context, Widget& source) {
    auto& self = *static_cast<AntiAimMenu*>(context);
    auto bindings = self.dependencies();
    anti_aim::jitter_changed(bindings, static_cast<ComboBox&>(source), *self.yaw_);
    self.jitter_ways_->set_visible(self.yaw_->value && *self.yaw_->value != 0 &&
                                  self.jitter_->value && *self.jitter_->value == 5);
    self.refresh_extras();
}
void AntiAimMenu::body_changed(void* context, Widget& source) {
    auto& self = *static_cast<AntiAimMenu*>(context);
    auto bindings = self.dependencies();
    anti_aim::body_yaw_changed(bindings, static_cast<ComboBox&>(source));
    // solve_covered_body returns false unless Yaw base is At targets, which leaves
    // only the shot-command animation solve; don't offer the toggle on Local view.
    const auto body = self.body_->value ? *self.body_->value : 0u;
    if (body < 4)
        self.freestanding_body_->set_visible(
            body != 0 && self.yaw_base_->value && *self.yaw_base_->value == 1);
    self.refresh_offsets();
    self.refresh_extras();
}
void AntiAimMenu::yaw_base_changed(void* context, Widget&) {
    body_changed(context, *static_cast<AntiAimMenu*>(context)->body_);
}
// 7. Ticking Override global on a state that was never configured would otherwise
// leave every mode Off, i.e. no anti-aim at all in that state. Inherit Global.
void AntiAimMenu::override_changed(void* context, Widget&) {
    auto& self = *static_cast<AntiAimMenu*>(context);
    const auto condition = self.condition_->value ? *self.condition_->value : 0u;
    if (!condition || condition > 7 || !self.override_global_->value ||
        !*self.override_global_->value)
        return;
    const auto cell = [&](std::uint32_t hash) -> std::int32_t& {
        return (*value<IntegerArrayConfig>(self.settings_, hash))[condition];
    };
    if (cell(0x9A020010u) || cell(0x9A020013u) || cell(0x9A020016u))
        return; // pitch, yaw or body yaw already chosen for this state
    constexpr std::uint32_t numbers[] = {0x6D5F1172u, 0x01DE265Eu, 0x1D43759Bu,
        0xF2D408F3u, 0x177D7470u, 0xDCA4B692u, 0x4D6D88C6u, 0xA1DFC38Du, 0x9A00000Cu};
    for (std::uint32_t i = 0; i < std::size(numbers); ++i)
        cell(0x9A020010u + i) = *value<IntegerConfig>(self.settings_, numbers[i]);
    for (std::uint32_t i = 0; i < 6; ++i)
        cell(0x9A020030u + i) = self.yaw_offsets_[i];
    for (std::uint32_t i = 0; i < 4; ++i)
        cell(0x9A020040u + i) = self.body_offsets_[i];
    (*value<BooleanArrayConfig>(self.settings_, 0x9A020022u))[condition] =
        *value<BooleanConfig>(self.settings_, 0x2716923Fu);
    self.refresh_condition();
}
void AntiAimMenu::extras_changed(void* context, Widget&) {
    static_cast<AntiAimMenu*>(context)->refresh_extras();
}
void AntiAimMenu::refresh_extras() {
    const auto read = [](const ComboBox* combo) { return combo->value ? *combo->value : 0u; };
    const auto on = [](const Checkbox* box) { return box->value && *box->value != 0; };
    const auto jitter = read(jitter_);
    const bool yaw_on = read(yaw_) != 0;
    const bool xway = yaw_on && jitter == 5;
    const bool manual = xway && on(manual_ways_);
    const int ways = jitter_ways_->value ? std::clamp(*jitter_ways_->value, 2, 8) : 3;
    manual_ways_->set_visible(xway);
    for (std::uint32_t i = 0; i < way_values_.size(); ++i)
        way_values_[i]->set_visible(manual && int(i) < ways);
    const bool range_mode = jitter == 1 || jitter == 2 || jitter == 3 || jitter == 5 || jitter == 6;
    const bool range_visible = yaw_on && range_mode && !manual;
    range_->set_visible(range_visible);
    range_min_->set_visible(range_visible && on(range_));
    range_max_->set_visible(range_visible && on(range_));
    if (manual || (range_visible && on(range_)))
        jitter_offset_->set_visible(false);
    const bool modifier = yaw_on && jitter != 0;
    add_yaw_->set_visible(modifier);
    add_left_->set_visible(modifier && on(add_yaw_));
    add_right_->set_visible(modifier && on(add_yaw_));
    const bool body_on = read(body_) != 0;
    body_side_->set_visible(body_on);
    body_left_->set_visible(body_on && read(body_side_) == 1);
    body_right_->set_visible(body_on && read(body_side_) == 1);
    relative_xway_->set_visible(body_on && xway);
}
void AntiAimMenu::refresh_offsets() {
    const auto condition = condition_->value ? *condition_->value : 0u;
    if (condition == 0 || condition > 7) return;
    const auto yaw = yaw_->value ? *yaw_->value : 0u;
    const auto body = body_->value ? *body_->value : 0u;
    if (yaw < 6)
        yaw_offset_->value = &(*value<IntegerArrayConfig>(settings_, 0x9A020030u + yaw))[condition];
    if (body < 4)
        body_offset_->value = &(*value<IntegerArrayConfig>(settings_, 0x9A020040u + body))[condition];
    yaw_offset_->value_changed();
    body_offset_->value_changed();
}
void AntiAimMenu::refresh_condition() {
    auto condition = condition_->value ? *condition_->value : 0u;
    if (condition > 7) {
        *condition_->value = 0;
        condition = 0;
    }
    override_global_->value = &(*value<BooleanArrayConfig>(settings_, 0x9A020001u))[condition];
    override_global_->set_visible(condition != 0u);
    // The stock hashes remain Global, preserving existing config files. Every
    // condition edits its own stable registered array cells, even while inactive.
    constexpr std::uint32_t numbers[] = {0x6D5F1172u, 0x01DE265Eu, 0x1D43759Bu,
        0xF2D408F3u, 0x177D7470u, 0xDCA4B692u, 0x4D6D88C6u, 0xA1DFC38Du, 0x9A00000Cu};
    for (std::uint32_t i = 0; i < std::size(numbers); ++i) {
        auto* setting = condition ? &(*value<IntegerArrayConfig>(settings_, 0x9A020010u + i))[condition]
                                 : value<IntegerConfig>(settings_, numbers[i]);
        auto* widget = find(numbers[i]);
        widget->reset_input();
        if (auto* slider = dynamic_cast<Slider*>(widget)) slider->value = setting;
        else static_cast<ComboBox*>(widget)->value = reinterpret_cast<std::uint32_t*>(setting);
        widget->config_loaded();
    }
    // Edge yaw and freestanding are always Global; only body freestanding is per-state.
    {
        auto* widget = static_cast<Checkbox*>(find(0x2716923Fu));
        widget->value = condition ? &(*value<BooleanArrayConfig>(settings_, 0x9A020022u))[condition]
                                  : value<BooleanConfig>(settings_, 0x2716923Fu);
        widget->config_loaded();
    }
    // Per-state deactivation toggles (hidden for Global).
    for (std::uint32_t hash : {0x9A020020u, 0x9A020021u}) {
        auto* widget = static_cast<Checkbox*>(find(hash));
        widget->value = &(*value<BooleanArrayConfig>(settings_, hash))[condition];
        widget->set_visible(condition != 0u);
        widget->config_loaded();
    }
    // Modifier/body extras: slot 0 is Global.
    for (std::uint32_t hash : {0x9A020080u, 0x9A020081u, 0x9A020082u, 0x9A020083u}) {
        auto* widget = static_cast<Checkbox*>(find(hash));
        widget->value = &(*value<BooleanArrayConfig>(settings_, hash))[condition];
        widget->config_loaded();
    }
    for (std::uint32_t hash = 0x9A020090u; hash <= 0x9A0200A8u; ++hash) {
        if (hash > 0x9A020097u && hash < 0x9A0200A0u)
            continue;
        auto* widget = find(hash);
        auto* setting = &(*value<IntegerArrayConfig>(settings_, hash))[condition];
        widget->reset_input();
        if (auto* slider = dynamic_cast<Slider*>(widget)) slider->value = setting;
        else static_cast<ComboBox*>(widget)->value = reinterpret_cast<std::uint32_t*>(setting);
        widget->config_loaded();
    }
    // Defensive anti-aim: Global offers Off/Custom; conditions add Default (= Global).
    if (condition)
        defensive_mode_->set_options({{u"Default", 0}, {u"Off", 1}, {u"Custom", 2}});
    else
        defensive_mode_->set_options({{u"Off", 1}, {u"Custom", 2}});
    for (std::uint32_t i = 0; i < 6; ++i) {
        auto* widget = find(0x9A020050u + i);
        auto* setting = &(*value<IntegerArrayConfig>(settings_, 0x9A020050u + i))[condition];
        widget->reset_input();
        if (auto* slider = dynamic_cast<Slider*>(widget)) slider->value = setting;
        else static_cast<ComboBox*>(widget)->value = reinterpret_cast<std::uint32_t*>(setting);
        widget->config_loaded();
    }
    pitch_changed(this, *pitch_);
    yaw_changed(this, *yaw_);
    jitter_changed(this, *jitter_);
    body_changed(this, *body_);
    defensive_changed(this, *defensive_mode_);
}
void AntiAimMenu::defensive_changed(void* context, Widget&) {
    auto& self = *static_cast<AntiAimMenu*>(context);
    const auto read = [](const ComboBox* combo) {
        return combo->value ? *combo->value : 0u;
    };
    const bool custom = read(self.defensive_mode_) == 2;
    self.defensive_pitch_->set_visible(custom);
    self.defensive_pitch_min_->set_visible(custom && read(self.defensive_pitch_) != 0);
    self.defensive_pitch_max_->set_visible(custom && read(self.defensive_pitch_) != 0);
    self.defensive_yaw_->set_visible(custom);
    self.defensive_yaw_degree_->set_visible(custom && read(self.defensive_yaw_) != 0);
}
void AntiAimMenu::condition_changed(void* context, Widget&) {
    static_cast<AntiAimMenu*>(context)->refresh_condition();
}
} // namespace skeet::ui
