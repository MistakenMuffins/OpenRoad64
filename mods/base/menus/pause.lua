-- The menu of a race. Online the race goes on behind it.

-- The host's players end the race for everybody and all stay together; the others leave the online game.
local function leaveKey()
    if not online.isOnline() then
        return "race.pause.leave"
    end
    return online.isHost() and "race.pause.end_race" or "multiplayer.exit"
end

menu.add("base:pause", {
    title = function() return langText(game.canStop() and "race.pause.title" or "race.pause.no_stop") end,
    rows = function()
        return {
            { kind = Row.ACTION, label_key = "race.pause.go_on", on_use = game.resume },
            game.canRestart() and { kind = Row.ACTION, label_key = "race.pause.restart", on_use = game.restart },
            { kind = Row.ACTION, label_key = "race.pause.camera", on_use = function() menu.open("base:camera") end },
            { kind = Row.ACTION, label_key = "race.pause.settings", on_use = game.openSettings },
            { kind = Row.ACTION, label_key = "race.pause.debug", on_use = game.openDebug },
            { kind = Row.ACTION, key = "leave", label_key = leaveKey(), on_use = game.leave },
        }
    end,
})

-- At the bottom, so that the bike can be seen.
menu.add("base:camera", {
    look = Look.BOTTOM,
    rows = function()
        return {
            { kind = Row.CHOICE, label_key = "race.camera.height", on_change = camera.tilt },
            { kind = Row.CHOICE, label_key = "race.camera.distance", on_change = camera.zoom },
            { kind = Row.ACTION, label_key = "race.camera.reset", on_use = camera.reset },
            { kind = Row.ACTION, label_key = "race.camera.done", on_use = menu.close },
        }
    end,
    on_wheel = camera.zoom,
})
