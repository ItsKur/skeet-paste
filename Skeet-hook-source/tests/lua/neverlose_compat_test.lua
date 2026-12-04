local function read(path)
    local file = assert(io.open(path))
    local contents = file:read("*a")
    file:close()
    return contents
end
local function embedded_lua(path)
    return assert(read(path):match('R"lua%((.*)%)lua"'))
end

package.preload.vector = assert(loadstring(embedded_lua("src/script/vector.cpp")))
local rect, now, native_events, errors = nil, 1, {}, {}
client = {
    log = print,
    get_game_directory = function() return "C:/Example/CSGO" end,
    screen_size = function() return 1920, 1080 end,
    set_event_callback = function(name, callback)
        native_events[name] = native_events[name] or {}
        table.insert(native_events[name], callback)
    end,
    error_log = function(message) errors[#errors + 1] = message end,
}
renderer = {rectangle = function(...) rect = {...} end, measure_text = function(_, s) return #s * 6, 12 end,
    circle = function() end, circle_outline = function() end}
globals = {realtime = function() return now end, tickinterval = function() return 1 / 64 end}
entity = {
    get_local_player = function() return 3 end,
    get_prop = function(index, key)
        assert(index == 3 and key == "m_vecOrigin")
        return 1, 2, 3
    end,
    is_alive = function(index) return index == 3 end,
}
local values, ui_callbacks = {}, {}
local skeet_aa = {
    ["AA/Anti-aimbot angles/Enabled"] = {"aa enabled"}, ["AA/Anti-aimbot angles/Pitch"] = {"pitch"},
    ["AA/Anti-aimbot angles/Yaw base"] = {"yaw base"}, ["AA/Anti-aimbot angles/Yaw"] = {"yaw", "yaw offset"},
    ["AA/Anti-aimbot angles/Yaw jitter"] = {"jitter", "jitter offset"},
    ["AA/Anti-aimbot angles/Body yaw"] = {"body", "body offset"},
    ["AA/Anti-aimbot angles/Freestanding body yaw"] = {"fs body"},
    ["AA/Anti-aimbot angles/Freestanding"] = {"fs", "fs key"}, ["AA/Anti-aimbot angles/Roll"] = {"roll"},
    ["AA/Fake lag/Limit"] = {"fl limit"}, ["RAGE/Other/Duck peek assist"] = {"duck key"},
}
ui = {
    new_checkbox = function(tab, group, label)
        assert(tab == "Lua" and group == "B")
        -- an over-long group path falls back to the bare label (native limit: 123 bytes)
        assert(label == "Demo / Options / Enabled" or label == "Enabled" or label:find("Fancy", 1, true))
        values[#values + 1] = false
        return #values
    end,
    new_button = function(tab, group, label, callback)
        assert(type(callback) == "function")
        return "button"
    end,
    new_listbox = function(tab, group, label, options)
        assert(tab == "Lua" and group == "B" and label == "Demo / Options / Mode")
        assert(options[1] == "One" and options[2] == "Two")
        values[#values + 1] = 0
        return #values
    end,
    new_label = function(tab, group, label)
        assert(tab == "Lua" and group == "B" and label == "Demo")
        return "title"
    end,
    update = function(_, options) assert(options[1] == "Three") end,
    get = function(ref) return values[ref] end,
    set = function(ref, value)
        values[ref] = value
        if ui_callbacks[ref] then ui_callbacks[ref]() end
    end,
    set_callback = function(ref, callback) ui_callbacks[ref] = callback end,
    reference = function(tab, category, name)
        if tab == "AA" or tab == "RAGE" then
            local refs = skeet_aa[tab .. "/" .. category .. "/" .. name]
            if not refs then error("not found") end
            return unpack(refs)
        end
        if tab == "Visuals" and name == "Force third person (alive)" then return "tp", "tp key" end
        assert(tab == "Misc")
        if category == "Movement" and name == "Air Duck" then return "air duck" end
        if category == "Movement" and name == "Standalone quick stop" then return "air duck" end
        if category == "Movement" then error("not found") end
        if category == "Settings" and name == "Menu color" then return "color" end
        if category == "Settings" and name == "DPI scale" then return "dpi" end
        error("unexpected reference: " .. category .. " / " .. name)
    end,
    type = function(ref)
        assert(ref == "air duck")
        return "combobox"
    end,
    is_menu_open = function() return true end,
    set_visible = function(ref, visible) values["visible:" .. tostring(ref)] = visible end,
    menu_position = function() return 10, 20 end,
    menu_size = function() return 800, 600 end,
}
values["air duck"], values.dpi = "Off", "125%"
for ref, value in pairs({["aa enabled"] = false, pitch = "Off", ["yaw base"] = "Local view", yaw = "180",
        ["yaw offset"] = 0, jitter = "Off", ["jitter offset"] = 0, body = "Off", ["body offset"] = 0,
        ["fs body"] = false, fs = false, ["fs key"] = {false, 1}, roll = 0, ["fl limit"] = 14,
        ["duck key"] = {true, 1}}) do
    values[ref] = value
end
local hotkey_modes = {["Always on"] = 0, ["On hotkey"] = 1}
local base_get = ui.get
ui.get = function(ref)
    if ref == "color" then return 32, 64, 128, 255 end
    if type(values[ref]) == "table" then return unpack(values[ref]) end
    return base_get(ref)
end
local base_set = ui.set
ui.set = function(ref, value)
    if type(values[ref]) == "table" then
        values[ref] = {value == "Always on", hotkey_modes[value]}
        return
    end
    return base_set(ref, value)
end
local adapter = embedded_lua("src/script/neverlose_compat.inc")
local before, after = read("src/script/compat.cpp"):match('R"lua%((.-)%)lua".-R"lua%((.*)%)lua"')
local persisted, writes, flushes = {}, 0, 0
panorama, plist = {}, {}
database = {
    read = function(key) return persisted[key] end,
    write = function(key, value)
        persisted[key] = value
        writes = writes + 1
    end,
    flush = function() flushes = flushes + 1 end,
}
local runtime = assert(loadstring(before .. adapter .. after))()

local script = assert(loadstring([[
    require("neverlose").install()
    assert(_G.ui == ui)
    assert(rawget(getfenv(1), "ffi"), "Neverlose scripts get ffi without require")
    local ctx = new_class()
    local definition = {value = 7, read = function(self) return self.value end}
    ctx:struct("feature")(definition)
    assert(ctx.feature:read() == 7)
    assert(new_class().feature == nil)
    local enabled = ui.create("Demo", "Options"):switch("Enabled", true)
    assert(enabled:get())
    assert(enabled:name() == "Enabled" and enabled:parent():name() == "Options")
    assert(enabled:type() == "switch")
    local count = 0
    local function a(control)
        assert(control == enabled)
        count = count + 1
    end
    local function b() count = count + 2 end
    enabled:set_callback(a, true)
    enabled:set_callback(b)
    enabled:set(false)
    assert(count == 4)
    enabled:unset_callback(a)
    enabled:set(false)
    assert(count == 6)
    assert(not enabled:get())
    ui.create("Demo", ("Long"):rep(40)):switch("Enabled")
    ui.create("Demo", "Options"):button("Apply")
    local list = ui.create("Demo", "Options"):list("Mode", "One", "Two")
    assert(list:get() == 1 and list:list()[2] == "Two")
    list:set("Two")
    assert(list:get() == 2)
    list:set(nil)
    assert(list:get() == 2)
    list:set(2)
    assert(list:get() == 2)
    list:update({"Three"})
    assert(list:get() == 1 and list:list()[1] == "Three")
    local fancy = ui.create("Demo", "Options"):switch("\v\f<gear>\r  Fancy \aFF0000FFred")
    fancy:create():switch("Fancy sub")
    local second = ui.create("Second", "Group##id")
    second:switch("Fancy second")
    for row = 1, 25 do second:switch("Fancy row " .. row) end
    assert(type(second) == "userdata" and type(color()) == "userdata" and color().__name == "sol.ImColor")
    ui.sidebar("Demo")
    ui.sidebar("Updated title")
    local movement = ui.find("Miscellaneous", "Main", "Movement", "Air Duck")
    assert(movement:type() == "combo" and movement:get() == "Off")
    assert(movement:parent():name() == "Movement")
    assert(ui.find("Miscellaneous", "Main", "Movement", "Quick Stop"):type() == "combo")
    assert(ui.find("Miscellaneous", "Main", "Movement", "Missing Control"):type() == "detached")
    assert(ui.find("Aimbot", "Anti Aim"):parent():name() == "Aimbot")
    assert(ui.get_style("Link Active"):to_hex() == "204080ff")
    assert(color("#204080"):to_hex() == "204080ff")
    assert(render.get_scale(2) == 2.5)
    assert(to_ticks(0.5) == 32 and to_time(32) == 0.5)
    local player = entity.get_local_player()
    assert(player:is_alive() and player == entity.get_local_player())
    assert(player.m_vecOrigin.z == 3)
    assert(render.screen_size().x == 1920)
    render.rect(vector(10, 20), vector(40, 60), color(128, 200))
    local calls = {}
    local function removed() error("removed callback ran") end
    local function first(...)
        assert(select("#", ...) == 0)
        calls[#calls + 1] = 1
        events.render:unset(removed)
        error("expected error")
    end
    events.render:set(first)
    events.render:set(first)
    events.render:set(removed)
    events.render:set(function() calls[#calls + 1] = 2 end)
    -- NL Event semantics: callable toggle/count, script :call, native-only :call ignored.
    local got = {}
    local function on_custom(a, b) got[#got + 1] = a + b end
    assert(events.my_event() == 0)
    events.my_event(on_custom)
    assert(events.my_event() == 1)
    events.my_event:call(1, 2)
    events.my_event(on_custom) -- toggles off
    events.my_event:call(5, 5)
    events.my_event(on_custom, true)
    events.my_event(on_custom, true)
    assert(events.my_event() == 1)
    events.my_event:call(3, 4)
    events.my_event(on_custom, false)
    assert(events.my_event() == 0 and got[1] == 3 and got[2] == 7 and got[3] == nil)
    events.my_event:set(function() error("raised") end)
    assert(not pcall(events.my_event.call, events.my_event))
    events.render:call() -- native-only: must not run `removed` or `first`
    assert(#calls == 0)
    return calls, function() return globals.realtime end
]]))
local calls, read_clock = script()
assert(type(globals.realtime) == "function" and ui.create == nil and new_class == nil and db == nil)
assert(table.concat(rect, ",") == "10,20,30,40,128,128,128,200")
-- Script controls are hidden in the skeet menu and drawn in the script's own window.
assert(values["visible:1"] == false)
local texts, keys = {}, {[1] = true}
renderer.text = function(...) texts[select(-1, ...)] = true end
client.key_state = function(vk) return keys[vk] == true end
ui.mouse_position = function() return 1000, 115 end
assert(#native_events.paint_ui == 2) -- the window first, then the script render
assert(values[1] == false)
local blocks = {}
client.block_mouse = function(...) blocks[#blocks + 1] = {...} end
native_events.paint_ui[1]() -- default spot is right of the menu; (1000, 115) is the first row
assert(values[1] == true, "clicking the switch row toggles it")
-- No click-through: the window rect plus the band under it is registered every frame.
assert(blocks[1] and blocks[1][1] == 822 and blocks[1][2] == 20 and blocks[1][4] == 540 + 90, "window blocks clicks")
assert(texts["Updated title"] and texts["Options"] and not texts["Movement"])
-- The \f<gear> icon is drawn as a texture, so the run after it keeps its spacing.
assert(texts["  Fancy "] and texts["red"] and not texts["Fancy sub"], "colour runs drawn; gear group stays in its popup")
assert(not texts["Fancy second"])
keys[1] = false
native_events.paint_ui[1]()
ui.mouse_position = function() return 842, 125 end -- second sidebar entry
keys[1] = true
native_events.paint_ui[1]()
texts = {}
native_events.paint_ui[1]()
assert(texts["Fancy second"] and not texts["Options"], "clicking a sidebar tab switches the page")
assert(texts["Group"] and not texts["Group##id"], "## identifiers are hidden")
assert(texts["Fancy row 5"] and not texts["Fancy row 25"], "rows past the fixed window height wait for scrolling")
keys[1] = false
native_events.paint_ui[1]()
ui.mouse_position = function() return 1520, 70 end -- scrollbar track at the window's right edge
keys[1] = true
native_events.paint_ui[1]()
ui.mouse_position = function() return 1520, 600 end -- drag past the bottom
native_events.paint_ui[1]()
texts = {}
native_events.paint_ui[1]()
assert(texts["Fancy row 25"] and not texts["Fancy row 1"], "dragging the scrollbar scrolls the page")
keys[1] = false
native_events.paint_ui[1]() -- still held: no second toggle
assert(values[1] == true)
assert(read_clock() == 1)
now = 2
assert(read_clock() == 2)
assert(#native_events.paint_ui == 2) -- the script window, then the script's render
native_events.paint_ui[2](42)
assert(table.concat(calls, ",") == "1,2")
assert(#errors == 1 and errors[1]:find("expected error", 1, true))

package.path = "tests/lua/?.lua;" .. package.path
local name = "neverlose_scripts/demo.overlay"
local key = "neverlose:" .. name
persisted[key] = {config = {count = 7}, stats = false, obsolete = true}
local ok, read_library = runtime[3](name)
assert(ok and type(globals.realtime) == "function" and ui.create == nil)
local library = read_library()
assert(library.clock == now and library.menu_api == "function")
assert(library.db.config.count == 7 and library.db.stats == false)
library.db.config.count = 8
library.db.obsolete = nil
assert(writes == 0)
runtime[2]()
assert(writes == 1 and flushes == 1)
assert(persisted[key].config.count == 8 and persisted[key].obsolete == nil)
assert(read_library() == library)
local _, second_script = runtime[3](name)
assert(second_script() ~= library and second_script().db.config.count == 8)

local ffi = require("ffi")
local signature, executed, delayed = nil, {}, nil
client.find_signature = function(module, pattern)
    signature = {module = module, pattern = pattern}
    return ffi.cast("uint8_t*", ffi.cast("uintptr_t", 0x10000000))
end
client.exec = function(...) executed[#executed + 1] = table.concat({...}, " ") end
client.delay_call = function(delay, callback, ...) delayed = {delay, callback, ...} end
client.create_interface = function(module, name) return module .. "/" .. name end
client.trace_line = function(skip, x1, y1, z1, x2, y2, z2)
    assert(skip == 3 and x1 == 0 and y1 == 0 and z1 == 0)
    assert(x2 == 100 and y2 == 0 and z2 == 200)
    return 0.5, 7
end
client.trace_bullet = function(source, x1, y1, z1, x2, y2, z2)
    assert(source == 3 and x2 == 10)
    return 7, 42
end

-- A fake GetAllClasses chain exercises the receive-table walker offline.
local keepalive = {}
local function keep(value)
    keepalive[#keepalive + 1] = value
    return value
end
local function text(value) return keep(ffi.new("char[?]", #value + 1, value)) end
local function recv_table(name, props)
    local storage = keep(ffi.new("nl_recv_prop[?]", math.max(1, #props)))
    for index, prop in ipairs(props) do
        storage[index - 1].name = text(prop[1])
        storage[index - 1].offset = prop[2]
        if prop[3] then
            storage[index - 1].type = 6
            storage[index - 1].data_table = prop[3]
        end
    end
    return keep(ffi.new("nl_recv_table", {properties = storage, property_count = #props,
                                          name = text(name)}))
end
rawset(_G, "vtable_bind", function(module, interface, index, signature_type)
    assert(module == "client.dll" and interface == "VClient018" and index == 8)
    assert(signature_type:find("nl_client_class", 1, true))
    return function()
        local collision = recv_table("DT_Collision", {{"m_vecMins", 8}})
        local base = recv_table("DT_Baseclass", {{"m_vecMins", 0}})
        local entity_table = recv_table("DT_BaseEntity", {
            {"m_iHealth", 0x100},
            {"baseclass", 0, base},
            {"m_Collision", 0x40, collision},
        })
        local root = recv_table("DT_CSPlayer", {{"baseentity", 0, entity_table}})
        return keep(ffi.new("nl_client_class", {network_name = text("CCSPlayer"),
                                                table = root}))
    end
end)

rawset(_G, "vtable_thunk", function(index) return "thunk " .. index end)

local utils_script = assert(loadstring([[
    require("neverlose").install()
    assert(utils.get_vfunc(3, "void*(__thiscall*)(void*)") == "thunk 3")
    assert(utils.create_interface("client.dll", "VClient018") == "client.dll/VClient018")
    utils.console_exec("cl_drawhud_force_radar 0")
    utils.execute_after(0.25, print, 1)
    assert(utils.net_channel() == nil)
    local found = utils.opcode_scan("client.dll", "8D 81 ? ? 50")
    assert(found ~= nil)
    local trace = utils.trace_line(vector(0, 0, 0), vector(100, 0, 200), {index = 3})
    assert(trace.fraction == 0.5 and trace.entity:get_index() == 7)
    assert(trace.end_pos.x == 50 and trace.end_pos.z == 100)
    local damage, bullet = utils.trace_bullet({index = 3}, vector(0, 0, 0), vector(10, 0, 0))
    assert(damage == 42 and bullet.entity:get_index() == 7)
    assert(utils.get_netvar_offset("DT_BaseEntity", "m_vecMins") == 0x48)
    assert(utils.get_netvar_offset("DT_BaseEntity", "m_iHealth") == 0x100)
    assert(utils.get_netvar_offset("DT_BaseEntity", "m_missing") == nil)
    assert(common.get_date("%Y"):match("^%d%d%d%d$"))
    assert(common.get_username() == "player")
    assert(cvar.r_aspectratio:float() == 1.5)
    cvar.r_aspectratio:float(2)
    cvar.r_aspectratio:float(3, true)
    assert(cvar.r_aspectratio:float() == 3 and cvar.r_aspectratio:get_float() == 3)
    cvar.snd_restart:call("now")
    assert(cvar.missing_cvar == nil)
    local now = common.get_system_time()
    assert(now.year >= 2000 and now.hours and now.minutes and now.milliseconds == 123)
    assert(common.is_in_thirdperson() == true)
    common.add_notify("Config", "loaded")
    assert(notified == "Config: loaded")
]]))
values.tp, values["tp key"] = true, true
local aspect = {value = 1.5, sets = {}}
function aspect:get_float() return self.value end
function aspect:set_float(v) self.sets[#self.sets + 1] = "set"; self.value = v end
function aspect:set_raw_float(v) self.sets[#self.sets + 1] = "raw"; self.value = v end
local restarted
cvar = {name = {get_string = function() return "player" end}, r_aspectratio = aspect,
    snd_restart = {invoke_callback = function(self, arg) restarted = arg end}}
client.system_time = function() return 1, 2, 3, 123 end
client.log = function(text) notified = text end
utils_script()
assert(signature.module == "client.dll")
assert(signature.pattern == "\141\129\204\204\080")
assert(executed[1] == "cl_drawhud_force_radar 0")
assert(delayed[1] == 0.25 and delayed[3] == 1)
assert(aspect.sets[1] == "set" and aspect.sets[2] == "raw" and restarted == "now")
print("== neverlose utils passed")

local events_script = assert(loadstring([[
    require("neverlose").install()
    local seen = {}
    events.createmove:set(function(cmd)
        assert(cmd.in_jump == true and cmd.in_duck == false and cmd.send_packet == true)
        assert(cmd.choked_commands == 2 and cmd.forwardmove == 450)
        cmd.view_angles.y = 90
        cmd.in_duck, cmd.send_packet = true, false
        rage.antiaim:override_hidden_yaw_offset(90)
        rage.antiaim:override_hidden_pitch(-89)
    end)
    rage.antiaim:override_hidden_pitch(45) -- outside createmove: ignored
    events.aim_fire:set(function(shot) seen.fire = shot end)
    events.aim_ack:set(function(shot) seen[#seen + 1] = shot end)
    events.console_input:set(function(text) return text ~= "blocked" end)
    events.round_freeze_end:set(function(e) seen.freeze = e.userid end)
    local air = ui.find("Miscellaneous", "Main", "Movement", "Air Duck")
    air:override("On")
    assert(air:get() == "On" and air:get_override() == "On")
    air:override()
    assert(air:get() == "Off" and air:get_override() == nil)
    local limit = ui.find("Aimbot", "Anti Aim", "Fake Lag", "Limit")
    assert(limit == ui.find("Aimbot", "Anti Aim", "Fake Lag", "Limit") and limit:name() == "Limit")
    local changed = 0
    limit:set_callback(function() changed = changed + 1 end)
    limit:override(14)
    assert(limit:get() == 14 and limit:get_override() == 14 and changed == 1)
    limit:override()
    assert(limit:get() == 14 and changed == 2)
    local function find(...) return ui.find("Aimbot", "Anti Aim", ...) end
    assert(find("Angles", "Yaw") == find("Angles", "Yaw") and find("Angles", "Yaw"):get() == "Backward")
    assert(find("Angles", "Body Yaw"):get() == false and find("Angles", "Body Yaw", "Left Limit"):get() == 60)
    find("Angles", "Enabled"):override(true)
    find("Angles", "Pitch"):override("Down")
    find("Angles", "Yaw", "Base"):override("At Target")
    find("Angles", "Yaw"):override("Static")
    find("Angles", "Yaw", "Offset"):override(12)
    find("Angles", "Yaw Modifier"):override("Center")
    find("Angles", "Yaw Modifier", "Offset"):override(40)
    find("Angles", "Body Yaw"):override(true)
    find("Angles", "Body Yaw", "Options"):override({"Avoid Overlap", "Jitter"})
    find("Angles", "Body Yaw", "Inverter"):override(true)
    find("Angles", "Body Yaw", "Right Limit"):override(45)
    find("Angles", "Body Yaw", "Freestanding"):override("Peek Real")
    find("Angles", "Freestanding"):override(true)
    find("Angles", "Extended Angles"):override(true)
    find("Angles", "Extended Angles", "Extended Roll"):override(80)
    seen.fake_duck = find("Misc", "Fake Duck"):get()
    seen.unmapped, seen.freestanding = find("Angles", "Unknown"), find("Angles", "Freestanding")
    return seen
]]))
local seen = events_script()
assert(values["aa enabled"] == true and values.pitch == "Down" and values["yaw base"] == "At targets")
assert(values.yaw == "Static" and values["yaw offset"] == 12)
assert(values.jitter == "Center" and values["jitter offset"] == 40)
assert(values.body == "Jitter" and values["body offset"] == -45 and values["fs body"] == true)
assert(values.fs == true and values["fs key"][1] == true and values["fs key"][2] == 0 and values.roll == 45)
assert(seen.fake_duck == true and seen.unmapped:get() == nil)
seen.freestanding:override()
assert(values.fs == false and values["fs key"][1] == false and values["fs key"][2] == 1)
local cmd = {in_jump = 1, in_duck = 0, allow_send_packet = true, chokedcommands = 2, forwardmove = 450,
             pitch = 10, yaw = 20, roll = 0}
native_events.setup_command[1](cmd)
assert(cmd.yaw == 90 and cmd.pitch == 10 and cmd.in_duck == 1 and cmd.allow_send_packet == false)
assert(cmd.hidden_yaw == 90 and cmd.override_hidden_yaw == true)
assert(cmd.hidden_pitch == -89 and cmd.override_hidden_pitch == true)
native_events.aim_fire[1]({id = 5, target = 4, damage = 90, hit_chance = 70, hitgroup = 1, backtrack = 2,
                           x = 1, y = 2, z = 3})
assert(seen.fire.hitchance == 70 and seen.fire.target:get_index() == 4 and seen.fire.aim.z == 3)
native_events.aim_miss[1]({id = 5, target = 4, hit_chance = 70, hitgroup = 1, reason = "?"})
assert(seen[1].state == "correction" and seen[1].wanted_damage == 90 and seen[1].damage == 0)
native_events.aim_hit[1]({id = 6, target = 4, hit_chance = 60, hitgroup = 2, damage = 40})
assert(seen[2].state == nil and seen[2].damage == 40 and seen[2].hitgroup == 2)
assert(native_events.console_input[1]("blocked") == true and native_events.console_input[1]("ok") == false)
native_events.round_freeze_end[1]({userid = 9})
assert(seen.freeze == 9)
print("== neverlose events passed")

-- API gaps found by the reference library corpus (tests/lua/neverlose_corpus_test.lua).
local drawn, keys_down, frame, sim_time, unset = {}, {}, 1, 1, {}
renderer.gradient = function(...) drawn[#drawn + 1] = {...} end
renderer.load_png = function(_, w, h) return 77, w, h end
renderer.texture = function(id, x, y, w, h) drawn.texture = {id, w, h} end
client.key_state = function(vk) return keys_down[vk] == true end
client.unset_event_callback = function(name, callback) unset[#unset + 1] = name end
globals.framecount = function() return frame end
entity.get_classname = function() return "CCSPlayer" end
entity.get_all = function(class) assert(class == "CPlantedC4") return {7} end
local base_prop = entity.get_prop
entity.get_prop = function(index, key)
    if key == "m_flSimulationTime" then return sim_time end
    return base_prop(index, key)
end
local gaps = assert(loadstring([[
    require("neverlose").install()
    local red, blue = color(255, 0, 0), color(0, 0, 255)
    render.gradient(vector(10, 0), vector(0, 5), red, blue, red, blue) -- negative width swaps sides
    render.gradient(vector(0, 0), vector(4, 4), red, red, blue, blue)
    local png = "\137PNG\r\n\26\n" .. ("\0"):rep(8) .. "\0\0\0\32\0\0\0\16"
    local image = render.load_image(png)
    render.texture(image, vector(0, 0))
    local chained = new_class():struct("a")({value = 3}):struct("b")({read = function(self) return self.a.value end})
    assert(chained.b:read() == 3)
    assert(math.clamp(5, 0, 2) == 2 and math.normalize_yaw(270) == -90 and math.lerp(0, 10, 0.5) == 5)
    assert(table.unpack({1, 2})== 1 and math.floor(1.5) == 1)
    local bombs = entity.get_entities("CPlantedC4")
    assert(bombs[1]:get_index() == 7 and bombs[1]:is_player())
    events.render:set(function() end)
    return image, bombs[1]
]]))
local image, player = gaps()
assert(image.width == 32 and image.height == 16 and drawn.texture[1] == 77 and drawn.texture[2] == 32)
assert(drawn[1][1] == 0 and drawn[1][3] == 10 and drawn[1][5] == 0 and drawn[1][7] == 255 and drawn[1][13] == true)
assert(drawn[2][5] == 255 and drawn[2][11] == 255 and drawn[2][13] == false)
local common = getfenv(gaps).common
assert(not common.is_button_released(1))
keys_down[1] = true; frame = 2
assert(not common.is_button_released(1))
keys_down[1] = nil; frame = 3
assert(common.is_button_released(1) and common.is_button_released(1)) -- stable within a frame
frame = 4
assert(not common.is_button_released(1))
local first = player:get_simulation_time()
sim_time = 2
local second = player:get_simulation_time()
assert(first.current == 1 and second.current == 2 and second.old == 1)
common.unload_script()
assert(unset[1] == "paint_ui" and #unset == 2)
assert(math.clamp == nil, "NL math extensions must not leak into the host math table")
print("== neverlose api gaps passed")

if arg[1] then
    package.path = arg[1] .. "/?.lua;" .. package.path
    local pui = assert(loadstring([[
        require("neverlose").install()
        return require("neverlose/pui")
    ]]))()
    assert(pui.accent:to_hex() == "204080ff" and pui.alpha == 1)
    assert(pui.menu_size.x == 800)
    local switch = pui.create("Demo", "Options"):switch("Enabled")
    assert(switch:type() == "switch")
    switch:set(true)
    assert(switch:get() == true)
    local list = pui.create("Demo", "Options"):list("Mode", {"One", "Two"})
    list:set(2)
    list:update({"Three"})
    assert(list:get() == 1 and list:list()[1] == "Three")
    print("== upstream pui passed")
end
print("== neverlose_compat passed")
