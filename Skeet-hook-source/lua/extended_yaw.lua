--[[ extended_yaw.lua -- "extended yaw" packet-tail exploit for the skeet hook.

    Re-implementation of the persistence (neverlose) w_axis "Extended Yaw"
    bypass against skeet's Lua API. Independent code; only the engine
    mechanism and the layout constants come from the reference.

    Mechanism
    ---------
    CL_SendMove builds a CLC_Move message by calling
        CHLClient::WriteUsercmdDeltaToBuffer(nSlot, bf_write *buf, from, to, isnew)
    once per command: `nBackupCommands` old ones, then `nNewCommands` fresh
    ones. Both counts live on CL_SendMove's stack right below the bf_write
    object (buf-48 = backups, buf-44 = new commands).

    We hook vtable index 24 of VClient018. On the first call of a packet
    (from == -1) we take the loop over ourselves:

      * raise the stack-local new-command count to the server's per-packet
        simulation budget (sv_maxusrcmdprocessticks, capped at 16),
      * let the original function serialise every real command,
      * append synthetic commands built from the last real one: they all
        keep the visible yaw, only the closing one carries the extended yaw,
      * report success; the client loop's remaining calls are swallowed.

    The server simulates the whole tail inside one packet, so the extra
    rotation is never networked tick by tick: the feet travel further than a
    single tick of body-yaw movement allows, which is what pushes the fake
    past the usual +-60 degree desync limit.

    Nothing in the local command list is touched, so client-side prediction
    is unchanged -- the tail exists on the wire only.

    Controls live in the Lua tab, column A.
]]

local ffi = require("ffi")
local bit = require("bit")

local abs, min, fmod = math.abs, math.min, math.fmod

--==========================================================================
-- layout constants (CS:GO legacy client.dll)
--==========================================================================

local VCLIENT           = "VClient018"
local WUDTB_INDEX       = 24    -- CHLClient::WriteUsercmdDeltaToBuffer
local IN_ACTIVATE_MOUSE = 16    -- CHLClient::IN_ActivateMouse -> mov ecx, g_Input

local COMMAND_SIZE      = 100   -- sizeof(CUserCmd)
local COMMAND_BACKUP    = 150   -- MULTIPLAYER_BACKUP
local COMMAND_OFFSETS   = { 240, 264 }  -- candidates for CInput::m_pCommands

-- CUserCmd field offsets
local OFF_NUMBER        = 4
local OFF_TICK_COUNT    = 8
local OFF_PITCH         = 12
local OFF_YAW           = 16
local OFF_ROLL          = 20
local OFF_FORWARDMOVE   = 36
local OFF_SIDEMOVE      = 40
local OFF_BUTTONS       = 48
local OFF_IMPULSE       = 52
local OFF_WEAPONSELECT  = 56
local OFF_WEAPONSUBTYPE = 60
local OFF_MOUSEDX       = 68
local OFF_PREDICTED     = 72

local OFF_OVERFLOW      = 16    -- bf_write::m_bOverflow

-- CL_SendMove stack locals, relative to the bf_write pointer
local OFF_STACK_BACKUP  = -48
local OFF_STACK_NEW     = -44

local BACKUP_LIMIT      = 7     -- cl_cmdbackup clamp
local NEW_LIMIT         = 62
local SERIALIZED_LIMIT  = 61    -- a CLC_Move cannot carry more
local PROCESS_LIMIT     = 16    -- our own cap on the server budget
local COMMAND_MARGIN    = 1

-- a failed install re-scans client.dll, so back off between attempts
local INSTALL_RETRY_TICKS = 64

local IN_ATTACK         = 1
local IN_ATTACK2        = bit.lshift(1, 11)
local ATTACK_MASK       = bit.bor(IN_ATTACK, IN_ATTACK2)
local IN_JUMP           = bit.lshift(1, 1)

-- WriteUsercmd(bf_write *buf /*ecx*/, CUserCmd *to /*edx*/, CUserCmd *from /*stack*/);
-- the caller cleans the single stack argument.
local WRITE_USERCMD_SIG =
    "\x55\x8B\xEC\x83\xE4\xF8\x51\x53\x56\x8B\xD9\x8B\x0D\xCC\xCC\xCC\xCC"

