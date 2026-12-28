-- How the original writes on its menu pages: its two sizes of letters, its colours, and its places, which count from the upper left
-- corner of a screen 320 wide in the middle of the window.

local original = {
    LARGE = 18, SMALL = 11,  -- how high a capital letter is
    GREY = color(0.7, 0.7, 0.7),
    GREEN = color(0.5, 1, 0.5),    -- what stands out
    MONEY = color(0, 1, 0),
    RED = color(1, 0.15, 0.15),    -- what has to be done now
    SHADE = color(0, 0, 0, 0.3),
}

local PLACE_KEYS = { "place.1", "place.2", "place.3" }

function original.left(view)
    return view.width / 2 - 160
end

-- Gives back where the text ends. options: size, SMALL if not given; color; width, which it stays within by getting smaller; is_centered.
function original.text(view, words, x, y, options)
    options = options or {}
    local size = options.size or original.SMALL
    local look = { size = size, font = Font.GAME, shadow = true, color = options.color or original.GREY }
    local width = draw.textWidth(words, look)
    if options.width and width > options.width then
        look.size = size * options.width / width
        width = options.width
    end
    local left = options.is_centered and x - width / 2 or x
    draw.text(words, original.left(view) + left, y + 1 + (size - look.size) / 2, look)
    return left + width
end

function original.box(view, x, y, width, height, shade)
    draw.box(original.left(view) + x, y, width, height, shade or original.SHADE)
end

-- A text on black, as in the bike shop.
function original.textOnBlack(view, words, x, y)
    local width = draw.textWidth(words, { size = original.SMALL, font = Font.GAME })
    original.box(view, x - 2, y - 3, width + 4, original.SMALL + 8, Color.BLACK)
    original.text(view, words, x, y)
end

-- By its middle. options: those of draw.picture.
function original.picture(view, id, x, y, options)
    if draw.hasPictures() and draw.hasPicture(id) then
        local width, height = draw.pictureSize(id)
        draw.picture(id, original.left(view) + x - width / 2, y - height / 2, options or {})
    end
end

-- "1st", "2nd", ...
function original.place(number)
    return langText(PLACE_KEYS[number] or "place.other", { n = number })
end

return original
