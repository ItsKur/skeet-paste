#pragma once
#include "skeet/config.hpp"

namespace skeet::anti_aim {

// Additional anti-aim controls that are native to this hook rather than part of
// the recovered image. They live in their own registry-backed struct so the
// offset-documented native Config/OtherGlobalSettings stay untouched, and are
// registered through the ordinary configuration registry so they persist and
// load like every other setting. Hashes occupy a private 0x9A0xxxxx range that
// does not collide with any recovered native descriptor.
struct AntiAimExtraSettings {
    // --- "Anti-aimbot angles" general extras ---
    IntegerConfig condition;          // 0x9A000001 builder state selector
    BooleanArrayConfig override_global; // 0x9A020001 per-condition override
    HotkeyConfig inverter_key;        // 0x9A000003
    HotkeyConfig manual_left_key;     // 0x9A000004
    HotkeyConfig manual_right_key;    // 0x9A000005
    HotkeyConfig manual_back_key;     // 0x9A000006
    HotkeyConfig manual_forward_key;  // 0x9A000007
    HotkeyConfig manual_reset_key;    // 0x9A000008
    IntegerConfig safe_head;          // 0x9A000009
    BooleanConfig anti_backstab;      // 0x9A00000A
    IntegerConfig jitter_ways;        // 0x9A00000C
    BooleanConfig on_use_aa;          // 0x9A00000B
    BooleanConfig static_manual_yaw;  // 0x9A000013 manual yaw ignores modifiers/body jitter
    HotkeyConfig edge_yaw_key;        // 0x9A000014 gates stock Edge yaw (default always on)
    BooleanConfig warmup_aa;          // 0x9A000015 no body yaw during warmup

    // Each column stores one setting for all nine condition slots. Slot zero is
    // reserved; Global continues to use the stock descriptors for compatibility.
    std::array<IntegerArrayConfig, 9> builder_values; // 0x9A020010..18
    std::array<BooleanArrayConfig, 3> builder_flags;  // 0x9A020020..22
    std::array<IntegerArrayConfig, 6> builder_yaw_offsets; // 0x9A020030..35
    std::array<IntegerArrayConfig, 4> builder_body_offsets; // 0x9A020040..43

    // --- "Other" exploits: Defensive snap + LC breaker ---
    BooleanConfig defensive_snap;       // 0x9A01000D
    HotkeyConfig defensive_snap_key;    // 0x9A01000E
    IntegerConfig lc_breaker;           // 0x9A01000F bitmask multiselect
    BooleanConfig defensive_ping_safe;  // 0x9A010010
    BooleanConfig defensive_on_shot;    // 0x9A010011 allow with on shot anti-aim
    // 0x9A010019 global trigger bitmask (none = always): 1 on peek, 2 on reload,
    // 4 on hit, 8 if lower, 16 if higher, 32 hideshots.
    IntegerConfig defensive_triggers;

    // --- "Other": LBY breaker (port of "LBY Breaker for GS") ---
    BooleanConfig lby_breaker;              // 0x9A010012
    HotkeyConfig lby_breaker_key;           // 0x9A010013 (default always on)
    HotkeyConfig lby_inverter_key;          // 0x9A010014 desync side
    IntegerConfig lby_desync;               // 0x9A010015 0..65, default 63
    HotkeyConfig lby_roll_key;              // 0x9A010016 roll enable
    HotkeyConfig lby_roll_inverter_key;     // 0x9A010017 roll side
    IntegerConfig lby_roll;                 // 0x9A010018 -50..50 (clamped to 45 on send)

    // Per-condition defensive snap, one column per setting, slot 0 = Global:
    // [0] mode (0 Default, 1 Off, 2 Custom), [1] pitch mode (None/Switch/Random/Spin),
    // [2] pitch min, [3] pitch max, [4] yaw mode (None/Switch/Random/Spin),
    // [5] yaw degree (0..360).
    std::array<IntegerArrayConfig, 6> defensive_values; // 0x9A020050..55

    // Per-condition modifier/body extras, slot 0 = Global.
    // Flags 0x9A020080..83: manual ways, range, add yaw, relative X-way.
    std::array<BooleanArrayConfig, 4> builder_extra_flags;
    // Way values 0x9A020090..97 (one column per way, eight ways).
    std::array<IntegerArrayConfig, 8> builder_way_values;
    // Numbers 0x9A0200A0..A8: range min, range max, add left, add right,
    // irregularity (0..100), delay tick (1..17; 15 RS, 16 RL, 17 AB),
    // body side mode (0 Default, 1 Side-based, 2 Auto), body left, body right.
    std::array<IntegerArrayConfig, 9> builder_extra_values;
};

// Registers every descriptor above into the configuration registry (and each
// hotkey into the hotkey registry) with its default value. Safe to call once,
// during the same startup phase that registers the recovered anti-aim globals.
void initialize_anti_aim_extra_settings(ConfigRegistries&, AntiAimExtraSettings&) noexcept;

} // namespace skeet::anti_aim