local MEM_COMMIT, MEM_RESERVE, MEM_RELEASE = 0x1000, 0x2000, 0x8000
local PAGE_RWX, PAGE_RW = 0x40, 0x04

--==========================================================================
-- memory plumbing
--==========================================================================

pcall(ffi.cdef, [[
    void *VirtualAlloc(void *address, size_t size, uint32_t type, uint32_t protect);
    int VirtualFree(void *address, size_t size, uint32_t type);
    int VirtualProtect(void *address, size_t size, uint32_t protect, uint32_t *previous);
    void *GetCurrentProcess(void);
    int FlushInstructionCache(void *process, const void *address, size_t size);
]])

local C = ffi.C

local u8p  = ffi.typeof("uint8_t*")
local u32p = ffi.typeof("uint32_t*")
local i32p = ffi.typeof("int32_t*")
local f32p = ffi.typeof("float*")
local vpp  = ffi.typeof("uint32_t**")
local scratch = ffi.new("uint32_t[1]")

local function address_of(pointer)
    if pointer == nil then return 0 end
    return tonumber(ffi.cast("uintptr_t", pointer)) or 0
end

local function as_pointer(value) return ffi.cast("void*", value) end

local function read_i32(at)   return ffi.cast(i32p, as_pointer(at))[0] end
local function read_u32(at)   return tonumber(ffi.cast(u32p, as_pointer(at))[0]) end
local function read_float(at) return ffi.cast(f32p, as_pointer(at))[0] end
local function write_i32(at, v)   ffi.cast(i32p, as_pointer(at))[0] = v end
local function write_u32(at, v)   ffi.cast(u32p, as_pointer(at))[0] = v end
local function write_float(at, v) ffi.cast(f32p, as_pointer(at))[0] = v end
local function write_u8(at, v)    ffi.cast(u8p, as_pointer(at))[0] = v end

-- The hook's ffi guard already refuses unmapped addresses, but a stray read
-- inside the serialiser would still poison a packet, so every raw access
-- below goes through a range check first.
local function plausible(at, size)
    if type(at) ~= "number" or at < 0x10000 or at >= 0xFFFF0000 then return false end
    return size == nil or at + size < 0xFFFF0000
end

local function normalize_yaw(angle)
    if angle ~= angle then return 0 end
    angle = fmod(angle + 180, 360)
    if angle < 0 then angle = angle + 360 end
    return angle - 180
end

local function sane_angle(value)
    return value == value and abs(value) <= 360
end

--==========================================================================
-- menu
--==========================================================================

local TAB, COLUMN = "Lua", "A"

local ui_enabled    = ui.new_checkbox(TAB, COLUMN, "Extended yaw")
local ui_activation = ui.new_combobox(TAB, COLUMN, "Activation", "Always on", "On hotkey")
local ui_key        = ui.new_hotkey(TAB, COLUMN, "Extended yaw key", true)
local ui_mode       = ui.new_combobox(TAB, COLUMN, "Extended mode",
                                      "Static", "Jitter", "Spin", "Opposite")
local ui_offset     = ui.new_slider(TAB, COLUMN, "Extended offset", -180, 180, 120, true, "\176")
local ui_spin       = ui.new_slider(TAB, COLUMN, "Spin speed", 15, 720, 180, true, "\176")
local ui_tail       = ui.new_slider(TAB, COLUMN, "Tail length", 0, 16, 0, true, nil, 1,
                                    { [0] = "auto" })
local ui_min_choke  = ui.new_slider(TAB, COLUMN, "Minimum choke", 1, 14, 1)
local ui_on_shot    = ui.new_checkbox(TAB, COLUMN, "Keep tail while firing")
local ui_debug      = ui.new_checkbox(TAB, COLUMN, "Log tail packets")

-- Values the serialiser is allowed to look at. It runs inside CL_SendMove,
-- so it never calls back into the menu or the entity API.
local live = {
    enabled = false,
    active = false,
    mode = "Static",
    offset = 120,
    spin = 180,
    tail = 0,
    min_choke = 1,
    debug = false,
}

