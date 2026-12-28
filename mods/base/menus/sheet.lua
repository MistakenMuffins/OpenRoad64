-- A page of the main game with a list that fits on it however long it is: the results of a race, and the rap sheet.

local sheet = { GREY = color(0.7, 0.7, 0.7), YELLOW = color(1, 0.89, 0.44) }

local LEFT, RIGHT = 40, 281  -- on a screen 320 wide
local TOP, BOTTOM = 54, 198
local LARGEST, SPACING = 9, 1.7
local NUMBER_WIDTH = 2.2  -- of the numbers at the left, in letter heights
local GAP = 12

-- `width`: that of the page's part that it may take. A long name gets smaller letters, so that it doesn't run into what is at the right.
local function drawLine(line, x, y, width, size)
    local ink = line.color
    local right = line.right or ""
    local right_width = right == "" and 0 or draw.textWidth(right, { size = size, font = Font.GAME }) + size
    draw.text(right, x + width, y, { size = size, font = Font.GAME, shadow = true, align = Align.RIGHT, color = ink })
    if line.number then
        draw.text(tostring(line.number), x, y, { size = size, font = Font.GAME, shadow = true, color = ink })
        x, width = x + NUMBER_WIDTH * size, width - NUMBER_WIDTH * size
    end
    local wide = draw.textWidth(line.text, { size = size, font = Font.GAME })
    local own_size = size * math.min(1, (width - right_width) / math.max(wide, 1))
    draw.text(line.text, x, y + (size - own_size) / 2, { size = own_size, font = Font.GAME, shadow = true, color = ink })
end

local function drawLines(view, lines)
    local FULL_COLUMN = 16
    local columns = #lines > FULL_COLUMN and 2 or 1
    local rows = math.ceil(#lines / columns)
    local step = math.min(LARGEST * SPACING, (BOTTOM - TOP) / math.max(rows, 1))
    local width = (RIGHT - LEFT - GAP * (columns - 1)) / columns
    local left = view.width / 2 - 160 + LEFT
    for i, line in ipairs(lines) do
        local column = (i - 1) // rows
        drawLine(line, left + column * (width + GAP), TOP + (i - 1 - column * rows) * step, width, step / SPACING)
    end
end

-- options: title_key; wait, in seconds; lines(seconds), a list of { text =, color =, number =, right = }, the last two or neither.
-- Any key or click goes on to the page below it.
function sheet.addPage(id, options)
    menu.add(id, {
        look = Look.GAME,
        background = "base:sprite_thrash_backdrop",
        title_key = options.title_key,
        has_confirm = false,
        back_key = "big_game.go_on",
        wait = options.wait,
        draw = function(view) drawLines(view, options.lines(view.seconds)) end,
        on_click = function() menu.close() end,
        on_back = menu.close,
    })
end

return sheet
