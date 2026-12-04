-- Stand-ins for the script API the hook exposes (client, ui, entity,
-- globals, cvar, defer), good enough to load a script from lua/ and drive
-- its event callbacks offline under tools/lua_host.c.
--
-- The real surface is registered in src/script/registry_catalog.inc; the
-- command table handed to setup_command is the struct declared in
-- src/script/compat.cpp.

local ffi = require("ffi")

local stub = {}

stub.command_type = ffi.typeof([[struct { int chokedcommands,command_number;
  float pitch,yaw,roll,forwardmove,sidemove; bool allow_send_packet; bool force_defensive;
  union { uint32_t buttons; struct { uint32_t in_attack:1;uint32_t in_jump:1;uint32_t in_duck:1;
  uint32_t in_forward:1;uint32_t in_back:1;uint32_t in_use:1;uint32_t in_cancel:1;uint32_t in_left:1;
  uint32_t in_right:1;uint32_t in_moveleft:1;uint32_t in_moveright:1;uint32_t in_attack2:1;
  uint32_t in_run:1;uint32_t in_reload:1;uint32_t in_alt1:1;uint32_t in_alt2:1;uint32_t in_score:1;
  uint32_t in_speed:1;uint32_t in_walk:1;uint32_t in_zoom:1;uint32_t in_weapon1:1;
  uint32_t in_weapon2:1;uint32_t in_bullrush:1;uint32_t in_grenade1:1;uint32_t in_grenade2:1;
  uint32_t in_attack3:1;uint32_t in_unused:6; }; }; int weaponselect,weaponsubtype;
  float move_yaw; bool no_choke; bool quick_stop; bool allow_shift_tickbase;
  bool discharge_pending; float hidden_pitch, hidden_yaw; bool override_hidden_pitch, override_hidden_yaw; }*]])

stub.events = {}
stub.values = {}
stub.named = {}
stub.handles = {}
stub.deferred = {}
stub.pose_writes = 0

-- Mutable fake player/world state the tests drive.
stub.world = {
    player = 1,
    alive = true,
    flags = 1,              -- FL_ONGROUND
    movetype = 2,           -- MOVETYPE_WALK
    velocity = { 0, 0, 0 },
    origin = { 0, 0, 0 },
    ladder_normal = { 1, 0, 0 },
    pose = 0.5,
    throw_time = 0,
    trace_fraction = 1,
    tick = 100,
    time = 10,
    team = 2,                -- TEAM_CT; 1 is spectator
    camera = { 0, 90 },      -- engine view angles: pitch, yaw

    commandack = 0,
    process_ticks = 16,
}

local next_handle = 0

-- The native parse_target hashes tab .. container .. label, so two controls
-- in the same column may not share a label.
local function register(tab, column, label, default)
    local key = tab .. "/" .. column .. "/" .. label
    assert(stub.named[key] == nil, "duplicate control label: " .. key)
    next_handle = next_handle + 1
    stub.values[next_handle] = default
    stub.handles[next_handle] = true
    stub.named[key] = next_handle
    stub.named[label] = next_handle
    return next_handle
end

function stub.set(label, value)
    local handle = stub.named[label]
    assert(handle, "unknown control: " .. tostring(label))
    stub.values[handle] = value
end

function stub.get(label)
    local handle = stub.named[label]
    assert(handle, "unknown control: " .. tostring(label))
    return stub.values[handle]
end

function stub.fire(event, ...)
    for _, callback in ipairs(stub.events[event] or {}) do
        local ok, err = pcall(callback, ...)
        assert(ok, event .. ": " .. tostring(err))
    end
end

function stub.command()
    local block = ffi.new("uint8_t[?]", 64)
    local cmd = ffi.cast(stub.command_type, block)
    cmd.pitch, cmd.yaw, cmd.roll = 2, 40, 0
    cmd.move_yaw = 40
    cmd.allow_send_packet = true
    return cmd, block
end

