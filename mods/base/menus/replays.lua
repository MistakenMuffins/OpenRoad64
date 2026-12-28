-- Races to watch again: the last one, which can be saved, and those that were.

local talking = require("menus/talk")

local SMALL = 10
local shown = nil          -- the saved one whose page is open
local is_removing = false  -- the player has asked for it once

local function tell(problem)
    if problem then
        menu.showMessage(problem)
    end
end

local function trackName(id)
    for _, track in ipairs(setup.tracks()) do
        if track.id == id then
            return langText(track.name_key)
        end
    end
    return id
end

local function lengthText(seconds)
    return string.format("%d:%02d", seconds // 60, math.floor(seconds % 60))
end

-- The same for the last race and a saved one, which has a name.
local function watchRows(replay_shown, name)
    return {
        { kind = Row.ACTION, key = "watch", label_key = "replay.watch", value = lengthText(replay_shown.seconds), on_use = function() tell(replay.watch(name)) end },
        {
            kind = Row.ACTION, key = "crashes", label_key = "replay.watch_crashes", is_enabled = replay_shown.has_crashes,
            on_use = function() tell(replay.watchCrashes(name)) end,
        },
    }
end

menu.add("base:replays", {
    look = Look.GAME,
    background = talking.BACKDROP,
    title_key = "main.replays",
    top = 52, size = 12, row_height = 15,
    rows = function()
        local rows = { { kind = Row.HEADING, label_key = "replay.last_race" } }
        local last = replay.last()
        if last then
            table.insert(rows, { kind = Row.INFO, label = trackName(last.track), size = SMALL })
            for _, row in ipairs(watchRows(last)) do
                table.insert(rows, row)
            end
            table.insert(rows, {
                kind = Row.ACTION, key = "save", label_key = last.is_saved and "replay.saved" or "replay.save", is_enabled = not last.is_saved,
                on_use = function() tell(replay.save()) end,
            })
        else
            table.insert(rows, { kind = Row.INFO, label_key = "replay.none", size = SMALL })
        end
        local saved = replay.saved()
        if #saved > 0 then
            table.insert(rows, { kind = Row.HEADING, label_key = "replay.saved_races" })
        end
        for _, entry in ipairs(saved) do
            table.insert(rows, {
                kind = Row.ACTION, key = "saved_" .. entry.name, label = entry.name, size = SMALL,
                on_use = function()
                    shown, is_removing = entry, false
                    menu.open("base:replay")
                end,
            })
        end
        return rows
    end,
})

menu.add("base:replay", {
    look = Look.GAME,
    background = talking.BACKDROP,
    title = function() return shown and shown.is_readable and trackName(shown.track) or langText("main.replays") end,
    top = 60, size = 14,
    rows = function()
        if not shown then
            return {}
        end
        local rows = { { kind = Row.INFO, label = shown.name, size = SMALL } }
        if shown.is_readable then
            for _, row in ipairs(watchRows(shown, shown.name)) do
                table.insert(rows, row)
            end
        else
            table.insert(rows, { kind = Row.INFO, label_key = "replay.unreadable", size = SMALL })
        end
        table.insert(rows, {
            kind = Row.ACTION, key = "remove", label_key = is_removing and "replay.remove.sure" or "replay.remove",
            on_use = function()
                if not is_removing then
                    is_removing = true
                    return
                end
                tell(replay.remove(shown.name))
                menu.close()
            end,
        })
        return rows
    end,
})
