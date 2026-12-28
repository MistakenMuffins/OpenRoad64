-- The base game's menus and HUD. Each menu and each piece has a name, so that a mod can replace or change it. How this
-- works is in docs/modding.md, in the chapter "HUD and menus".

require("menus/intro")
require("menus/main")
require("menus/credits")
require("menus/big_game")
require("menus/multiplayer")
require("menus/thrash")
require("menus/race")
require("menus/loading")
require("menus/pause")
require("menus/race_end")
require("menus/results")
require("menus/statistics")
require("menus/race_out")
require("menus/online")
require("menus/replays")

local STYLES = { [HudStyle.N64] = require("hud/n64"), [HudStyle.PLAIN] = require("hud/plain") }

-- In the order in which they are drawn. Not every style has all of them. The style is asked for in every picture, so the
-- player can change it in the middle of a race. Once it is over there is only the list of everybody.
local PIECES = {
    "speedometer", "health", "weapon", "sign", "time", "place", "lap", "score", "status", "it", "finish_distance", "gap", "messages",
}

for _, name in ipairs(PIECES) do
    hud.add("base:" .. name, function(view)
        local drawPiece = STYLES[settings.hud()][name]
        if drawPiece and view.race.phase() ~= RacePhase.OVER then
            drawPiece(view)
        end
    end)
end

-- In the middle of the window, whatever the number of players. The original has no sign for the start itself.
hud.add("base:countdown", function(view)
    local number = view.race.countdown()
    if number and number > 0 then
        local picture = "base:sprite_countdown_" .. number
        local width, height = draw.pictureSize(picture)
        draw.picture(picture, (view.width - width) / 2, (view.height - height) / 2)
    end
end, { whole_window = true })

hud.add("base:results", require("hud/results"), { whole_window = true })
hud.add("base:chat", require("hud/chat"), { whole_window = true })
