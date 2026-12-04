-- Neverlose API additions in the adapter: colours, rounded/alpha/font rendering, msgpack, crc32,
-- ragebot binds + ui.get_binds, ui value/hotkey, entity writes, network failure path.
-- Run from the DLL source directory: lua_host.exe tests/lua/neverlose_api_test.lua
local function read(path)
    local file = assert(io.open(path, "rb"))
    local contents = file:read("*a")
    file:close()
    return contents
end
local function embedded_lua(path) return assert(read(path):match('R"lua%((.*)%)lua"')) end
local function permissive(known)
    return setmetatable(known or {}, {__index = function() return function() end end})
end

local logged, draws, props, values = {}, {}, {}, {}
local function record(kind) return function(...) draws[#draws + 1] = {kind, ...} end end
client = permissive({
    log = function() end,
    error_log = function(message) logged[#logged + 1] = tostring(message) end,
    screen_size = function() return 1920, 1080 end,
    key_state = function() return false end,
    delay_call = function(_, callback) callback() end,
})
renderer = permissive({rectangle = record("rect"), circle = record("circle"), circle_outline = record("arc"),
    text = record("text"), measure_text = function(flags) return 10, 12, flags end,
    texture = record("texture"), load_svg = function(svg, w, h)
        assert(svg:find("<svg", 1, true) and w == 48 and h == 48)
        return 77
    end})
globals = permissive({framecount = function() return 1 end, tickinterval = function() return 1 / 64 end,
    realtime = function() return 1 end})
entity = permissive({
    get_local_player = function() return 1 end,
    get_classname = function() return "CCSPlayer" end,
    set_prop = function(index, key, value) props[key] = {index, value} end,
    get_prop = function(index, key, slot)
        if key == "m_hMyWeapons" then return slot < 2 and 10 + slot or nil end
    end,
})
-- Skeet controls: refs are strings; hotkeys hold {active, mode}.
values = {["dt"] = true, ["dt key"] = {true, 2}, ["md"] = 20, ["mdo"] = true, ["mdo key"] = {true, 1},
          ["mdo value"] = 5, ["hc"] = 50}
local refs = {
    ["RAGE/Aimbot/Double tap"] = {"dt", "dt key"},
    ["RAGE/Aimbot/Minimum damage"] = {"md"},
    ["RAGE/Aimbot/Minimum damage override"] = {"mdo", "mdo key", "mdo value"},
    ["RAGE/Aimbot/Minimum hit chance"] = {"hc"},
}
ui = permissive({
    reference = function(tab, category, name)
        local found = refs[tab .. "/" .. category .. "/" .. name]
        if not found then error("not found") end
        return unpack(found)
    end,
    get = function(ref)
        if type(values[ref]) == "table" then return unpack(values[ref]) end
        return values[ref]
    end,
    set = function(ref, value)
        if type(values[ref]) == "table" then values[ref] = {value == "Always on", value == "Always on" and 0 or 1} return end
        values[ref] = value
    end,
    new_string = function(name, default)
        values[name] = default
        return name
    end,
    new_hotkey = function() return "hotkey" end,
    is_menu_open = function() return false end,
    menu_position = function() return 0, 0 end, menu_size = function() return 800, 600 end,
})
cvar = setmetatable({}, {__index = function() return permissive() end})
panorama, plist, materialsystem = permissive(), permissive(), permissive()
json = {stringify = function(value) return "J" .. tostring(value[1]) end,
        parse = function(text) return {tonumber(text:sub(2)) or text:sub(2)} end}
database = {read = function() end, write = function() end, flush = function() end}
-- Offline: no network stack.
local ffi = require("ffi")
local real_load = ffi.load
ffi.load = function(name)
    if name == "wininet" then error("offline: no wininet") end
    return real_load(name)
end

package.preload.vector = assert(loadstring(embedded_lua("src/script/vector.cpp")))
local before, after = read("src/script/compat.cpp"):match('R"lua%((.-)%)lua".-R"lua%((.*)%)lua"')
local runtime = assert(loadstring(before .. embedded_lua("src/script/neverlose_compat.inc") .. after))()
local load_module = runtime[4]

local crc_path = os.tmpname()
local file = assert(io.open(crc_path, "wb"))
file:write("123456789")
file:close()

local script = [[
require("neverlose").install()
local draws, props, values, logged, crc_path = unpack(TEST)
-- colours
local a, b = color(0, 0, 0, 255), color(255, 255, 255, 255)
local mid = a:lerp(b, 0.5)
assert(mid.r == 127 and mid.a == 255)
assert(b:alpha_modulate(100).a == 100 and b:alpha_modulate(128, true).a == 128)
assert(select(4, b:unpack()) == 255 and b:clone() == b and b ~= a)
assert(color(1, 2, 3, 4):to_int() == 0x04030201)
assert(color("ff000080"):grayscale(1).r == 76)

-- rounded rect: four quarter circles, alpha modifier halves alpha
render.push_alpha_modifier(0.5)
render.rect(vector(0, 0), vector(100, 50), color(10, 20, 30, 200), 6)
render.pop_alpha_modifier()
local circles, rects = 0, 0
for _, call in ipairs(draws) do
    if call[1] == "circle" then circles = circles + 1 assert(call[7] == 100 and call[8] == 6) end
    if call[1] == "rect" then rects = rects + 1 assert(call[9] == 100) end
end
assert(circles == 4 and rects == 3, "rounded rect draws " .. circles .. "/" .. rects)
assert(render.get_alpha_modifier() == 1)
for index = #draws, 1, -1 do draws[index] = nil end
render.rect_outline(vector(0, 0), vector(100, 50), color(), 2, 4)
local arcs = 0
for _, call in ipairs(draws) do if call[1] == "arc" then arcs = arcs + 1 assert(call[11] == 2) end end
assert(arcs == 4)

-- fonts map onto host flags
local big = render.load_font("Verdana", 20, "ab")
assert(select(3, renderer.measure_text(nil)) == nil)
render.text(big, vector(5, 5), color(), "c", "hi")
assert(draws[#draws][1] == "text" and draws[#draws][8] == "+bc", tostring(draws[#draws][8]))
render.text(2, vector(5, 5), color(), nil, "hi")
assert(draws[#draws][8] == "-")
local size = render.measure_text(render.load_font("Small Fonts", 9), "c", "x")
assert(size.x == 10 and size.y == 12)

-- msgpack round trip
local value = {1, -5, -200, 70000, -70000, 1.5, "short", ("x"):rep(40), true, false,
               {nested = {k = "v"}, [3] = 4}}
local copy = msgpack.unpack(msgpack.pack(value))
for index = 1, 10 do assert(copy[index] == value[index], "msgpack index " .. index) end
assert(copy[11].nested.k == "v" and copy[11][3] == 4)
assert(msgpack.pack(nil) == "\192" and msgpack.pack(-1) == "\255" and #msgpack.pack(2 ^ 40) == 9)

-- crc32 check value
assert(files.get_crc32(crc_path) == 0xCBF43926, ("crc %x"):format(files.get_crc32(crc_path) or 0))

-- ragebot binds
local dt = ui.find("Aimbot", "Ragebot", "Main", "Double Tap")
assert(dt:get() == true)
local damage = ui.find("Aimbot", "Ragebot", "Selection", "SSG-08", "Min. Damage")
assert(damage:get() == 5, "override damage while its bind is active")
damage:set(33)
assert(values.md == 33)
assert(ui.find("Aimbot", "Ragebot", "Selection", "Hit Chance"):get() == 50)
local binds = ui.get_binds()
local names = {}
for _, bind in ipairs(binds) do names[bind.name] = bind end
assert(names["Double Tap"] and names["Double Tap"].mode == 2 and names["Double Tap"].reference == dt)
assert(names["Min. Damage"] and names["Min. Damage"].value == 5)
assert(rage.exploit:get() == 1)

-- ui value / hotkey
local group = ui.create("Main", "Options")
local stored = group:value("Seed", 7)
assert(stored:get() == 7)
stored:set(9)
assert(stored:get() == 9)
assert(group:hotkey("Key"):get() == nil)
assert(group:texture() and group:listable("L", "a", "b"):list()[2] == "b")

-- entity writes and weapon list
local me = entity.get_local_player()
me.m_flDuckAmount = 1
assert(props.m_flDuckAmount[1] == 1 and props.m_flDuckAmount[2] == 1)
local weapons = me:get_player_weapon(true)
assert(#weapons == 2 and weapons[2]:get_index() == 11)

-- network fails softly offline and still calls back
local answered = false
assert(network.get("https://example.invalid/", {}, function(body) answered = body == nil end) == nil)
RUN_SCHEDULED()
assert(answered and #logged > 0 and logged[#logged]:find("wininet"))
assert(print_dev and print_chat and to_ticks(1) == 64)

-- Every NL style slot resolves (Persistence's bar indexes Selection without a nil check).
for _, slot in ipairs({"Link Active", "Selection", "Main Window Background", "Shadows", "No Such Slot"}) do
    assert(ui.get_style(slot) and ui.get_style(slot).r, "style " .. slot)
end
assert(ui.get_style()["Selection"])
-- Icons: get_icon and "\f<name>" are private-use characters drawn as SVG textures.
local house = ui.get_icon("house-blank")
assert(#house == 3 and house:byte(1) == 0xEE and ui.get_icon("house-blank") == house)
for index = #draws, 1, -1 do draws[index] = nil end
render.text(1, vector(100, 50), color(), "c", house)
assert(#draws == 1 and draws[1][1] == "texture" and draws[1][2] == 77, "icon drawn as a texture")
assert(draws[1][3] == 94 and draws[1][4] == 44 and draws[1][5] == 12, "centred square icon")
for index = #draws, 1, -1 do draws[index] = nil end
render.text(1, vector(0, 0), color(), nil, "\f<gear>  Configs")
assert(draws[1][1] == "texture" and draws[2][1] == "text" and draws[2][2] == 12 and draws[2][10] == "  Configs")
assert(render.measure_text(1, nil, house .. "ab").x == 22)
]]
TEST = {draws, props, values, logged, crc_path}
RUN_SCHEDULED = runtime[6]
local ok, message = pcall(load_module, "api", script .. " TEST.done = true")
if ok and not TEST.done then ok, message = false, table.concat(logged, " | ") end
os.remove(crc_path)
ffi.load = real_load
if not ok then
    io.write("FAIL ", tostring(message), "\n")
    os.exit(1)
end
io.write("== neverlose_api passed\n")
