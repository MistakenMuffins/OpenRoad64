-- What a player who rides alone gets instead of the results if the bike is wrecked or the police have caught him. In the Big
-- Game base:big_game_result comes instead, with the bill. The program opens these once the race has been left.

local deeds = require("menus/deeds")

local GREEN = color(0.5, 1, 0.5)

local function addPage(id, text_key, is_busted)
    menu.add(id, {
        look = Look.GAME,
        background = "base:sprite_thrash_backdrop",
        title_key = "thrash.title",
        has_confirm = false,
        back_key = "big_game.go_on",
        wait = 0.5,
        draw = function(view)
            deeds.hearOut(is_busted)
            draw.text(langText(text_key), view.width / 2, 106, { size = 21, align = Align.CENTER, font = Font.GAME, shadow = true, color = GREEN })
        end,
        on_click = function() menu.close() end,
        on_back = menu.close,
    })
end

addPage("base:wrecked", "race.hud.wrecked", false)
addPage("base:busted", "race.results.busted", true)
