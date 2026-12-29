-- How everybody has done in a race: for the list at its end (hud/results.lua) and the page after it.

local racers = require("hud/racers")
local original = require("menus/original")

local results = {}

local function outText(rider)
    return rider.isWrecked() and langText("race.hud.wrecked") or rider.isBusted() and langText("race.results.busted") or nil
end

-- Players who are the police come with how many they have caught, and then who got away. Elsewhere nothing
-- for who still rides.
local function valueOf(rider)
    if race.mode() == GameMode.COP then
        if rider.isPolice() then
            return langText("race.results.caught", { n = rider.score() }), false
        end
        return langText(outText(rider) and "race.results.busted" or "race.results.escaped"), false
    elseif racers.hasScore(race) then
        return langText("race.hud.points", { n = rider.score() }), true
    elseif rider.isFinished() then
        return race.timeText(rider.time()), true
    end
    return outText(rider), false
end

-- { place =, value =, name =, is_player = } of each rider, the first one first. `place` is a text, "" for who has none. Who still rides
-- as the race ends isn't in it, as in the original.
function results.linesOf()
    local lines = {}
    for place, rider in ipairs(race.results()) do
        local value, has_place = valueOf(rider)
        if value then
            table.insert(lines, { place = has_place and original.place(place) or "", value = value, name = rider.name(), is_player = rider.control() == RiderControl.PLAYER })
        end
    end
    return lines
end

-- The player's own one, if he rides alone at this PC: { place =, result =, has_result = }. Kept, as nobody can ask about a race once
-- it has been left.
local own = { place = 1, result = "", has_result = false }

events.onRaceEnd(function()
    for place, rider in ipairs(race.results()) do
        if rider == race.ownRiders()[1] then
            local value, has_place = valueOf(rider)
            own = { place = place, result = value or langText("race.results.missing"), has_result = has_place }
        end
    end
end)

function results.own()
    return own
end

return results
