-- Exercises lua/persistence_extras.lua with every feature enabled across a
-- few player states.
--
-- Run with tools/lua_host.c:
--   lua_host.exe tests/lua/extras_test.lua tests/lua lua/persistence_extras.lua

local base = arg[1] or "tests/lua"
local script = arg[2] or "lua/persistence_extras.lua"

package.path = base .. "/?.lua;" .. package.path
local stub = require("skeet_stub")

stub.install()
assert(loadfile(script))()

for _, label in ipairs({ "Fast ladder", "Pitch on land", "LBY breaker", "Quick edge stop" }) do
    stub.set(label, true)
end

local world = stub.world

local function tick()
    local cmd = stub.command()
    stub.fire("setup_command", cmd)
    return cmd
end

-- 1. standing still: the LBY breaker injects a micro move -----------------
world.tick = 1000
local idle = tick()
assert(idle.forwardmove ~= 0, "the LBY breaker did not inject a micro move")
print(string.format("lby micro move: forwardmove=%.2f", idle.forwardmove))

world.tick = 1001
assert(tick().forwardmove == 0, "the LBY breaker fired inside its interval")

world.tick = 1100
local flipped = tick()
assert(flipped.forwardmove ~= 0
       and (flipped.forwardmove < 0) ~= (idle.forwardmove < 0),
       "the LBY breaker did not alternate sides")
print("lby interval and alternation ok")

-- it must stay out of the way while the player really moves
world.tick = 1200
local moving = stub.command()
moving.forwardmove = 450
stub.fire("setup_command", moving)
assert(moving.forwardmove == 450, "the LBY breaker overrode real movement")

-- 2. running at a ledge: the movement input is dropped --------------------
world.velocity = { 250, 0, 0 }
world.trace_fraction = 1
world.tick = 2000
local edge = stub.command()
edge.forwardmove, edge.in_forward = 450, true
stub.fire("setup_command", edge)
assert(edge.forwardmove == 0 and edge.in_forward == 0, "quick edge stop did not stop")
print("quick edge stop ok")

world.trace_fraction = 0.3
world.tick = 2100
local ground = stub.command()
ground.forwardmove, ground.in_forward = 450, true
stub.fire("setup_command", ground)
assert(ground.forwardmove == 450, "quick edge stop fired over solid ground")
print("quick edge stop leaves solid ground alone")

-- 3. on a ladder: fast ladder rewrites the whole move ---------------------
world.movetype = 9     -- MOVETYPE_LADDER
world.flags = 0
world.velocity = { 0, 0, -100 }
world.tick = 3000
local ladder = stub.command()
ladder.forwardmove, ladder.in_forward = 450, true
stub.fire("setup_command", ladder)
assert(ladder.pitch == 89, "fast ladder did not set its pitch")
assert(math.abs(ladder.forwardmove) == 450 and math.abs(ladder.sidemove) == 450,
       "fast ladder did not set both move axes")
assert(ladder.move_yaw == ladder.yaw, "fast ladder left move_yaw behind")
assert(ladder.in_forward ~= ladder.in_back, "fast ladder set contradictory buttons")
print(string.format("fast ladder: yaw=%.1f fwd=%.0f side=%.0f",
                    ladder.yaw, ladder.forwardmove, ladder.sidemove))

-- a ladder without input is left alone
world.tick = 3100
local drifting = stub.command()
stub.fire("setup_command", drifting)
assert(drifting.pitch ~= 89, "fast ladder fired without movement input")

-- 4. pitch on land: airborne, then grounded, opens the pose window --------
world.movetype = 2
world.flags = 0
world.time = 20
tick()
stub.fire("pre_render")
world.flags = 1
tick()
local before = stub.pose_writes
stub.fire("pre_render")
assert(stub.pose_writes > before, "pitch on land did not pin the pose parameter")
print(string.format("pitch on land: pose writes=%d", stub.pose_writes - before))

-- the window closes again
world.time = world.time + 10
local settled = stub.pose_writes
stub.fire("pre_render")
assert(stub.pose_writes == settled, "pitch on land kept writing after its window")
print("pitch on land window closes")

stub.fire("level_init")
stub.shutdown()
print("== extras_test passed")
