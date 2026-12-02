-- Drives lua/extended_yaw.lua against fake engine structures: a CInput
-- shaped block with a real command array, a VClient018 vtable whose index
-- 24 is a Lua callback standing in for WriteUsercmdDeltaToBuffer, and a
-- bf_write with CL_SendMove's two stack locals laid out below it.
--
-- Run with tools/lua_host.c:
--   lua_host.exe tests/lua/extended_yaw_test.lua tests/lua lua/extended_yaw.lua

local base = arg[1] or "tests/lua"
local script = arg[2] or "lua/extended_yaw.lua"

package.path = base .. "/?.lua;" .. package.path
local stub = require("skeet_stub")

local ffi = require("ffi")
local bit = require("bit")

pcall(ffi.cdef, [[
    void *VirtualAlloc(void *address, size_t size, uint32_t type, uint32_t protect);
]])

local COMMAND_SIZE, COMMAND_BACKUP = 100, 150

local function alloc(size)
    local block = ffi.C.VirtualAlloc(nil, size, 0x3000, 0x40)
    assert(block ~= nil, "VirtualAlloc failed")
    ffi.fill(block, size)
    return block
end
local function addr(pointer) return tonumber(ffi.cast("uintptr_t", pointer)) end
local function u32(at) return ffi.cast("uint32_t*", ffi.cast("void*", at)) end
local function i32(at) return ffi.cast("int32_t*", ffi.cast("void*", at)) end
local function f32(at) return ffi.cast("float*", ffi.cast("void*", at)) end

-- CInput with a live command array ---------------------------------------
local commands = alloc(COMMAND_BACKUP * COMMAND_SIZE)
local function seed_command(number, yaw, pitch)
    local at = addr(commands) + (number % COMMAND_BACKUP) * COMMAND_SIZE
    i32(at + 4)[0] = number
    i32(at + 8)[0] = 5000 + number
    f32(at + 12)[0] = pitch
    f32(at + 16)[0] = yaw
    f32(at + 20)[0] = 0
    f32(at + 36)[0] = 250
    f32(at + 40)[0] = -100
    i32(at + 48)[0] = bit.bor(1, bit.lshift(1, 1))   -- attack and jump held
end

local input = alloc(512)
u32(addr(input) + 240)[0] = addr(commands)

-- IN_ActivateMouse thunk: mov ecx, <input>; ret
local thunk = alloc(16)
ffi.cast("uint8_t*", thunk)[0] = 0xB9
u32(addr(thunk) + 1)[0] = addr(input)
ffi.cast("uint8_t*", thunk)[5] = 0xC3

-- stand-in for the original WriteUsercmdDeltaToBuffer ---------------------
local original_calls = {}
local original_cb = ffi.cast("bool(__fastcall*)(void*, void*, int, void*, int, int, bool)",
    function(_this, _edx, _slot, _buf, from, to, isnew)
        original_calls[#original_calls + 1] = { from = from, to = to, isnew = isnew }
        return true
    end)

-- stand-in for client.dll WriteUsercmd; cdecl, so it does not pop the arg
local writer_calls = 0
local writer_cb = ffi.cast("void(__cdecl*)(void)", function()
    writer_calls = writer_calls + 1
end)

local vtable = alloc(64 * 4)
u32(addr(vtable) + 16 * 4)[0] = addr(thunk)
u32(addr(vtable) + 24 * 4)[0] = addr(original_cb)
local client_object = alloc(8)
u32(addr(client_object))[0] = addr(vtable)

-- bf_write with CL_SendMove's locals below it -----------------------------
local frame = alloc(256)
local buf = addr(frame) + 64
local backup_slot = i32(buf - 48)
local new_slot = i32(buf - 44)

--========================================================================--
stub.install({
    create_interface = function(module, name)
        if module == "client.dll" and name == "VClient018" then return client_object end
        return nil
    end,
    find_signature = function() return writer_cb end,
})
stub.world.commandack = 990
stub.world.tick = 7000

assert(loadfile(script))()

stub.set("Extended yaw", true)
stub.set("Keep tail while firing", true)     -- the fixture holds attack
stub.set("Log tail packets", true)

local cmd = stub.command()
cmd.command_number = 1000
stub.fire("setup_command", cmd)

local hooked = u32(addr(vtable) + 24 * 4)[0]
assert(hooked ~= addr(original_cb), "hook was not installed")
print("hook installed")

-- one backup plus six choked commands, ending at 1006
local first, backups, choked = 1000, 1, 6
for number = first, first + backups + choked - 1 do
    seed_command(number, 30, 5)
end
backup_slot[0] = backups
new_slot[0] = choked

local entry = ffi.cast("bool(__thiscall*)(void*, int, void*, int, int, bool)",
                       ffi.cast("void*", hooked))
local result = entry(client_object, 0, ffi.cast("void*", buf), -1, first, true)

print(string.format("result=%s  new_commands %d -> %d", tostring(result), choked, new_slot[0]))
print(string.format("original writes=%d, tail writes=%d", #original_calls, writer_calls))

assert(result == true, "the serialiser bailed out")
assert(new_slot[0] == stub.world.process_ticks + 1,
       "the new-command count was not raised to the server budget")
assert(#original_calls == backups + choked, "not every real command was serialised")
assert(writer_calls == new_slot[0] - choked, "wrong number of tail commands")
assert(original_calls[1].from == -1 and original_calls[1].to == first)
assert(original_calls[1].isnew == false, "the backup command must not be marked new")
assert(original_calls[2].from == first and original_calls[2].isnew == true)

-- the same packet must never be extended twice
writer_calls, original_calls = 0, {}
new_slot[0] = choked
assert(entry(client_object, 0, ffi.cast("void*", buf), -1, first, true) == true)
assert(writer_calls == 0, "the same packet was extended twice")
print("duplicate packet ignored")

-- a non-opening call passes straight through
assert(entry(client_object, 0, ffi.cast("void*", buf), first, first + 1, true) == true)

-- below the choke threshold the packet is left alone
stub.set("Minimum choke", 8)
cmd.command_number = 1100
stub.fire("setup_command", cmd)
writer_calls = 0
backup_slot[0], new_slot[0] = backups, choked
local untouched_first = 1100
for number = untouched_first, untouched_first + backups + choked - 1 do
    seed_command(number, 30, 5)
end
assert(entry(client_object, 0, ffi.cast("void*", buf), -1, untouched_first, true) == true)
assert(writer_calls == 0, "a packet below the choke threshold was extended")
assert(new_slot[0] == choked, "the command count was changed below the threshold")
print("choke threshold respected")

stub.shutdown()
assert(u32(addr(vtable) + 24 * 4)[0] == addr(original_cb), "the hook was not removed")
print("hook removed")
print("== extended_yaw_test passed")
