#include "skeet/anti_aim/builder.hpp"
#include "skeet/anti_aim/eligibility.hpp"
#include "skeet/anti_aim/jitter.hpp"
#include <cmath>
#include "skeet/menu/anti_aim_menu.hpp"
#include "skeet/menu/anti_aim_extra_menu.hpp"
#include "skeet/config_storage/storage.hpp"
#include <cstdio>
#include <cstdlib>
using namespace skeet;
using namespace skeet::anti_aim;
using namespace skeet::ui;
void check(bool ok, const char* why) {
    if (!ok) { std::printf("FAIL: %s\n", why); std::exit(1); }
}
struct Settings {
    StandaloneConfigRegistries registry;
    GlobalConfig global;
    Config config;
    AntiAimExtraSettings extra;
    Settings() {
        register_global_config(registry, global);
        initialize_config(registry, config);
        initialize_anti_aim_extra_settings(registry, extra);
    }
};
int main() {
    check(builder_condition(true, false, false, 0) == 1, "standing");
    check(builder_condition(true, false, false, 150) == 2, "running");
    check(builder_condition(true, false, true, 50) == 3, "slow walk");
    check(builder_condition(false, false, false, 150) == 4, "air");
    check(builder_condition(false, true, true, 150) == 5, "air crouch precedes slow walk");
    check(builder_condition(true, true, false, 0) == 6, "crouching");
    check(builder_condition(true, true, true, 50) == 7, "sneaking precedes slow walk");
    const JitterRandom random{nullptr, [](void*, std::int32_t) {},
        [](void*, float low, float high) { return (low + high) * 0.5f; }};
    JitterSettings jitter{5, 120, 20, 90};
    jitter.ways = 3;
    for (unsigned phase = 0; phase < 6; ++phase) {
        float yaw = 0;
        apply_yaw_jitter(yaw, 1, jitter, phase, 10, random);
        check(std::fabs(yaw - (float(phase % 3) * 60 - 60)) < 0.01f, "X-way cycles centered points");
    }
    jitter.mode = 6;
    for (unsigned phase = 0; phase < 10; ++phase) {
        float yaw = 0;
        apply_yaw_jitter(yaw, 1, jitter, phase, 10, random);
        check(std::fabs(yaw - (float(phase % 5) * 30 - 60)) < 0.01f, "Rotate sweeps and wraps");
    }
    float unchanged = 25;
    apply_yaw_jitter(unchanged, 0, jitter, 1, 10, random);
    check(unchanged == 25, "extended jitter honors yaw Off");
    Settings s;
    MenuInput input;
    Tab tab; tab.menu_input = &input;
    WidgetIdentities identities;
    AntiAimMenu menu(tab, s.registry, identities);
    auto* condition = static_cast<ComboBox*>(menu.find(0x9A000001u));
    auto* override = static_cast<Checkbox*>(menu.find(0x9A020001u));
    auto* yaw = static_cast<ComboBox*>(menu.find(0xF2D408F3u));
    auto* yaw_offset = static_cast<Slider*>(menu.find(0xFE49974Du));
    auto* body = static_cast<ComboBox*>(menu.find(0x4D6D88C6u));
    auto* body_offset = static_cast<Slider*>(menu.find(0x8DFD54BDu));
    check(!override->visible, "Global hides override");
    s.global.enabled.value = 1;
    yaw->set_value(1);
    *yaw_offset->value = 31;
    for (unsigned state = 1; state <= 7; ++state) {
        condition->set_value(state);
        check(override->visible, "condition exposes override");
        override->set_value(true);
        yaw->set_value(1);
        *yaw_offset->value = -int(state)*10;
        yaw->set_value(5);
        *yaw_offset->value = int(state)*11;
        body->set_value(3);
        *body_offset->value = int(state)*7;
        const auto effective = resolve_builder_config(s.global, s.config, s.extra, state);
        check(effective.global.yaw.value == 5, "runtime uses condition yaw");
        check(effective.config.yaw_offsets.value[1] == -int(state)*10, "mode offsets retained separately");
        check(effective.config.yaw_offsets.value[5] == int(state)*11, "runtime uses static offset");
        check(effective.config.body_yaw_offsets.value[3] == int(state)*7, "runtime uses body offset");
    }
    check(s.global.yaw.value == 1 && s.config.yaw_offsets.value[1] == 31, "condition editing preserves Global");
    for (unsigned state = 1; state <= 7; ++state) {
        condition->set_value(state);
        check(*yaw->value == 5 && *yaw_offset->value == int(state)*11, "switching restores edited cells");
        yaw->set_value(1);
        check(*yaw_offset->value == -int(state)*10, "switching yaw mode restores its own offset");
    }
    override->set_value(false);
    check(resolve_builder_config(s.global, s.config, s.extra, 7).config.yaw_offsets.value[1] == 31,
          "disabled override falls back to Global");
    check(resolve_builder_config(s.global, s.config, s.extra, 99).global.yaw.value == 1,
          "invalid condition falls back to Global");
    ConfigBytes bytes;
    check(serialize_config_registry(s.registry.descriptors, bytes), "builder serializes");
    Settings next;
    deserialize_config_registry(next.registry.descriptors, bytes, false);
    check(next.extra.builder_values[3].value == s.extra.builder_values[3].value, "mode array round trip");
    check(next.extra.override_global.value == s.extra.override_global.value, "overrides round trip");
    for (unsigned i = 0; i < 6; ++i)
        check(next.extra.builder_yaw_offsets[i].value == s.extra.builder_yaw_offsets[i].value, "all yaw offsets round trip");
    // The real category load calls the selector's callbacks before dependent controls.
    s.extra.condition.value = 3;
    tab.config_loaded();
    check(yaw->value == reinterpret_cast<std::uint32_t*>(&s.extra.builder_values[3].value[3]),
          "config reload rebinds selected condition");
    check(yaw_offset->value == &s.extra.builder_yaw_offsets[1].value[3], "reload rebinds mode offset");
    auto* modifier = static_cast<ComboBox*>(menu.find(0x177D7470u));
    auto* ways = static_cast<Slider*>(menu.find(0x9A00000Cu));
    modifier->set_value(5);
    check(ways->visible, "X-way exposes Ways");
    *ways->value = 7;
    check(resolve_builder_config(s.global, s.config, s.extra, 3).jitter_ways == 7,
          "runtime reads per-condition way count");
    yaw->set_value(0);
    check(!ways->visible, "yaw Off hides Ways");
    yaw->set_value(1);
    check(ways->visible, "enabling yaw restores Ways");
    modifier->set_value(6);
    check(!ways->visible, "Rotate hides Ways");
    condition->set_value(0);
    check(yaw_offset->value == &s.config.yaw_offsets.value[1], "Global rebinds stock cell");
    check(!find_config(s.registry.descriptors, 0x9A010001u), "Extended Yaw descriptor removed");
    // Corrupt loaded modes cannot index outside the stock offset arrays.
    s.extra.override_global.value[1] = 1;
    s.extra.builder_values[3].value[1] = 999;
    s.extra.builder_values[6].value[1] = -999;
    const auto clamped = resolve_builder_config(s.global, s.config, s.extra, 1);
    check(clamped.global.yaw.value == 5 && clamped.global.body_yaw.value == 0, "runtime clamps loaded modes");

    // Edge yaw / freestanding are global; per-state flags only disable them.
    {
        Settings e;
        e.config.edge_yaw.value = 1;
        e.config.freestanding.value = 1;
        auto on = resolve_builder_config(e.global, e.config, e.extra, 4);
        check(on.config.edge_yaw.value && on.config.freestanding.value, "state inherits global edge/freestanding");
        e.extra.builder_flags[0].value[4] = 1;
        e.extra.builder_flags[1].value[4] = 1;
        auto off = resolve_builder_config(e.global, e.config, e.extra, 4);
        check(!off.config.edge_yaw.value && !off.config.freestanding.value, "state flag disables edge/freestanding without Override");
        auto other = resolve_builder_config(e.global, e.config, e.extra, 2);
        check(other.config.edge_yaw.value && other.config.freestanding.value, "other states keep global edge/freestanding");
    }
    {
        DefensiveTriggerInputs input;
        check(defensive_triggers_met(0, input), "no triggers allows defensive angles immediately");
        check(!defensive_triggers_met(1, input), "On peek waits for Quick peek assist");
        input.peek_assist = true;
        check(defensive_triggers_met(1, input), "Quick peek assist alone passes On peek");
        check(!defensive_triggers_met(2, input), "Quick peek assist does not pass an unselected trigger");
        input.peek_assist = false;
        input.reload_pressed = true;
        check(defensive_triggers_met(3, input), "another selected trigger can pass while On peek waits");

        std::uint32_t flags = 0;
        check(!command_eligible({true, 0, 0, 0}, {}, {}, -1, {}, flags),
              "no regular or defensive angles stays ineligible");
        check(command_eligible({true, 0, 0, 0, true}, {}, {}, -1, {}, flags),
              "defensive angles are eligible with all regular angle modes off");
        check(!command_eligible({true, 0, 0, 0, true}, {0, 4}, {}, -1, {}, flags),
              "defensive-only angles honor the frame guard");
    }
    // Defensive anti-aim: Global defaults Off; per-condition Default/Off/Custom.
    {
        Settings d;
        check(!resolve_defensive_snap(d.extra, 0).enabled, "Global snap defaults Off");
        check(!resolve_defensive_snap(d.extra, 2).enabled, "condition Default follows Global Off");
        auto& v = d.extra.defensive_values;
        v[0].value[0] = 2; v[1].value[0] = 1; v[2].value[0] = -30; v[3].value[0] = 60;
        v[4].value[0] = 3; v[5].value[0] = 120;
        auto g = resolve_defensive_snap(d.extra, 4);
        check(g.enabled && g.pitch_mode == 1 && g.pitch_min == -30 && g.pitch_max == 60 &&
              g.yaw_mode == 3 && g.yaw_degree == 120, "non-overridden condition uses Global snap");
        d.extra.override_global.value[4] = 1;
        check(resolve_defensive_snap(d.extra, 4).yaw_degree == 120, "Default uses Global snap");
        v[0].value[4] = 1;
        check(!resolve_defensive_snap(d.extra, 4).enabled, "condition Off disables snap");
        v[0].value[4] = 2; v[4].value[4] = 1; v[5].value[4] = 999;
        auto c = resolve_defensive_snap(d.extra, 4);
        check(c.enabled && c.yaw_mode == 1 && c.yaw_degree == 360, "condition Custom, clamped");
        d.extra.override_global.value[4] = 0;
        check(resolve_defensive_snap(d.extra, 4).yaw_mode == 1, "condition snap ignores Override global");
        check(resolve_defensive_snap(d.extra, 5).yaw_mode == 1, "Air-crouching Default falls back to In-air");
        v[0].value[4] = 0;
        check(resolve_defensive_snap(d.extra, 5).yaw_mode == 3, "Air-crouching falls back to Global");
        v[0].value[4] = 2;
        MenuInput din; Tab dtab; dtab.menu_input = &din; WidgetIdentities dids;
        AntiAimMenu dmenu(dtab, d.registry, dids);
        auto* dcond = static_cast<ComboBox*>(dmenu.find(0x9A000001u));
        auto* mode = static_cast<ComboBox*>(dmenu.find(0x9A020050u));
        auto* dyaw = static_cast<ComboBox*>(dmenu.find(0x9A020054u));
        auto* degree = static_cast<Slider*>(dmenu.find(0x9A020055u));
        check(mode->options.size() == 2 && dyaw->visible && degree->visible, "Global Custom shows angles");
        dcond->set_value(4);
        check(mode->options.size() == 3 && degree->value == &v[5].value[4], "condition rebinds snap cells");
        mode->set_value(1);
        check(!dyaw->visible && !degree->visible, "Off hides snap angles");
        ConfigBytes snap_bytes;
        check(serialize_config_registry(d.registry.descriptors, snap_bytes), "snap serializes");
        Settings e;
        deserialize_config_registry(e.registry.descriptors, snap_bytes, false);
        for (unsigned i = 0; i < 6; ++i)
            check(e.extra.defensive_values[i].value == v[i].value, "snap arrays round trip");
    }
    // Modifier/body extras: per-condition with Global fallback, menu rebinding.
    {
        Settings x;
        auto& f = x.extra.builder_extra_flags;
        auto& n = x.extra.builder_extra_values;
        check(resolve_builder_extras(x.extra, 0).delay == 1, "delay defaults to 1");
        f[1].value[0] = 1; n[0].value[0] = -40; n[1].value[0] = 25;
        auto g = resolve_builder_config(x.global, x.config, x.extra, 3).extras;
        check(g.range && g.range_min == -40 && g.range_max == 25, "condition without override uses Global extras");
        x.extra.override_global.value[3] = 1;
        f[0].value[3] = 1; x.extra.builder_way_values[2].value[3] = 33; n[5].value[3] = 99;
        n[6].value[3] = 1; n[7].value[3] = -50; n[8].value[3] = 45;
        auto c = resolve_builder_config(x.global, x.config, x.extra, 3).extras;
        check(c.manual_ways && !c.range && c.ways[2] == 33 && c.delay == 17, "condition extras, clamped delay");
        check(c.body_side == 1 && c.body_left == -50 && c.body_right == 45, "side-based body values");
        MenuInput xin; Tab xtab; xtab.menu_input = &xin; WidgetIdentities xids;
        AntiAimMenu xmenu(xtab, x.registry, xids);
        auto* xcond = static_cast<ComboBox*>(xmenu.find(0x9A000001u));
        auto* manual_ways = static_cast<Checkbox*>(xmenu.find(0x9A020080u));
        auto* way3 = static_cast<Slider*>(xmenu.find(0x9A020092u));
        auto* delay = static_cast<Slider*>(xmenu.find(0x9A0200A5u));
        check(manual_ways->value == &f[0].value[0], "Global binds slot 0 extras");
        xcond->set_value(3);
        check(manual_ways->value == &f[0].value[3] && *way3->value == 33 && delay->value == &n[5].value[3],
              "condition rebinds extras");
        auto* xyaw = static_cast<ComboBox*>(xmenu.find(0xF2D408F3u));
        auto* xjit = static_cast<ComboBox*>(xmenu.find(0x177D7470u));
        xyaw->set_value(1);
        xjit->set_value(5);
        check(manual_ways->visible && way3->visible, "X-way + manual ways shows way sliders");
        xjit->set_value(2);
        check(!manual_ways->visible && !way3->visible, "non X-way hides manual ways");
        ConfigBytes xb;
        check(serialize_config_registry(x.registry.descriptors, xb), "extras serialize");
        Settings y;
        deserialize_config_registry(y.registry.descriptors, xb, false);
        check(y.extra.builder_way_values[2].value == x.extra.builder_way_values[2].value &&
              y.extra.builder_extra_flags[0].value == f[0].value &&
              y.extra.builder_extra_values[7].value == n[7].value, "extras round trip");
    }
    // Override global inherits Global on a state nobody configured yet, and
    // Freestanding body yaw only shows where solve_covered_body can actually run.
    {
        Settings z;
        z.global.pitch.value = 1;
        z.global.yaw.value = 1;
        z.global.body_yaw.value = 2;
        z.config.yaw_offsets.value[1] = 17;
        MenuInput zin; Tab ztab; ztab.menu_input = &zin; WidgetIdentities zids;
        AntiAimMenu zmenu(ztab, z.registry, zids);
        auto* zcond = static_cast<ComboBox*>(zmenu.find(0x9A000001u));
        auto* zover = static_cast<Checkbox*>(zmenu.find(0x9A020001u));
        zcond->set_value(4);
        zover->set_value(true);
        const auto seeded = resolve_builder_config(z.global, z.config, z.extra, 4);
        check(seeded.global.pitch.value == 1 && seeded.global.yaw.value == 1 &&
              seeded.global.body_yaw.value == 2 && seeded.config.yaw_offsets.value[1] == 17,
              "first override inherits Global instead of turning every mode Off");
        zcond->set_value(5);
        z.extra.builder_values[3].value[5] = 5;
        zover->set_value(true);
        check(resolve_builder_config(z.global, z.config, z.extra, 5).global.yaw.value == 5,
              "override leaves an already configured state alone");

        auto* zbase = static_cast<ComboBox*>(zmenu.find(0x1D43759Bu));
        auto* zbody = static_cast<ComboBox*>(zmenu.find(0x4D6D88C6u));
        auto* zfree = static_cast<Checkbox*>(zmenu.find(0x2716923Fu));
        zbody->set_value(2);
        zbase->set_value(1);
        check(zfree->visible, "At targets shows freestanding body yaw");
        zbase->set_value(0);
        check(!zfree->visible, "Local view hides freestanding body yaw");
        zbase->set_value(1);
        zbody->set_value(0);
        check(!zfree->visible, "body yaw Off hides freestanding body yaw");
    }
    std::puts("PASS: builder conditions, isolated menu edits, Global fallback, config reload and persistence");
}
