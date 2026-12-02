--[[ persistence_extras.lua -- small movement/animation features for skeet.

    Companion to extended_yaw.lua. Four self-contained features taken from
    the persistence (neverlose) feature set and rewritten against skeet's
    Lua API:

      * Fast ladder      -- faithful port of its LadderMove solver.
      * Pitch on land    -- neutralises the landing pose parameter.
      * LBY breaker      -- micro moves that force lower-body-yaw updates.
                            Our own implementation: the reference version is
                            welded to its packet rewriter. Useful because it
                            keeps working on servers where the extended yaw
                            tail is patched out.
      * Quick edge stop  -- stop before walking off a ledge. Approximated
                            with a downward trace instead of a full movement
                            simulation, which skeet's API does not expose.

    Controls live in the Lua tab, column B.
]]

local bit = require("bit")

local abs, min, max = math.abs, math.min, math.max
local sin, cos, rad, deg, sqrt, atan2, fmod =
    math.sin, math.cos, math.rad, math.deg, math.sqrt, math.atan2, math.fmod

local MOVETYPE_LADDER = 9
local FL_ONGROUND     = 1
local FL_DUCKING      = 2
local LADDER_PITCH    = 89
local MAX_MOVE        = 450
local EPSILON         = 0.0001
local POSE_LAND       = 12      -- the pose parameter the landing blend drives

local function normalize_yaw(angle)
    if angle ~= angle then return 0 end
    angle = fmod(angle + 180, 360)
    if angle < 0 then angle = angle + 360 end
    return angle - 180
end

--==========================================================================
-- menu
--==========================================================================

local TAB, COLUMN = "Lua", "B"

local ui_ladder      = ui.new_checkbox(TAB, COLUMN, "Fast ladder")
local ui_pitch_land  = ui.new_checkbox(TAB, COLUMN, "Pitch on land")
local ui_land_time   = ui.new_slider(TAB, COLUMN, "Land duration", 1, 20, 4, true, "t", 1)
local ui_lby         = ui.new_checkbox(TAB, COLUMN, "LBY breaker")
local ui_lby_every   = ui.new_slider(TAB, COLUMN, "Break every", 2, 64, 16, true, "t")
local ui_lby_amount  = ui.new_slider(TAB, COLUMN, "Micro move", 1, 10, 2, true, nil, 1)
local ui_edge_stop   = ui.new_checkbox(TAB, COLUMN, "Quick edge stop")
local ui_edge_ticks  = ui.new_slider(TAB, COLUMN, "Edge lookahead", 1, 12, 5, true, "t")

local function refresh_visibility()
    ui.set_visible(ui_land_time, ui.get(ui_pitch_land))
    local lby = ui.get(ui_lby)
    ui.set_visible(ui_lby_every, lby)
    ui.set_visible(ui_lby_amount, lby)
    ui.set_visible(ui_edge_ticks, ui.get(ui_edge_stop))
end

ui.set_callback(ui_pitch_land, refresh_visibility)
ui.set_callback(ui_lby, refresh_visibility)
ui.set_callback(ui_edge_stop, refresh_visibility)
refresh_visibility()

--==========================================================================
-- shared helpers
--==========================================================================

local function pressed(value)
    return value == true or value == 1
end

local function local_player()
    local player = entity.get_local_player()
    if not player or not entity.is_alive(player) then return nil end
    return player
end

--==========================================================================
-- fast ladder
--
-- CGameMovement::LadderMove projects the wish direction onto the ladder
-- plane; the component along the ladder normal decides whether the player
-- climbs or descends. The port keeps the original solver verbatim and only
-- swaps the entity accessors.
--==========================================================================

local climb_direction = 0

local function ladder_climb_scalar(cmd, nx, ny, nz)
    local forward = (pressed(cmd.in_forward) and 1 or 0) - (pressed(cmd.in_back) and 1 or 0)
    local side = (pressed(cmd.in_moveright) and 1 or 0) - (pressed(cmd.in_moveleft) and 1 or 0)

    local sp, cp = sin(rad(cmd.pitch)), cos(rad(cmd.pitch))
    local sy, cy = sin(rad(cmd.yaw)), cos(rad(cmd.yaw))
    local sr, cr = sin(rad(cmd.roll or 0)), cos(rad(cmd.roll or 0))

    local wish_x = (cp * cy) * forward + ((-sr * sp) * cy + cr * sy) * side
    local wish_y = (cp * sy) * forward + ((-sr * sp) * sy - cr * cy) * side
    local wish_z = -sp * forward - (sr * cp) * side

    local flat = sqrt(nx * nx + ny * ny)
    if flat <= EPSILON then return 0 end

    local length = sqrt(flat * flat + nz * nz)
    local along = ((wish_x * nx + wish_y * ny) + wish_z * nz) / length
    return wish_z - (along * (nz + flat)) / length
end

local function fast_ladder(cmd)
    climb_direction = 0
    if not ui.get(ui_ladder) then return end
    if cmd.forwardmove == 0 and cmd.sidemove == 0 then return end

    local player = local_player()
    if not player then return end
    if entity.get_prop(player, "m_MoveType") ~= MOVETYPE_LADDER then return end
    if bit.band(entity.get_prop(player, "m_fFlags") or 0, FL_ONGROUND) == FL_ONGROUND then
        return
    end

    local weapon = entity.get_player_weapon(player)
    if not weapon then return end
    local throw_time = entity.get_prop(weapon, "m_fThrowTime")
    if throw_time and throw_time > 0 then return end

    local nx, ny, nz = entity.get_prop(player, "m_vecLadderNormal")
    if nx == nil then return end

    local scalar = ladder_climb_scalar(cmd, nx, ny, nz)
    if abs(scalar) <= EPSILON then return end

    local normal_yaw = deg(atan2(ny, nx))
    local view = rad(cmd.yaw)
    local flipped = (sin(view) * -nx - cos(view) * -ny) < 0
    local climbing = scalar > 0

    climb_direction = climbing and 1 or -1

    cmd.in_back = climbing
    cmd.in_forward = not climbing
    cmd.in_moveleft = flipped == climbing
    cmd.in_moveright = flipped ~= climbing

    cmd.pitch = LADDER_PITCH
    cmd.yaw = normalize_yaw(normal_yaw + (flipped and 90 or -90))
    cmd.move_yaw = cmd.yaw
    cmd.forwardmove = (climbing and -1 or 1) * MAX_MOVE
    cmd.sidemove = (flipped == climbing and -1 or 1) * MAX_MOVE
