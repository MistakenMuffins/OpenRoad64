-- Pages on which somebody or something talks to the player: in the Big Game, and at the end of every race.

local deeds = require("menus/deeds")
local original = require("menus/original")

local talking = { BACKDROP = "base:sprite_big_game_backdrop" }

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

-- The dark box with whoever talks in it.
function talking.drawBox(view, face)
    original.box(view, 39, 75, 243, 74)
    if face then
        original.picture(view, face, 76, 112)
    end
end

local function drawTalk(page, view)
    talking.drawBox(view, page.face)
    local left = page.face and 116 or 50
    local size, lines = 10, {}
    for _, words in ipairs(page.lines) do
        for _, line in ipairs(talking.wrapped(words, 277 - left, { size = size, font = Font.GAME })) do
            table.insert(lines, line)
        end
    end
    local step = math.min(16, 66 / #lines)
    for i, line in ipairs(lines) do
        original.text(view, line, left, 81 + (i - 1) * step, { size = math.min(size, step - 1) })
    end
end

-- pageNow() gives what is said: title_key, or nil in the Big Game; face, a picture's ID or nil; lines, a list of texts, or draw(view);
-- sound, which is played when it opens; rows, or nil if one only goes on; confirm_key; on_back.
function talking.addPage(id, pageNow)
    local seconds = math.huge  -- when it was last drawn, since it was opened
    menu.add(id, {
        look = Look.GAME,
        background = talking.BACKDROP,
        title = function() return langText(pageNow().title_key or "main.big_game") end,
        top = 158, bottom = 204, size = original.LARGE, row_height = 22,
        has_back = false,
        confirm_key = function()
            local page = pageNow()
            return page.confirm_key or page.rows and "big_game.choose" or "big_game.go_on"
        end,
        draw = function(view)
            local page = pageNow()
            if page.sound and view.seconds < seconds then
                sound.play(page.sound)
            end
            seconds = view.seconds
            if page.draw then
                page.draw(view)
            else
                drawTalk(page, view)
            end
        end,
        rows = function() return pageNow().rows or {} end,
        on_click = function()
            local page = pageNow()
            if not page.rows then
                page.on_back()
            end
        end,
        on_back = function() pageNow().on_back() end,
    })
end

-- What is said, after which one can only go on.
function talking.tell(face, lines, on_done, title_key)
    return {
        title_key = title_key, face = face, lines = lines,
        on_back = function()
            menu.close()
            if on_done then
                on_done()
            end
        end,
    }
end

-- Who talks to a player whose bike is wrecked, or whom the police have caught.
function talking.faceOfOut(is_busted)
    if not is_busted then
        return "base:sprite_face_mechanic"
    end
    return deeds.busted_by_woman and "base:sprite_face_cop_female" or "base:sprite_face_cop_male"
end

return talking