local function refresh_visibility()
    local on = ui.get(ui_enabled)
    local mode = ui.get(ui_mode)
    ui.set_visible(ui_activation, on)
    ui.set_visible(ui_key, on and ui.get(ui_activation) == "On hotkey")
    ui.set_visible(ui_mode, on)
    ui.set_visible(ui_offset, on and mode ~= "Spin" and mode ~= "Opposite")
    ui.set_visible(ui_spin, on and mode == "Spin")
    ui.set_visible(ui_tail, on)
    ui.set_visible(ui_min_choke, on)
    ui.set_visible(ui_on_shot, on)
    ui.set_visible(ui_debug, on)
end

ui.set_callback(ui_enabled, refresh_visibility)
ui.set_callback(ui_mode, refresh_visibility)
ui.set_callback(ui_activation, refresh_visibility)
refresh_visibility()

--==========================================================================
-- CInput command list
--==========================================================================

local input = { base = 0, commands_offset = 0 }

local function forget_input()
    input.base, input.commands_offset = 0, 0
end

local function resolve_input()
    if input.base ~= 0 then return input.base end

    local client_dll = client.create_interface("client.dll", VCLIENT)
    if client_dll == nil then return 0 end
    local methods = ffi.cast(vpp, client_dll)[0]
    if methods == nil then return 0 end

    -- IN_ActivateMouse is a thunk: mov ecx, <&g_Input>; jmp CInput::ActivateMouse
    local thunk = tonumber(methods[IN_ACTIVATE_MOUSE])
    if not plausible(thunk, 5) then return 0 end
    if ffi.cast(u8p, as_pointer(thunk))[0] ~= 0xB9 then return 0 end

    local candidate = read_u32(thunk + 1)
    if not plausible(candidate, 4) then return 0 end
    input.base = candidate
    return input.base
end

local function resolve_commands()
    local base = resolve_input()
    if base == 0 then return false end
    if input.commands_offset ~= 0 then return true end

    for index = 1, #COMMAND_OFFSETS do
        local offset = COMMAND_OFFSETS[index]
        if plausible(base + offset, 4) then
            local list = read_u32(base + offset)
            if list ~= 0 and plausible(list, COMMAND_SIZE) then
                -- a live command list always holds a sane command number
                local number = read_i32(list + OFF_NUMBER)
                if number >= 0 and number < 0x40000000 then
                    input.commands_offset = offset
                    return true
                end
            end
        end
    end
    return false
end

local function get_command(number)
    if not resolve_commands() then return 0 end
    local list = read_u32(input.base + input.commands_offset)
    if list == 0 then return 0 end
    local at = list + (number % COMMAND_BACKUP) * COMMAND_SIZE
    if not plausible(at, COMMAND_SIZE) then return 0 end
    return at
end

--==========================================================================
-- raw command writer (client.dll WriteUsercmd behind a cdecl shim)
--==========================================================================

local STUB_SIZE = 32
local writer = { stub = nil, call = nil }

local function emit_write_stub(at, target)
    local cursor = 0
    local function emit(...)
        local bytes = { ... }
        for index = 1, #bytes do
            write_u8(at + cursor, bytes[index])
            cursor = cursor + 1
        end
    end
    emit(0x55)                  -- push ebp
    emit(0x8B, 0xEC)            -- mov  ebp, esp
    emit(0x8B, 0x4D, 0x08)      -- mov  ecx, [ebp+8]    ; buf -> this
    emit(0x8B, 0x55, 0x0C)      -- mov  edx, [ebp+0Ch]  ; to
    emit(0xFF, 0x75, 0x10)      -- push [ebp+10h]       ; from
    emit(0xB8)                  -- mov  eax, imm32
    write_u32(at + cursor, target)
    cursor = cursor + 4
    emit(0xFF, 0xD0)            -- call eax
    emit(0x83, 0xC4, 0x04)      -- add  esp, 4          ; caller cleans
    emit(0x5D)                  -- pop  ebp
    emit(0xC3)                  -- ret
    while cursor < STUB_SIZE do
        write_u8(at + cursor, 0xCC)
        cursor = cursor + 1
    end
end

