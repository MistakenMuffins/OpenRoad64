-- The menu of a race, over the picture where it stands still, as in the original. Online the race goes on behind it.

local original = require("menus/original")

local SIZE = 0.9 * original.LARGE
local LOUDEST = 10

-- The host's players end the race for everybody and all stay together; the others leave the online game.
local function leaveKey()
    if not online.isOnline() then
        return "race.pause.quit"
    end
    if not online.isHost() then
        return "multiplayer.exit"
    end
    return race.mode() == GameMode.FREE_ROAM and "race.pause.end_ride" or "race.pause.end_race"
end

-- Rows from mods go below these.
menu.add("base:pause", {
    look = Look.GAME,
    left = 120, top = 184, bottom = 230, size = original.SMALL,
    rows = function()
        return {
            { kind = Row.ACTION, label_key = "race.pause.go_on", x = 120, y = 56, size = SIZE, on_use = game.resume },
            {
                kind = Row.ACTION, key = "leave", label_key = leaveKey(), x = 120, y = 88, size = SIZE,
                on_use = function()
                    -- Only there it costs anything: once the race has started, as much as a wreck.
                    if game.isBigGame() then
                        menu.open("base:pause_quit")
                    else
                        game.leave()
                    end
                end,
            },
            { kind = Row.ACTION, key = "options", label_key = "main.options", x = 120, y = 120, size = SIZE, on_use = function() menu.open("base:pause_options") end },
            { kind = Row.ACTION, key = "desktop", label_key = "race.pause.desktop", x = 120, y = 152, size = SIZE, on_use = function() menu.open("base:pause_desktop") end },
        }
    end,
})

-- Asks before it does that.
local function addQuestion(id, question_key, on_yes)
    menu.add(id, {
        look = Look.GAME,
        size = 0.83 * original.LARGE,
        draw = function(view) original.text(view, langText(question_key), 100, 50, { size = 0.83 * original.LARGE, width = 210 }) end,
        rows = function()
            return {
                { kind = Row.ACTION, key = "yes", label_key = "big_game.yes", x = 100, y = 91, on_use = on_yes },
                { kind = Row.ACTION, key = "no", label_key = "big_game.no", x = 100, y = 131, on_use = menu.close },
            }
        end,
        first_key = "no",
    })
end

addQuestion("base:pause_quit", "race.pause.quit_race", function() game.leave() end)
addQuestion("base:pause_desktop", "race.pause.quit_game", function() game.quit() end)

menu.add("base:pause_options", {
    look = Look.GAME,
    left = 78, top = 40, bottom = 230, size = 0.75 * original.LARGE, row_height = 25,
    rows = function()
        local volume, fills_window = settings.raceMusicVolume(), settings.fillsWindow()
        return {
            {
                kind = Row.CHOICE, key = "music", label_key = "race.pause.music", value = volume,
                on_change = function(direction) settings.setRaceMusicVolume((volume + direction) % (LOUDEST + 1)) end,
            },
            {
                kind = Row.CHOICE, key = "resolution", label_key = "options.resolution",
                value_key = fills_window and "options.resolution.wide" or "options.resolution.normal",
                on_change = function() settings.setFillsWindow(not fills_window) end,
            },
            { kind = Row.ACTION, label_key = "race.pause.camera", on_use = function() menu.open("base:camera") end },
            game.canRestart() and { kind = Row.ACTION, label_key = "race.pause.restart", on_use = game.restart },
            { kind = Row.ACTION, label_key = "race.pause.settings", on_use = game.openSettings },
            game.hasDebugPanel() and { kind = Row.ACTION, label_key = "race.pause.debug", on_use = game.openDebug },
        }
    end,
})

-- At the bottom, so that the bike can be seen.
menu.add("base:camera", {
    look = Look.GAME,
    left = 100, top = 150, bottom = 230, value_left = 60, size = 0.82 * original.SMALL, row_height = 16,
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
