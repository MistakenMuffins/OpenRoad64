-- What one sees while a race is loaded, with the original's words about the Rumble Pak as they fit a PC. Then it stays until somebody
-- presses anything, or has had the time to read it.

local original = require("menus/original")

local SECONDS = 2.5  -- with the loading

menu.add("base:loading", {
    look = Look.GAME,
    background = function() return setup.isBigGame() and "base:sprite_big_game_backdrop" or "base:sprite_thrash_backdrop" end,
    title_key = "thrash.go",
    has_back = false,
    confirm_key = function() return setup.isLoading() and "race.get_ready" or "race.loaded" end,
    lasts = SECONDS,
    draw = function(view)
        original.box(view, 45, 100, 230, 38)
        original.text(view, langText("race.connect_gamepad.if"), 160, 104, { width = 222, is_centered = true })
        original.text(view, langText("race.connect_gamepad.now"), 160, 120, { width = 222, is_centered = true })
    end,
    rows = function() return {} end,
    on_click = function() menu.close() end,
    on_back = menu.close,
    on_end = menu.close,
})