local function prepare_writer()
    if writer.call ~= nil then return true end

    local found = client.find_signature("client.dll", WRITE_USERCMD_SIG)
    if found == nil then return false end
    local target = address_of(found)
    if not plausible(target, 16) then return false end

    local block = C.VirtualAlloc(nil, STUB_SIZE, bit.bor(MEM_COMMIT, MEM_RESERVE), PAGE_RWX)
    if block == nil then return false end

    local at = address_of(block)
    if not plausible(at, STUB_SIZE) then
        C.VirtualFree(block, 0, MEM_RELEASE)
        return false
    end

    emit_write_stub(at, target)
    C.FlushInstructionCache(C.GetCurrentProcess(), block, STUB_SIZE)

    writer.stub = block
    writer.call = ffi.cast("void(__cdecl*)(void*, void*, void*)", block)
    return true
end

local function release_writer()
    writer.call = nil
    if writer.stub ~= nil then
        C.VirtualFree(writer.stub, 0, MEM_RELEASE)
        writer.stub = nil
    end
end

--==========================================================================
-- hook state
--==========================================================================

local state = {
    installed = false,
    vtable = nil,
    original = 0,
    original_fn = nil,
    callback = nil,
    callback_address = 0,
    suppress = false,
    faulted = false,
    fault_reported = false,
    packets = 0,
    tail_written = 0,
    install_attempt = -1000,
}

local previous_command = ffi.new("uint8_t[?]", COMMAND_SIZE)
local generated_command = ffi.new("uint8_t[?]", COMMAND_SIZE)

local budget_cache = { tick = -1, value = PROCESS_LIMIT }

local function server_budget()
    local tick = globals.tickcount() or 0
    if budget_cache.tick == tick then return budget_cache.value end
    local value = PROCESS_LIMIT
    local ok, limit = pcall(function() return cvar.sv_maxusrcmdprocessticks:get_int() end)
    if ok and type(limit) == "number" and limit > 0 then
        value = min(limit, PROCESS_LIMIT)
    end
    budget_cache.tick, budget_cache.value = tick, value
    return value
end

--==========================================================================
-- the extended angle for this packet
--==========================================================================

local jitter_side = 1
local last_packet_command = 0

local function extended_yaw_for(visible_yaw)
    local mode = live.mode
    if mode == "Spin" then
        local tick = globals.tickcount() or 0
        local interval = globals.tickinterval() or 0.015625
        return normalize_yaw(tick * interval * live.spin)
    end
    if mode == "Opposite" then
        return normalize_yaw(visible_yaw + 180)
    end
    if mode == "Jitter" then
        return normalize_yaw(visible_yaw + live.offset * jitter_side)
    end
    return normalize_yaw(visible_yaw + live.offset)
end

--==========================================================================
-- the serialiser
--==========================================================================

local function build_tail(buf, first_new, last_new, choked, total)
    local reference = get_command(last_new)
    if reference == 0 then return false end

    ffi.copy(previous_command, as_pointer(reference), COMMAND_SIZE)
    local base = address_of(previous_command)

    local visible_yaw = read_float(base + OFF_YAW)
    local pitch = read_float(base + OFF_PITCH)
    local roll = read_float(base + OFF_ROLL)
    local tick_count = read_i32(base + OFF_TICK_COUNT)
    if not sane_angle(visible_yaw) or not sane_angle(pitch) or not sane_angle(roll) then
        return false
    end

    local target_yaw = extended_yaw_for(visible_yaw)
    if not sane_angle(target_yaw) then return false end

    local generated = address_of(generated_command)
    for index = choked + 1, total do
        ffi.copy(generated_command, previous_command, COMMAND_SIZE)

        write_i32(generated + OFF_NUMBER, last_new + (index - choked))
        write_i32(generated + OFF_TICK_COUNT, tick_count)
        write_i32(generated + OFF_IMPULSE, 0)
        write_i32(generated + OFF_WEAPONSELECT, 0)
        write_i32(generated + OFF_WEAPONSUBTYPE, 0)
        write_i32(generated + OFF_MOUSEDX, 0)
        write_u8(generated + OFF_PREDICTED, 0)

        local buttons = read_i32(generated + OFF_BUTTONS)
        write_i32(generated + OFF_BUTTONS,
                  bit.band(buttons, bit.bnot(bit.bor(ATTACK_MASK, IN_JUMP))))

        -- the tail turns the player, it must never move him
        write_float(generated + OFF_FORWARDMOVE, 0)
        write_float(generated + OFF_SIDEMOVE, 0)

        -- only the closing command carries the extended angles
        if index == total then
            write_float(generated + OFF_YAW, target_yaw)
            write_float(generated + OFF_PITCH, pitch)
            write_float(generated + OFF_ROLL, roll)
        else
            write_float(generated + OFF_YAW, visible_yaw)
        end

        writer.call(buf, generated_command, previous_command)
        ffi.copy(previous_command, generated_command, COMMAND_SIZE)
    end

    state.tail_written = total - choked
    if live.debug then
        client.log(string.format(
            "[extended yaw] %d..%d choked=%d tail=%d visible=%.1f extended=%.1f",
            first_new, last_new, choked, state.tail_written, visible_yaw, target_yaw))
    end
    return true
