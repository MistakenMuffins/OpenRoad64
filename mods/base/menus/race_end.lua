-- The end of every race: it goes on behind this, with everybody's place and time over it (hud/results.lua), until somebody goes on
-- to the pages after it.

local TOP, HEIGHT = 208, 18

menu.add("base:race_end", {
    look = Look.GAME,
    size = 10,
    first_key = "go_on",
    wait = 1,  -- whoever still rides can't close it by accident
    rows = function()
        local last = replay.last()
        local is_saved = last ~= nil and last.is_saved
        return {
            {
                kind = Row.ACTION, key = "save", label_key = is_saved and "race.end.saved" or "race.end.save", is_enabled = last ~= nil and not is_saved,
                x = 10, y = TOP, width = 92, height = HEIGHT, has_brackets = true,
                on_use = function()
                    local problem = replay.save()
                    if problem then
                        menu.showMessage(problem)
                    else
                        menu.select("go_on")
                    end
                end,
            },
            {
                kind = Row.ACTION, key = "highlights", label_key = "race.end.highlights", is_enabled = last ~= nil and last.has_crashes,
                x = 112, y = TOP, width = 118, height = HEIGHT, has_brackets = true, on_use = game.watchCrashes,
            },
            {
                kind = Row.ACTION, key = "go_on", label_key = "big_game.go_on",
                x = 240, y = TOP, width = 70, height = HEIGHT, has_brackets = true, on_use = game.resume,
            },
        }
    end,
    on_back = function() game.resume() end,
})
