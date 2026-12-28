-- Everybody's place, time and name over the race that has just ended, while the cameras go round. Places, colours and letters are the
-- original's. Whoever has finished online sees it already while other players still ride.

local results = require("menus/results")

local LEFT, VALUE_LEFT, NAME_LEFT = 72, 100, 160
local TOP, STEP, MOST = 36, 15, 10
local PLAYER, COMPUTER = color(1, 100 / 255, 0, 240 / 255), color(1, 1, 50 / 255, 240 / 255)

local function isWaiting(race)
    local has_finished = false
    for _, rider in ipairs(race.ownRiders()) do
        if not (rider.isFinished() or rider.isWrecked() or rider.isBusted()) then
            return false
        end
        has_finished = has_finished or rider.isFinished()
    end
    return has_finished
end

-- The first ones, and below them the players who are further down.
local function shownLines()
    local all = results.linesOf()
    local shown, players_below = {}, 0
    for _, line in ipairs(all) do
        players_below = players_below + (line.is_player and 1 or 0)
    end
    for _, line in ipairs(all) do
        if #shown < MOST - players_below or (line.is_player and #shown < MOST) then
            table.insert(shown, line)
            players_below = players_below - (line.is_player and 1 or 0)
        end
    end
    return shown
end

return function(view)
    local race = view.race
    if race.phase() ~= RacePhase.OVER and not (online.isOnline() and race.phase() == RacePhase.RACING and isWaiting(race)) then
        return
    end
    local left = view.width / 2 - 160
    local look = { font = Font.ORIGINAL_SMALL, size = draw.fontSize(Font.ORIGINAL_SMALL), shadow = true }
    for i, line in ipairs(shownLines()) do
        local y = TOP + (i - 1) * STEP
        look.color = line.is_player and PLAYER or COMPUTER
        draw.text(line.place, left + LEFT, y, look)
        draw.text(line.value, left + (line.place == "" and LEFT or VALUE_LEFT), y, look)
        draw.text(line.name, left + NAME_LEFT, y, look)
    end
end
