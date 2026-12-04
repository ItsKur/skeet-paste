-- Loads one Neverlose library through the adapter against permissive host stubs, then fires
-- every host event it registered once. Usage (from the DLL source directory):
--   lua_host.exe tests/lua/neverlose_corpus_test.lua <library.lua>
-- Prints "OK <name>" or "FAIL <name>: <error>"; the error log lines follow as "LOG".
-- Driven over a whole directory by tools/neverlose_corpus.py.
local path = assert(arg[1], "usage: neverlose_corpus_test.lua <library.lua>")
local name = path:match("([^/\\]+)%.lua$") or path
local function read(file_path)
    local file = assert(io.open(file_path, "rb"))
    local contents = file:read("*a")
    file:close()
    return contents
end
local function embedded_lua(file_path) return assert(read(file_path):match('R"lua%((.*)%)lua"')) end

-- Every host namespace answers unknown functions with nil, so only adapter gaps raise.
local function permissive(known)
    return setmetatable(known or {}, {__index = function() return function() end end})
end
local native_events, logged = {}, {}
client = permissive({
    log = function() end,
    error_log = function(message) logged[#logged + 1] = tostring(message) end,
    set_event_callback = function(event, callback)
        native_events[event] = native_events[event] or {}
        table.insert(native_events[event], callback)
    end,
    screen_size = function() return 1920, 1080 end,
    get_game_directory = function() return "C:/Example/CSGO" end,
    timestamp = function() return 1000 end, unix_time = function() return 1700000000 end,
    system_time = function() return 12, 0, 0, 0 end,
    random_int = function(a) return a or 0 end, random_float = function(a) return a or 0 end,
    camera_angles = function() return 0, 0, 0 end, camera_position = function() return 0, 0, 0 end,
    key_state = function() return false end,
    userid_to_entindex = function() return 0 end,
    -- No game modules offline: raising beats returning nil, which libraries cast and dereference.
    create_interface = function(module, name) error("offline: no interface " .. tostring(module) .. "/" .. tostring(name), 2) end,
    find_signature = function(module) error("offline: no signature scan in " .. tostring(module), 2) end,
})
renderer = permissive({measure_text = function(_, ...) return #table.concat({...}) * 6, 12 end,
    world_to_screen = function() return 100, 100 end})
globals = permissive({realtime = function() return 1 end, curtime = function() return 1 end,
    frametime = function() return 1 / 64 end, absoluteframetime = function() return 1 / 64 end,
    tickinterval = function() return 1 / 64 end, tickcount = function() return 64 end,
    framecount = function() return 1 end, maxplayers = function() return 64 end,
    servertickcount = function() return 64 end, chokedcommands = function() return 0 end,
    commandack = function() return 0 end, mapname = function() return nil end})
entity = permissive({get_players = function() return {} end, get_all = function() return {} end,
    get_local_player = function() return nil end})
local next_ref = 0
ui = permissive({
    reference = function(_, _, label)
        if label == "DPI scale" or label == "Menu color" then return label end
        next_ref = next_ref + 1
        return next_ref
    end,
    get = function(ref)
        if ref == "DPI scale" then return "100%" end
        if ref == "Menu color" then return 150, 200, 60, 255 end
        return nil
    end,
    is_menu_open = function() return true end,
    mouse_position = function() return 0, 0 end,
    menu_position = function() return 0, 0 end, menu_size = function() return 800, 600 end,
})
for _, kind in ipairs({"checkbox", "slider", "combobox", "multiselect", "listbox", "color_picker",
                       "hotkey", "textbox", "button", "label", "string"}) do
    ui["new_" .. kind] = function() next_ref = next_ref + 1 return next_ref end
end
cvar = setmetatable({}, {__index = function()
    return permissive({get_int = function() return 0 end, get_float = function() return 0 end,
                       get_string = function() return "" end})
end})
-- No JS engine offline: loadstring yields a function returning an inert object.
panorama = {open = function() return setmetatable({}, {__index = function() return permissive() end}) end,
    loadstring = function() return function() return permissive() end end}
plist, materialsystem = permissive(), permissive()
-- The host registers cjson as json; offline parse yields an empty table.
json = {parse = function() return {} end, stringify = function() return "" end}
database = {read = function() end, write = function() end, flush = function() end}

-- Offline: network.* must not reach the internet.
local ffi = require("ffi")
local ffi_load = ffi.load
ffi.load = function(library)
    if tostring(library):lower() == "wininet" then return permissive() end
    return ffi_load(library)
end
package.preload.vector = assert(loadstring(embedded_lua("src/script/vector.cpp")))
local before, after = read("src/script/compat.cpp"):match('R"lua%((.-)%)lua".-R"lua%((.*)%)lua"')
local runtime = assert(loadstring(before .. embedded_lua("src/script/neverlose_compat.inc") .. after))()
-- Libraries require their siblings as neverlose/<name>.
package.path = path:gsub("[^/\\]+$", "") .. "../?.lua;" .. package.path

local function report(ok, message)
    local print = function(line) io.write(line, "\n") end -- the runtime reroutes print to client.log
    print((ok and "OK " or "FAIL ") .. name .. (ok and "" or ": " .. tostring(message)))
    for _, line in ipairs(logged) do print("LOG " .. name .. ": " .. line) end
end
local load_module = runtime[4]
-- The loader prepends install; strip a UTF-8 BOM that loadfile would have skipped.
local source = read(path):gsub("^\239\187\191", "")
local ok, message = pcall(load_module, name, 'require("neverlose").install() ' .. source)
if ok then
    local cmd = {pitch = 0, yaw = 0, roll = 0, forwardmove = 0, sidemove = 0, buttons = 0,
                 chokedcommands = 0, command_number = 1, allow_send_packet = true}
    local arguments = {setup_command = cmd, run_command = cmd,
        override_view = {fov = 90, x = 0, y = 0, z = 0, pitch = 0, yaw = 0},
        console_input = "echo", aim_fire = {id = 1, target = 1, damage = 1, hit_chance = 1, hitgroup = 1,
                                            backtrack = 0, x = 0, y = 0, z = 0}}
    for event, callbacks in pairs(native_events) do
        for _, callback in ipairs(callbacks) do
            local fired, failure = pcall(callback, arguments[event] or {})
            if not fired then ok, message = false, event .. ": " .. tostring(failure) break end
        end
        if not ok then break end
    end
end
report(ok, message)
