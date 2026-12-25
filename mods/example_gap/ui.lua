-- An example to copy from: a piece of the HUD, a menu of its own, and a row in the menu of a race that opens it. Copy the
-- folder into mods/ beside the program to try it.

local is_shown = true
local size = 8
local range = 100  -- in metres

hud.add("example_gap:gap", function(view)
    local other, metres = view.rider.nearest()
    if not is_shown or not other or math.abs(metres) > range then  -- less than 0: he is behind
        return
    end
    -- In a split screen the parts are smaller, so the letters are larger there.
    local text = other.name() .. "  " .. langText("example_gap.metres", { n = math.floor(metres + 0.5) })
    draw.text(text, view.width / 2, view.height * 0.3, { size = size * view.pixel, align = Align.CENTER, color = math.abs(metres) < 10 and Color.RED or Color.CREAM })
end)

menu.add("example_gap:menu", { title_key = "example_gap.menu", rows = function()
    return {
        { kind = Row.CHOICE, label_key = "example_gap.is_shown", value_key = is_shown and "example_gap.yes" or "example_gap.no",
          on_change = function() is_shown = not is_shown end },
        { kind = Row.SLIDER, label_key = "example_gap.size", value = size, min = 4, max = 20, step = 1, is_enabled = is_shown,
          on_change = function(number) size = number end },
        { kind = Row.SLIDER, label_key = "example_gap.range", help_key = "example_gap.range.help", value = range, min = 10, max = 500, step = 10,
          shown = langText("example_gap.metres", { n = range }), is_enabled = is_shown, on_change = function(number) range = number end },
        { kind = Row.ACTION, label_key = "example_gap.done", on_use = menu.close },
    }
end })

menu.addRow("base:pause", function()
    return { kind = Row.ACTION, label_key = "example_gap.menu", on_use = function() menu.open("example_gap:menu") end }
end, { after = "race.pause.camera" })
