-- Everybody's place and time, or their points where those decide, once the race is over. Players who are the police come first,
-- with how many they have caught, and then who got away.

local racers = require("hud/racers")
local deeds = require("menus/deeds")
local statistics = require("menus/statistics")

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

-- What the police have done together. Who is wrecked is caught, too.
local function addPoliceRows(rows)
    local caught, at_large = 0, 0
    for _, rider in ipairs(race.results()) do
        if not rider.isPolice() then
            if rider.isBusted() or rider.isWrecked() then
                caught = caught + 1
            else
                at_large = at_large + 1
            end
        end
    end
    local function show(key, text_key, count)
        table.insert(rows, { kind = Row.INFO, key = key, label = "", value = langText(text_key), right = count, color = Color.CREAM })
    end
    show("caught", "race.results.caught_by_all", caught)
    if at_large > 0 then
        show("at_large", "race.results.at_large", at_large)
    else
        show("at_large", "race.results.nobody_got_away", "")
    end
end

local function goOn()
    if statistics.areShown() then
        statistics.open()
    else
        game.leave()
    end
end

menu.add("base:results", {
    title_key = "race.results.title",
    help_key = "race.results.go_on",
    width = 222,
    value_left = 15,
    top = 44,
    wait = 1,  -- whoever still rides can't close it by accident
    rows = function()
        deeds.has_seen_end = true
        local is_own = {}
        for _, rider in ipairs(race.ownRiders()) do
            is_own[rider] = true
        end
        local rows = {}
        for place, rider in ipairs(race.results()) do
            table.insert(rows, {
                kind = Row.INFO, key = "place_" .. place, label = place, value = rider.name(), right = resultText(rider),
                color = is_own[rider] and Color.CREAM or Color.DIM,
            })
        end
        if race.mode() == GameMode.COP then
            addPoliceRows(rows)
        end
        return rows
    end,
    on_click = goOn,
    on_back = goOn,
})
