-- Exercises lua/anti_afk.lua: the gate, the interval and the alternating flip.
--
-- Run with tools/lua_host.c:
--   lua_host.exe tests/lua/anti_afk_test.lua tests/lua lua/anti_afk.lua

local base = arg[1] or "tests/lua"
local script = arg[2] or "lua/anti_afk.lua"

package.path = base .. "/?.lua;" .. package.path
local stub = require("skeet_stub")

stub.install()
assert(loadfile(script))()

local world = stub.world
local function frame() stub.fire("pre_render") end

-- 1. disabled: never touches the camera, even in spectator ----------------
world.team, world.time = 1, 100
frame()
assert(world.camera[2] == 90, "nudged while the feature was off")

stub.set("Anti-AFK kick", true)

-- 2. on a team: nothing to bypass -----------------------------------------
world.team, world.time = 2, 101
frame()
assert(world.camera[2] == 90, "nudged while on a team")

-- 3. in spectator: one nudge, small enough to be invisible -----------------
world.team, world.time = 1, 103
frame()
local first = world.camera[2]
assert(first ~= 90, "no nudge in spectator")
assert(math.abs(first - 90) <= 0.1, "nudge is visible: " .. first)

-- 4. inside the interval: quiet -------------------------------------------
world.time = 110
frame()
assert(world.camera[2] == first, "nudged inside the interval")

-- 5. next interval: the flip returns the yaw, so no drift and consecutive
--    samples still differ -------------------------------------------------
world.time = 125
frame()
assert(math.abs(world.camera[2] - 90) < 1e-9, "the flip did not return the yaw")
assert(world.camera[2] ~= first, "two nudges in a row produced the same angle")

-- 6. leaving spectator stops it, and the pitch is left alone --------------
assert(world.camera[1] == 0, "the nudge moved the pitch")
world.team, world.time = 3, 200
frame()
assert(math.abs(world.camera[2] - 90) < 1e-9, "nudged after leaving spectator")

print("== anti_afk passed")
