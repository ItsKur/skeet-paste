# Config registration & formats (verified 2026-11-29 unless noted)

## Registration (non-obvious, caused KB-002)
- A menu control binds to a config *descriptor by hash*; `menu_detail::descriptor` (`src/menu/bound_menu_controls.cpp`) throws if the hash isn't registered when the menu's `require_settings` runs.
- Descriptors must be registered by startup initializers in `src/client/config_initializers.cpp` (and `global_config_initializers.cpp`). `rage/settings.cpp` init functions are dead code.
- Checklist for a new setting: (1) hash chosen, unique; (2) registered in a running initializer; (3) `.cpp` listed in `cmake/client-sources.cmake`; (4) menu binds after registration; (5) save→load round-trip works (`tests/menu_persistence_test.cpp` pattern).
- Note from memory: arbitrary `bind_initializer` identities are not dispatched; only the existing initializer entries run (Historical, unverified this session).

## Lua-created controls (Verified 2026-12-01, `ed6627e`+wip)
- `ui.new_*` resolves its first two arguments against *existing* menu tabs and categories by name (`UiModule::parse_target`, `src/script/ui_module.cpp`); an unknown tab or category is an argument error. Scripts therefore use the stock `Lua` tab, whose categories are `A` and `B` (`src/menu/root_menu.cpp`, `RootLuaTab`).
- The descriptor hash is taken from the concatenation tab + category + label, so **two controls in the same category may not share a label** — the second one silently binds to the first one's value. Caught in practice by `tests/lua/skeet_stub.lua`, which asserts on duplicates.
- A label beginning with `\n` is blanked (the control renders without text), and the newline still counts toward the hash.
- Script descriptors are created on the fly (`initialize_boolean_config` and friends), so they need no entry in `config_initializers.cpp`.

## Storage layer
`src/config_storage/` — blob_value, config_stream_view, named_storage, native_blob(_owner), owner, preserved, presets, preset_runtime, registry_binding, settings_capture, settings_owner, settings_persistence, storage. Headers: `include/skeet/config_storage/`. Old configs with removed settings still load; unknown/ignored values are tolerated (Expected; see `RESOLVER_SETTINGS.md`).
Menu persistence also depends on the Windows registry binding (`registry_binding.cpp`); a recent commit "restore REG_SZ menu settings" (7a6748c) touched startup for that.

Tile drags previously changed the grid without triggering a settings write. `MenuWindow::finish_resize` now commits changed tile positions and sizes on release. Capture and startup restore share the existing 17-category slot mapping, including separate slots for Anti-aimbot angles and Fake lag. Verified offline (2026-11-20, `aaed1c0+wip`) by `skeet_persist_trigger_tests` and `skeet_menu_persistence_tests`. A live restart remains unverified.

## Export stream format (Historical, from memory `neverlose-config-format`; not re-verified)
Skeet export = base64 of: magic `600DC0DE`, version 2, mask `92CA5DF1`, records `{u16 size, u8 type, u8 pad, u32 hash}`; weapon groups are type-12 blobs holding nested streams; hashes in `src/rage/group_storage.cpp`, enable flags in `rage_clipboard.hpp`.
Converter: `configs/kizaru_from_neverlose.py` (reads a Neverlose cfg: base64 msgpack with djb2-hashed keys → produces `configs/kizaru.txt`). Full decoding notes: memory file `neverlose-config-format`.

## Validating a config issue
Use skill `config-validation`. Primary evidence = the round-trip test and the throw site, not the docs.