-- Installs the global tables the scripts expect. `overrides` may replace any
-- of the generated functions, which is how the hook test injects its fake
-- client interface and signature scan.
function stub.install(overrides)
    overrides = overrides or {}

    ui = {
        new_checkbox = function(t, c, n) return register(t, c, n, false) end,
        new_slider = function(t, c, n, lo, _, def) return register(t, c, n, def or lo) end,
        new_combobox = function(t, c, n, ...) return register(t, c, n, (select(1, ...))) end,
        new_hotkey = function(t, c, n) return register(t, c, n, false) end,
        new_button = function(t, c, n) return register(t, c, n, false) end,
        new_label = function(t, c, n) return register(t, c, n, n) end,
        get = function(h) assert(stub.handles[h], "unknown handle"); return stub.values[h] end,
        set = function(h, v) stub.values[h] = v end,
        set_visible = function(h) assert(stub.handles[h], "unknown handle") end,
        set_enabled = function(h) assert(stub.handles[h], "unknown handle") end,
        set_callback = function(h, fn)
            assert(stub.handles[h], "unknown handle")
            assert(type(fn) == "function", "callback must be a function")
        end,
    }

    client = {
        set_event_callback = function(name, fn)
            stub.events[name] = stub.events[name] or {}
            table.insert(stub.events[name], fn)
        end,
        unset_event_callback = function() end,
        create_interface = overrides.create_interface or function() return nil end,
        find_signature = overrides.find_signature or function() return nil end,
        log = function(text) print("[log] " .. tostring(text)) end,
        color_log = function() end,
        error_log = function(text) print("[err] " .. tostring(text)) end,
        trace_line = function() return stub.world.trace_fraction, -1 end,
        key_state = function() return false end,
        camera_angles = function(pitch, yaw)
            local camera = stub.world.camera
            if pitch == nil then return camera[1], camera[2], 0 end
            camera[1], camera[2] = pitch, yaw
        end,
        delay_call = function() end,
    }

    globals = {
        tickcount = function() return stub.world.tick end,
        tickinterval = function() return 0.015625 end,
        realtime = function() return stub.world.time end,
        curtime = function() return stub.world.time end,
        frametime = function() return 0.015625 end,
        commandack = function() return stub.world.commandack end,
        chokedcommands = function() return 0 end,
        lastoutgoingcommand = function() return 0 end,
    }

    entity = {
        get_local_player = function()
            if not stub.world.player then return nil end
            return stub.world.player
        end,
        is_alive = function() return stub.world.alive end,
        is_dormant = function() return false end,
        get_players = function() return {} end,
        get_player_weapon = function() return 2 end,
        get_origin = function()
            local o = stub.world.origin
            return o[1], o[2], o[3]
        end,
        get_prop = function(_, name)
            local w = stub.world
            if name == "m_fFlags" then return w.flags end
            if name == "m_iTeam" then return w.team end
            if name == "m_MoveType" then return w.movetype end
            if name == "m_vecVelocity" then return w.velocity[1], w.velocity[2], w.velocity[3] end
            if name == "m_vecLadderNormal" then
                local n = w.ladder_normal
                return n[1], n[2], n[3]
            end
            if name == "m_flPoseParameter" then return w.pose end
            if name == "m_fThrowTime" then return w.throw_time end
            return nil
        end,
        set_prop = function(_, name)
            if name == "m_flPoseParameter" then stub.pose_writes = stub.pose_writes + 1 end
            return true
        end,
    }

    cvar = setmetatable({}, { __index = function()
        return {
            get_int = function() return stub.world.process_ticks end,
            get_float = function() return stub.world.process_ticks end,
            set_int = function() end,
            set_raw_int = function() end,
        }
    end })

    plist = { get = function() return nil end, set = function() end }
    renderer = setmetatable({}, { __index = function() return function() end end })
    database = { read = function() return nil end, write = function() end, flush = function() end }

    defer = function(fn) table.insert(stub.deferred, fn) end
    _G.defer = defer
end

function stub.shutdown()
    for _, fn in ipairs(stub.deferred) do
        local ok, err = pcall(fn)
        assert(ok, "defer: " .. tostring(err))
    end
end

return stub
