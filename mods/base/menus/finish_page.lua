-- The page of a player who has reached the finish, after every race: his place, and what he has won in the Big Game or his time or
-- points anywhere else.

local original = require("menus/original")
local talking = require("menus/talk")
local text = original.text

local WINNERS = 3
local LARGE, GREEN, MONEY = original.LARGE, original.GREEN, original.MONEY
local SMALLER = 0.75 * LARGE
local WIDTH = 236

local finish_page = {}

-- "+ $30 combat bonus" to the right of what he gets.
local function drawBonus(view, result, x, y)
    if result.bonus then
        text(view, langText("finish.and_bonus", { money = result.bonus }), x, y, { size = SMALLER, width = 280 - x })
    end
end

local function drawWinner(view, result)
    text(view, langText("finish.placed", { place = original.place(result.place) }), 44, 60, { size = LARGE, width = WIDTH })
    if result.result then
        text(view, result.result, 44, 88, { size = LARGE, width = WIDTH, color = MONEY })
        return
    end
    local right = text(view, langText("finish.prize", { money = result.prize or "" }), 44, 88, { size = LARGE, color = MONEY })
    drawBonus(view, result, math.max(right + 8, 159), 93)
    text(view, langText("finish.total", { money = result.total }), 44, 112, { width = WIDTH })
    text(view, langText("finish.qualified"), 44, 132, { size = LARGE, width = WIDTH, color = GREEN })
    if result.needs_bike then
        original.box(view, 44, 161, 230, 38)
        text(view, langText("finish.all_qualified"), 47, 164, { width = 224, color = GREEN })
        text(view, langText("finish.needs_bike"), 47, 182, { width = 224, color = GREEN })
    end
end

-- One line after the other.
local function drawLoser(view, result)
    local EACH = 0.8
    local lines = math.floor(view.seconds / EACH)
    if lines >= 1 then
        text(view, langText("finish.placed", { place = original.place(result.place) }), 44, 64, { size = LARGE, width = WIDTH })
    end
    if result.result then
        if lines >= 2 then
            text(view, result.result, 44, 92, { size = LARGE, width = WIDTH })
        end
        return
    end
    if lines >= 2 and result.prize then
        local right = text(view, langText("finish.prize", { money = result.prize }), 44, 86, { size = SMALLER, color = MONEY })
        drawBonus(view, result, math.max(right + 8, 161), 86)
    elseif lines >= 2 then
        text(view, result.bonus and langText("finish.bonus", { money = result.bonus }) or langText("finish.no_money"), 44, 86, { size = SMALLER, width = WIDTH })
    end
    if lines >= 3 and result.present then
        text(view, langText("finish.present"), 44, 112, { size = SMALLER, width = WIDTH })
        text(view, result.present, 44, 128, { size = LARGE, width = WIDTH, color = MONEY })
    end
    if lines >= (result.present and 4 or 3) then
        text(view, langText("finish.total", { money = result.total }), 44, 162, { size = SMALLER, width = WIDTH })
    end
end

-- result: place; is_winner; and either result, a text, or prize, bonus and present, each a text or nil, total, is_qualified and
-- needs_bike.
function finish_page.of(result, on_done)
    local page = talking.tell(nil, {}, on_done, result.is_winner and "big_game.winner" or "race.results.loser")
    page.sound = result.place == 1 and "race_won" or result.is_winner and "race_qualified" or "race_lost"
    page.draw = function(view) (result.is_winner and drawWinner or drawLoser)(view, result) end
    return page
end

function finish_page.isWinner(place)
    return place <= WINNERS
end

return finish_page
