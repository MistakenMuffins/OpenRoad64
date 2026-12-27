-- Everybody's place and time, or their points where those decide, once the race is over.

local racers = require("hud/racers")

local function resultText(rider)
    if racers.hasScore(race) then
        return langText("race.hud.points", { n = rider.score() })
    end
    if rider.isFinished() then
        return race.timeText(rider.time())
    end
    return langText(rider.isWrecked() and "race.hud.wrecked" or "race.results.not_finished")
end

menu.add("base:results", {
    title_key = "race.results.title",
    help_key = "race.results.go_on",
    width = 222,
    value_left = 15,
    top = 44,
    wait = 1,  -- whoever still rides can't close it by accident
    rows = function()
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
        return rows
    end,
    on_click = function() game.leave() end,
    on_back = game.leave,
})
