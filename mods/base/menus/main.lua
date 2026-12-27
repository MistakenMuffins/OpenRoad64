-- The main menu and the options. Start on the launcher opens base:main; closing it goes back there.

menu.add("base:main", {
    look = Look.GAME,
    background = "base:sprite_main_menu",
    left = 124, top = 86, bottom = 184, size = 18, row_height = 24,
    has_confirm = false,
    rows = function()
        return {
            { kind = Row.ACTION, key = "big_game", label_key = "main.big_game", is_enabled = false },
            { kind = Row.ACTION, key = "multiplayer", label_key = "main.multiplayer", color = Color.BLACK, on_use = function() menu.open("base:multiplayer") end },
            { kind = Row.ACTION, key = "options", label_key = "main.options", color = Color.BLACK, on_use = function() menu.open("base:options") end },
        }
    end,
})

menu.add("base:options", {
    look = Look.GAME,
    background = "base:sprite_options_backdrop",
    title_key = "main.options",
    top = 60,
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
            { kind = Row.ACTION, key = "settings", label_key = "options.settings", help_key = "options.settings.help", gap = 8, on_use = game.openSettings },
        }
    end,
})
