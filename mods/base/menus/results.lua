-- The first page after a race that was over: everybody's place and time, or their points where those decide. Players who are the
-- police come first, with how many they have caught, and then who got away.

local racers = require("hud/racers")
local sheet = require("menus/sheet")
local deeds = require("menus/deeds")

-- Of the last race that was over, as nobody can ask about it once it has been left: { place =, name =, result =, has_result =,
-- is_own = } of each rider.
local places = {}

local function resultText(rider)
    if race.mode() == GameMode.COP then
        if rider.isPolice() then
            return langText("race.results.caught", { n = rider.score() })
        end
        return langText((rider.isBusted() or rider.isWrecked()) and "race.results.busted" or "race.results.escaped")
    end
    if racers.hasScore(race) then
        return langText("race.hud.points", { n = rider.score() })
    end
    if rider.isFinished() then
        return race.timeText(rider.time())
    end
    return langText(rider.isWrecked() and "race.hud.wrecked" or rider.isBusted() and "race.results.busted" or "race.results.not_finished")
end

events.onRaceEnd(function()
    local is_own = {}
    for _, rider in ipairs(race.ownRiders()) do
        is_own[rider] = true
    end
    places = {}
    for place, rider in ipairs(race.results()) do
        table.insert(places, {
            place = place, name = rider.name(), result = resultText(rider), is_own = is_own[rider] == true,
            has_result = rider.isFinished() or racers.hasScore(race),
        })
    end
end)

sheet.addPage("base:results", {
    title_key = "race.results.title",
    wait = 1,  -- whoever still rides can't close it by accident
    lines = function()
        deeds.has_seen_end = true
        local lines = {}
        for _, entry in ipairs(places) do
            table.insert(lines, { number = entry.place, text = entry.name, right = entry.result, color = entry.is_own and Color.WHITE or sheet.GREY })
        end
        return lines
    end,
})

local results = {}

-- The player's own entry if he rides alone at this PC.
function results.own()
    for _, entry in ipairs(places) do
        if entry.is_own then
            return entry
        end
    end
end

return results