end

local function serialize(this, nSlot, buf, from, to, isnew)
    -- Only the first command of a packet (from == -1) opens a cycle. Once we
    -- have taken a packet over, the client loop's own calls are swallowed.
    if from ~= -1 then
        if state.suppress then return true end
        return state.original_fn(this, nSlot, buf, from, to, isnew)
    end
    state.suppress = false

    if state.faulted or not live.active or writer.call == nil then
        return state.original_fn(this, nSlot, buf, from, to, isnew)
    end

    local buffer = address_of(buf)
    if not plausible(buffer + OFF_STACK_BACKUP, 64) then
        return state.original_fn(this, nSlot, buf, from, to, isnew)
    end

    local backup_slot = ffi.cast(i32p, as_pointer(buffer + OFF_STACK_BACKUP))
    local new_slot = ffi.cast(i32p, as_pointer(buffer + OFF_STACK_NEW))
    local backups = backup_slot[0]
    local choked = new_slot[0]

    if backups < 0 or backups > BACKUP_LIMIT
       or choked < 1 or choked > NEW_LIMIT
       or choked < live.min_choke then
        return state.original_fn(this, nSlot, buf, from, to, isnew)
    end

    local total
    if live.tail > 0 then
        total = min(choked + live.tail, SERIALIZED_LIMIT)
    else
        total = min(server_budget() + COMMAND_MARGIN, SERIALIZED_LIMIT)
    end
    if total <= choked then
        return state.original_fn(this, nSlot, buf, from, to, isnew)
    end

    local first = to
    local first_new = first + backups
    local last_new = first_new + choked - 1
    if last_new <= 0 or last_new == last_packet_command then
        return state.original_fn(this, nSlot, buf, from, to, isnew)
    end

    -- a command the server has already acknowledged must not be rewritten
    local ack = globals.commandack()
    if type(ack) == "number" and ack > 0
       and (last_new <= ack or last_new - ack >= COMMAND_BACKUP) then
        return state.original_fn(this, nSlot, buf, from, to, isnew)
    end

    local reference = get_command(last_new)
    if reference == 0 or read_i32(reference + OFF_NUMBER) ~= last_new then
        return state.original_fn(this, nSlot, buf, from, to, isnew)
    end

    -- From here the packet is ours: raise the new-command count that
    -- CL_SendMove puts into the CLC_Move header, then serialise every real
    -- command through the original writer before appending the tail.
    state.suppress = true
    new_slot[0] = total

    local previous = -1
    for number = first, last_new do
        if not state.original_fn(this, nSlot, buf, previous, number, number >= first_new) then
            state.suppress = false
            new_slot[0] = choked
            return false
        end
        previous = number
    end

    if not build_tail(buf, first_new, last_new, choked, total)
       or ffi.cast(u8p, buf)[OFF_OVERFLOW] ~= 0 then
        state.suppress = false
        new_slot[0] = choked
        return false
    end

    last_packet_command = last_new
    state.packets = state.packets + 1
    return true
end

-- LuaJIT cannot build __thiscall callbacks, so the hook is declared
-- __fastcall with a dummy second parameter: ecx carries `this`, edx is
-- ignored, and the five real arguments stay on the stack. Both conventions
-- are callee-pop over the same 20 bytes.
local function hook_entry(this, _edx, nSlot, buf, from, to, isnew)
    local ok, result = pcall(serialize, this, nSlot, buf, from, to, isnew)
    if ok then return result end

    state.faulted = true
    state.suppress = false
    if not state.fault_reported then
        state.fault_reported = true
        client.error_log("extended yaw disabled: " .. tostring(result))
    end
    if state.original_fn ~= nil then
        return state.original_fn(this, nSlot, buf, from, to, isnew)
    end
    return false
