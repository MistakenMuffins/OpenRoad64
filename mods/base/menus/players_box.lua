-- The small box in a lower corner, over all pages of an online game before the race: who is there, and while everybody picks
-- a bike, who is ready.

local LEFT, TOP, WIDTH, LINE = 190, 170, 103, 8  -- from where a 4:3 picture begins
local LEFT_WITH_BIKE, TOP_WITH_BIKE = 40, 166      -- where the bike isn't
local MOST_NAMES = 4
local TITLE = { size = 5.5, color = Color.CREAM }
local NAME = { size = 5.5, color = Color.DIM }
local READY = { size = 5.5, color = color(0.5, 1, 0.5) }
local SHADE = color(0, 0, 0, 0.55)

local function titleText(is_picking)
    if is_picking then
        return langText("race.picking")
    elseif online.isHost() then
        return langText("multiplayer.waiting")
    end
    return langText(online.isRaceOn() and "race.lobby.race_on" or "multiplayer.host_chooses")
end

-- `wanted_top`: where the page has something else at the usual place.
return function(view, wanted_top)
    if not online.isConnected() then
        return
    end
    local players = online.players()
    local is_picking = online.isPicking()
    local left = view.width / 2 - 160 + (is_picking and LEFT_WITH_BIKE or LEFT)
    local top = wanted_top or is_picking and TOP_WITH_BIKE or TOP
    local shown = #players > MOST_NAMES and MOST_NAMES - 1 or #players
    local lines = 1 + math.min(#players, MOST_NAMES)
    draw.box(left, top, WIDTH, lines * LINE + 5, SHADE)
    draw.text(titleText(is_picking), left + 4, top + 3, TITLE)
    for i = 1, shown do
        draw.text(players[i].name, left + 4, top + 3 + i * LINE, is_picking and players[i].is_ready and READY or NAME)
    end
    if shown < #players then
        draw.text(langText("multiplayer.more_players", { n = #players - shown }), left + 4, top + 3 + (shown + 1) * LINE, NAME)
    end
end
