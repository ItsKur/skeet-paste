#pragma once
#include "skeet/client_menu.hpp"
#include "skeet/anti_aim/menu_dependencies.hpp"

namespace skeet::ui {
// AA / Anti-aimbot angles, 0x43487FF7..0x43488595. Settings and the supplied
// tab must outlive this group. The five dependent controls begin hidden.
class AntiAimMenu final : public BoundMenuControls {
public:
    AntiAimMenu(Tab&, ConfigRegistries&, WidgetIdentities&);
    ~AntiAimMenu();
    Category& category() noexcept {
        return category_;
    }
    const Category& category() const noexcept {
        return category_;
    }

private:
    anti_aim::MenuDependencies dependencies();
    static void pitch_changed(void*, Widget&);
    static void yaw_changed(void*, Widget&);
    static void jitter_changed(void*, Widget&);
    static void body_changed(void*, Widget&);
    static void condition_changed(void*, Widget&);
    static void yaw_base_changed(void*, Widget&);
    static void override_changed(void*, Widget&);
    static void defensive_changed(void*, Widget&);
    static void extras_changed(void*, Widget&);
    void refresh_extras();
    void refresh_condition();
    void refresh_offsets();
    ConfigRegistries& settings_;
    Tab& tab_;
    ComboBox* condition_ = nullptr;
    Checkbox* override_global_ = nullptr;
    Category category_;
    ComboBox* pitch_ = nullptr;
    ComboBox* body_ = nullptr;
    ComboBox* yaw_ = nullptr;
    ComboBox* yaw_base_ = nullptr;
    ComboBox* jitter_ = nullptr;
    Slider* pitch_offset_ = nullptr;
    Slider* yaw_offset_ = nullptr;
    Slider* jitter_offset_ = nullptr;
    Slider* jitter_ways_ = nullptr;
    Slider* body_offset_ = nullptr;
    Checkbox* freestanding_body_ = nullptr;
    Checkbox* disable_edge_ = nullptr;
    Checkbox* disable_freestanding_ = nullptr;
    Checkbox* manual_ways_ = nullptr;
    std::array<Slider*, 8> way_values_{};
    Checkbox* range_ = nullptr;
    Slider* range_min_ = nullptr;
    Slider* range_max_ = nullptr;
    Checkbox* add_yaw_ = nullptr;
    Slider* add_left_ = nullptr;
    Slider* add_right_ = nullptr;
    ComboBox* body_side_ = nullptr;
    Slider* body_left_ = nullptr;
    Slider* body_right_ = nullptr;
    Checkbox* relative_xway_ = nullptr;
    ComboBox* defensive_mode_ = nullptr;
    ComboBox* defensive_pitch_ = nullptr;
    Slider* defensive_pitch_min_ = nullptr;
    Slider* defensive_pitch_max_ = nullptr;
    ComboBox* defensive_yaw_ = nullptr;
    Slider* defensive_yaw_degree_ = nullptr;
    std::int32_t* yaw_offsets_ = nullptr;
    std::int32_t* body_offsets_ = nullptr;
};
} // namespace skeet::ui
