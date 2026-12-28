-- The last page after a race that a player has ridden alone, with the same looks as the Big Game's. There base:big_game_result comes
-- instead, with the prize or the bill. The program opens these once the race has been left.

local deeds = require("menus/deeds")
local finish_page = require("menus/finish_page")
local results = require("menus/results")
local talking = require("menus/talk")

local function addOut(id, title_key, said_key, is_busted)
    talking.addPage(id, function()
        deeds.hearOut(is_busted)
        return talking.tell(talking.faceOfOut(is_busted), { langText(said_key) }, nil, title_key)
    end)
end

addOut("base:wrecked", "race.hud.wrecked", "big_game.wrecked", false)
addOut("base:busted", "race.results.busted", "big_game.busted", true)

talking.addPage("base:race_finished", function()
    local own = results.own()
    return finish_page.of({ place = own.place, is_winner = own.has_result and finish_page.isWinner(own.place), result = own.result })
end)
