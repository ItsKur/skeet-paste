--[[ anti_afk.lua -- defeat a server's spectator idle kick.

    Servers running an AFK manager drop you with "you were in spectator for
    too long" once your usercmd stops changing. setup_command cannot help: a
    spectator has MOVETYPE_OBSERVER, so the hook's command pipeline takes the
    restricted-player path and never reaches the script phase (see
    command_player_restricted in src/client/command_orchestrator.cpp).

    pre_render still runs there, and client.camera_angles writes the engine
    view angles that the next usercmd carries, so flipping the yaw by a tenth
    of a degree every NUDGE_INTERVAL seconds keeps the server's idle timer
    reset. The flip alternates, so the camera never drifts and two
    consecutive samples of the angle never match.

    Control lives in the Lua tab, column B.
]]

local TEAM_SPECTATOR = 1
local NUDGE_INTERVAL = 20    -- seconds; well inside the usual 60 s timeout
local NUDGE_DEGREES  = 0.1   -- below the smallest camera step a player sees
local RECHECK        = 1     -- how often to look again while not spectating

local ui_enabled = ui.new_checkbox("Lua", "B", "Anti-AFK kick")

local next_nudge, side = 0, 1

local function nudge()
    if not ui.get(ui_enabled) then return end

    local time = globals.realtime()
    if time < next_nudge then return end

    local player = entity.get_local_player()
    if not player or entity.get_prop(player, "m_iTeam") ~= TEAM_SPECTATOR then
        next_nudge = time + RECHECK
        return
    end

    local pitch, yaw = client.camera_angles()
    if not pitch then return end

    next_nudge = time + NUDGE_INTERVAL
    client.camera_angles(pitch, yaw + side * NUDGE_DEGREES)
    side = -side
end

client.set_event_callback("pre_render", nudge)
