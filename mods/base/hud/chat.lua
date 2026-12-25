-- What the others write during a race: each line for some seconds. It is on the left below the original's messages, and in
-- a split screen in the middle, as every part has its signs on the left.

local wrap = require("menus/wrap")

local SECONDS = 8
local MOST_ROWS = 6
local SIZE, ROW_HEIGHT = 5.5, 9
local LEFT, TOP = 10, 98
local SPLIT_LEFT, SPLIT_TOP = 0.37, 104  -- the first as a part of the width

local last_number = 0  -- of the lines that have been shown
local rows = {}        -- { name, text, until_seconds }

local function takeNewLines(view, width)
    for _, line in ipairs(online.chat(last_number)) do
        last_number = line.number
        for number, part in ipairs(wrap(line.name .. ": " .. line.text, width, { size = SIZE })) do
            table.insert(rows, { text = part, name = number == 1 and line.name .. ":" or nil, until_seconds = view.seconds + SECONDS })
        end
    end
    while #rows > MOST_ROWS or (rows[1] and rows[1].until_seconds < view.seconds) do
        table.remove(rows, 1)
    end
end

-- What was said before the race has been read in the lobby.
events.onRaceStart(function()
    rows = {}
    local chat = online.isOnline() and online.chat() or {}
    last_number = #chat > 0 and chat[#chat].number or 0
end)

return function(view)
    if not online.isOnline() then
        return
    end
    local width = view.width * 0.38
    takeNewLines(view, width)
    local is_split = view.players > 1
    local left, top = is_split and view.width * SPLIT_LEFT or LEFT, is_split and SPLIT_TOP or TOP
    for i, row in ipairs(rows) do
        local y = top + (i - 1) * ROW_HEIGHT
        draw.box(left - 3, y - 2, draw.textWidth(row.text, { size = SIZE }) + 6, ROW_HEIGHT, Color.PANEL)
        draw.text(row.text, left, y, { size = SIZE, color = Color.CREAM })
        if row.name then
            draw.text(row.name, left, y, { size = SIZE, color = Color.RED })
        end
    end
end
