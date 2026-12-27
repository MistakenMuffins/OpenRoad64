-- Who made Road Rash 64, as the original shows it. The names are in the player's ROM.

local TOP, BOTTOM, FADE = -16, 240, 45  -- lines come at the bottom and go at the top, and fade over so much
local SPEED = 9                          -- units in a second
local PUSH = 30                          -- of the wheel, and of Up and Down
local LEFT, RIGHT = 30, 155              -- the columns
local CONTINUE_AT = 74                   -- where the last line is when there is no more to come

local pushed, last_seconds = 0, 0

local function heightOf(line)
    local height = line.is_large and 24 or 18
    return height + height * line.gap
end

local function write(view, text, x, y, size)
    local alpha = math.max(math.min((y - TOP) / FADE, (BOTTOM - y) / FADE, 1), 0)
    draw.text(text, view.width / 2 - 160 + x, y, { size = size, font = Font.GAME, color = color(0.7, 0.7, 0.7, alpha) })
end

local function drawCredits(view)
    if view.seconds < last_seconds then
        pushed = 0  -- it has been opened again
    end
    last_seconds = view.seconds
    draw.box(0, 0, view.width, view.height, Color.BLACK)
    local lines = game.credits()
    local all = 0
    for _, line in ipairs(lines) do
        all = all + heightOf(line)
    end
    -- Not further back than the beginning, nor past the end.
    local most = BOTTOM + all - CONTINUE_AT
    local scrolled = view.seconds * SPEED
    pushed = math.max(math.min(pushed, most - scrolled), -scrolled)
    local y = BOTTOM - scrolled - pushed
    for _, line in ipairs(lines) do
        if y > TOP and y < BOTTOM then
            local size = line.is_large and 12 or 9
            if line.is_heading then
                write(view, line.left, LEFT, y, size)
            else
                write(view, line.left, LEFT, y + 2, size * 0.8)
            end
            write(view, line.right, RIGHT, y, size)
        end
        y = y + heightOf(line)
    end
    if y <= CONTINUE_AT + 1 then
        draw.text(langText("credits.go_on"), view.width / 2, 200, { size = 11, align = Align.CENTER, font = Font.GAME, color = Color.CREAM })
    end
end

menu.add("base:credits", {
    look = Look.GAME,
    has_hints = false,
    draw = drawCredits,
    on_wheel = function(direction) pushed = pushed + direction * PUSH end,
    on_click = function() menu.close() end,
    on_back = menu.close,
})
