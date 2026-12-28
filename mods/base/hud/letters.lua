-- The letters of the HUD: the N64's three fonts or, with the new graphics, the menus' font as large as those are.

local letters = {}

-- `cell` is the height of a letter's cell. Its first row is empty, but draw.text and draw.fontSize count it in as well.
letters.SMALL = { font = Font.ORIGINAL_SMALL, cell = 12 }
letters.DIGITS = { font = Font.ORIGINAL_MEDIUM, cell = 16 }
letters.LARGE = { font = Font.ORIGINAL_LARGE, cell = 20 }

-- Options for draw.text and draw.textWidth. `pixel` is the size of one of the N64's.
function letters.look(font, pixel, color, shadow)
    local size = draw.fontSize(font.font)
    if settings.hasNewGraphics() then
        return { font = Font.GAME, size = (size - 1) * pixel, color = color, shadow = shadow }
    end
    return { font = font.font, size = size * pixel, color = color, shadow = shadow }
end

-- `y` is the top of the cell in either font. look: from letters.look() with the same `pixel`.
function letters.write(text, x, y, pixel, look)
    draw.text(text, x, look.font == Font.GAME and y + pixel or y, look)
end

return letters
