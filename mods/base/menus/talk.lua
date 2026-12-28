-- Pages on which somebody or something talks to the player: in the Big Game, and at the end of every race.

local deeds = require("menus/deeds")

local talking = { BACKDROP = "base:sprite_big_game_backdrop" }
local SHADE = color(0, 0, 0, 0.3)

-- The text in as many lines as it needs.
function talking.wrapped(text, width, look)
    local lines, line = {}, ""
    for word in text:gmatch("%S+") do
        local longer = line == "" and word or line .. " " .. word
        if line ~= "" and draw.textWidth(longer, look) > width then
            table.insert(lines, line)
            longer = word
        end
        line = longer
    end
    table.insert(lines, line)
    return lines
end

local function drawTalk(page, view)
    local left = view.width / 2 - 160
    local look = { size = 7.5, font = Font.GAME, shadow = true }
    local text_left = 50
    draw.box(left + 39, 58, 243, 94, SHADE)
    if page.face and draw.hasPictures() then
        local width, height = draw.pictureSize(page.face)
        draw.picture(page.face, left + 78 - width / 2, 105 - height / 2)
        text_left = 116
    end
    local y = 65
    for _, text in ipairs(page.lines) do
        for _, line in ipairs(talking.wrapped(text, 276 - text_left, look)) do
            draw.text(line, left + text_left, y, look)
            y = y + 12
        end
        y = y + 2
    end
end

-- pageNow() gives what is said: title_key, or nil in the Big Game; face, a picture's ID or nil; lines, a list of texts; rows; on_back.
function talking.addPage(id, pageNow)
    menu.add(id, {
        look = Look.GAME,
        background = talking.BACKDROP,
        title = function() return langText(pageNow().title_key or "main.big_game") end,
        top = 162, bottom = 200, size = 12,
        draw = function(view) drawTalk(pageNow(), view) end,
        rows = function() return pageNow().rows end,
        on_back = function() pageNow().on_back() end,
    })
end

-- What is said with one row to go on, and going back does the same.
function talking.tell(face, lines, on_done, title_key)
    local function goOn()
        menu.close()
        if on_done then
            on_done()
        end
    end
    return {
        title_key = title_key, face = face, lines = lines, on_back = goOn,
        rows = { { kind = Row.ACTION, key = "go_on", label_key = "big_game.go_on", on_use = goOn } },
    }
end

-- Who talks to a player whose bike is wrecked, or whom the police have caught.
function talking.faceOfOut(is_busted)
    if not is_busted then
        return "base:sprite_face_mechanic"
    end
    return deeds.busted_by_woman and "base:sprite_face_cop_female" or "base:sprite_face_cop_male"
end

function talking.titleOfFinish(is_winner)
    return is_winner and "big_game.winner" or "race.results.loser"
end

return talking