end

--==========================================================================
-- install / uninstall
--==========================================================================

local function write_vtable(index, value)
    local entry = address_of(state.vtable) + index * 4
    if not plausible(entry, 4) then return false end
    if C.VirtualProtect(as_pointer(entry), 4, PAGE_RW, scratch) == 0 then return false end
    local previous = scratch[0]
    write_u32(entry, value)
    C.VirtualProtect(as_pointer(entry), 4, previous, scratch)
    return true
end

local function install()
    if state.installed then
        -- something else may have replaced the entry behind our back
        if tonumber(state.vtable[WUDTB_INDEX]) ~= state.callback_address then
            return write_vtable(WUDTB_INDEX, state.callback_address)
        end
        return true
    end
    if state.faulted or not prepare_writer() then return false end

    local client_dll = client.create_interface("client.dll", VCLIENT)
    if client_dll == nil then return false end
    local methods = ffi.cast(vpp, client_dll)[0]
    if methods == nil then return false end

    local original = tonumber(methods[WUDTB_INDEX])
    if not plausible(original, 8) then return false end

    state.vtable = methods
    state.original = original
    state.original_fn = ffi.cast("bool(__thiscall*)(void*, int, void*, int, int, bool)",
                                 as_pointer(original))
    state.callback = ffi.cast("bool(__fastcall*)(void*, void*, int, void*, int, int, bool)",
                              hook_entry)
    state.callback_address = address_of(state.callback)

    if not write_vtable(WUDTB_INDEX, state.callback_address) then
        state.callback:free()
        state.callback = nil
        state.callback_address = 0
        state.original_fn = nil
        return false
    end
    state.installed = true
    return true
end

local function uninstall()
    if state.installed and state.original ~= 0
       and tonumber(state.vtable[WUDTB_INDEX]) == state.callback_address then
        write_vtable(WUDTB_INDEX, state.original)
    end
    state.installed = false
    state.suppress = false
    if state.callback ~= nil then
        state.callback:free()
        state.callback = nil
    end
    state.callback_address = 0
    state.original_fn = nil
    release_writer()
end

--==========================================================================
-- events
--==========================================================================

local function on_setup_command(cmd)
    live.enabled = ui.get(ui_enabled)
    if not live.enabled then
        live.active = false
        if state.installed then uninstall() end
        return
    end

    live.mode = ui.get(ui_mode)
    live.offset = ui.get(ui_offset)
    live.spin = ui.get(ui_spin)
    live.tail = ui.get(ui_tail)
    live.min_choke = ui.get(ui_min_choke)
    live.debug = ui.get(ui_debug)

    if live.mode == "Jitter" and cmd.allow_send_packet then
        jitter_side = -jitter_side
    end

    local player = entity.get_local_player()
    local allowed = player ~= nil and entity.is_alive(player)

    if allowed and ui.get(ui_activation) == "On hotkey" then
        allowed = ui.get(ui_key) and true or false
    end

    -- Firing on a packet that carries a tail would send the shot with the
    -- visible angles and rotate afterwards, so hold unless asked not to.
    if allowed and not ui.get(ui_on_shot)
       and (cmd.in_attack == 1 or cmd.in_attack2 == 1) then
        allowed = false
    end

    live.active = allowed

    -- The hook stays resident while the feature is enabled; `live.active`
    -- decides per packet. Reinstalling per tick would thrash the vtable, and
    -- a failed install must not re-scan client.dll every tick.
    if not state.installed then
        local tick = globals.tickcount() or 0
        if tick - state.install_attempt >= INSTALL_RETRY_TICKS then
            state.install_attempt = tick
            if not install() then
                client.error_log("extended yaw: could not install the packet hook")
            end
        end
    end
end

local function on_level_init()
    forget_input()
    state.install_attempt = -1000
    last_packet_command = 0
    state.suppress = false
    state.faulted = false
    state.fault_reported = false
    if state.installed then uninstall() end
end

client.set_event_callback("setup_command", on_setup_command)
client.set_event_callback("level_init", on_level_init)

defer(function() pcall(uninstall) end)