end

--==========================================================================
-- pitch on land
--
-- The landing blend drives a pose parameter that tilts the server-side
-- model while the land animation plays. Pinning it to the neutral 0.5 for
-- a few ticks after touchdown keeps the hitbox where the eyes are.
--==========================================================================

local land = {
    player = nil,
    jump_pressed = false,
    was_grounded = true,
    land_until = 0,
}

local function reset_land()
    land.player = nil
    land.was_grounded = true
    land.land_until = 0
end

local function pitch_on_land()
    if not ui.get(ui_pitch_land) then
        if land.player ~= nil then reset_land() end
        return
    end

    local player = local_player()
    if not player then
        if land.player ~= nil then reset_land() end
        return
    end

    if land.player ~= player then
        reset_land()
        land.player = player
    end

    local flags = entity.get_prop(player, "m_fFlags")
    if flags == nil then return end
    local grounded = bit.band(flags, FL_ONGROUND) == FL_ONGROUND

    -- the reference reads the anim state's `landing` flag, which skeet's Lua
    -- API does not expose; the airborne -> grounded transition opens the same
    -- window.
    if land.jump_pressed then
        land.land_until = 0
    elseif grounded and not land.was_grounded then
        land.land_until = globals.realtime() + ui.get(ui_land_time) * globals.tickinterval()
    end
    land.was_grounded = grounded

    if globals.realtime() < land.land_until then
        entity.set_prop(player, "m_flPoseParameter", 0.5, POSE_LAND)
    end
end

--==========================================================================
-- LBY breaker (micro moves)
--
-- The server only re-aims m_flLowerBodyYawTarget at the eye yaw when the
-- player's horizontal speed passes its walk threshold, otherwise it waits
-- out the standing timer. A movement value just above that threshold
-- restarts the update without displacing the player noticeably, which
-- breaks the fake even where the extended yaw tail has been patched.
--==========================================================================

local lby = { side = 1, last_break = 0 }

local function lby_breaker(cmd)
    if not ui.get(ui_lby) then return end

    local player = local_player()
    if not player then return end

    local flags = entity.get_prop(player, "m_fFlags") or 0
    if bit.band(flags, FL_ONGROUND) ~= FL_ONGROUND then return end
    if bit.band(flags, FL_DUCKING) == FL_DUCKING then return end

    -- only while standing still; real movement updates the LBY anyway
    local vx, vy = entity.get_prop(player, "m_vecVelocity")
    if vx == nil then return end
    if (vx * vx + vy * vy) > 4 then return end
    if cmd.forwardmove ~= 0 or cmd.sidemove ~= 0 then return end

    local tick = globals.tickcount() or 0
    if tick - lby.last_break < ui.get(ui_lby_every) then return end
    lby.last_break = tick

    local amount = ui.get(ui_lby_amount)
    cmd.forwardmove = amount * lby.side
    cmd.sidemove = 0
    lby.side = -lby.side
end

--==========================================================================
-- quick edge stop
--
-- Walk the current velocity forward a few ticks and trace straight down
-- from there. Nothing underneath means the next steps leave the surface,
-- so the movement input is dropped for this command.
--==========================================================================

local function quick_edge_stop(cmd)
    if not ui.get(ui_edge_stop) then return end
    if cmd.forwardmove == 0 and cmd.sidemove == 0 then return end

    local player = local_player()
    if not player then return end

    local flags = entity.get_prop(player, "m_fFlags") or 0
    if bit.band(flags, FL_ONGROUND) ~= FL_ONGROUND then return end

    local vx, vy = entity.get_prop(player, "m_vecVelocity")
    if vx == nil then return end
    if (vx * vx + vy * vy) < 100 then return end

    local ox, oy, oz = entity.get_origin(player)
    if ox == nil then return end

    local ahead = ui.get(ui_edge_ticks) * (globals.tickinterval() or 0.015625)
    local tx, ty = ox + vx * ahead, oy + vy * ahead

    -- a step down of more than the step height means the ground is gone
    local fraction = client.trace_line(player, tx, ty, oz + 2, tx, ty, oz - 20)
    if fraction == nil or fraction < 1 then return end

    cmd.forwardmove = 0
    cmd.sidemove = 0
    cmd.in_forward = false
    cmd.in_back = false
    cmd.in_moveleft = false
    cmd.in_moveright = false
end

--==========================================================================
-- events
--==========================================================================

client.set_event_callback("setup_command", function(cmd)
    land.jump_pressed = pressed(cmd.in_jump)

    -- edge stop first: fast ladder overrides movement wholesale, and the LBY
    -- breaker must not re-add movement that the edge stop just removed.
    quick_edge_stop(cmd)
    lby_breaker(cmd)
    fast_ladder(cmd)
end)

client.set_event_callback("pre_render", pitch_on_land)

client.set_event_callback("level_init", function()
    reset_land()
    climb_direction = 0
    lby.last_break = 0
end)
