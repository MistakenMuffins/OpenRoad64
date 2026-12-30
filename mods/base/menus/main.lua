-- The main menu and the options. Start on the launcher opens base:main; closing it goes back there.

menu.add("base:main", {
    look = Look.GAME,
    background = "base:sprite_main_menu",
    left = 124, top = 86, bottom = 184, size = 13, row_height = 14,
    has_confirm = false,
    rows = function()
        return {
            { kind = Row.ACTION, key = "big_game", label_key = "main.big_game", color = Color.BLACK, on_use = function() menu.open("base:big_game") end },
            { kind = Row.ACTION, key = "multiplayer", label_key = "main.multiplayer", color = Color.BLACK, on_use = function() menu.open("base:multiplayer") end },
            { kind = Row.ACTION, key = "replays", label_key = "main.replays", color = Color.BLACK, on_use = function() menu.open("base:replays") end },
            { kind = Row.ACTION, key = "options", label_key = "main.options", color = Color.BLACK, on_use = function() menu.open("base:options") end },
            game.showsEditor("object") and { kind = Row.ACTION, key = "object_editor", label_key = "main.object_editor", color = Color.BLACK, on_use = game.openObjectEditor },
            game.showsEditor("world") and { kind = Row.ACTION, key = "world_editor", label_key = "main.world_editor", color = Color.BLACK, on_use = game.openWorldEditor },
            game.showsEditor("animation") and { kind = Row.ACTION, key = "animation_maker", label_key = "main.animation_maker", color = Color.BLACK, on_use = game.openAnimationMaker },
            { kind = Row.ACTION, key = "quit", label_key = "main.quit", color = Color.BLACK, on_use = game.quit },
        }
    end,
})

local LOUDEST = 10

-- One of the two volumes of the music. As in the original it goes on from the loudest to silent, and back.
local function volumeRow(key, label_key, help_key, volume, setVolume)
    return {
        kind = Row.CHOICE, key = key, label_key = label_key, help_key = help_key, value = volume,
        on_change = function(direction) setVolume((volume + direction) % (LOUDEST + 1)) end,
    }
end

menu.add("base:options", {
    look = Look.GAME,
    background = "base:sprite_options_backdrop",
    title_key = "main.options",
    top = 54, size = 12, row_height = 14,
    has_confirm = false,
    rows = function()
        local fills_window, has_new_graphics = settings.fillsWindow(), settings.hasNewGraphics()
        return {
            {
                kind = Row.CHOICE, key = "resolution", label_key = "options.resolution", help_key = "options.resolution.help",
                value_key = fills_window and "options.resolution.wide" or "options.resolution.normal",
                on_change = function() settings.setFillsWindow(not fills_window) end,
            },
            {
                kind = Row.CHOICE, key = "graphics", label_key = "settings.graphics.style", help_key = "settings.graphics.style.help",
                value_key = has_new_graphics and "settings.graphics.style.new" or "settings.graphics.style.original",
                on_change = function() settings.setNewGraphics(not has_new_graphics) end,
            },
            { kind = Row.HEADING, label_key = "options.music" },
            volumeRow("music_race", "settings.audio.music_race", "settings.audio.music_race.help", settings.raceMusicVolume(), settings.setRaceMusicVolume),
            volumeRow("music_menu", "settings.audio.music_menu", "settings.audio.music_menu.help", settings.menuMusicVolume(), settings.setMenuMusicVolume),
            { kind = Row.ACTION, key = "settings", label_key = "options.settings", help_key = "options.settings.help", gap = 4, on_use = game.openSettings },
            { kind = Row.ACTION, key = "credits", label_key = "options.credits", on_use = function() menu.open("base:credits") end },
        }
    end,
})
