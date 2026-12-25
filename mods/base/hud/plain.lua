-- The plain HUD: only the numbers, in sharp letters.

local racers = require("hud/racers")

local MARGIN = 10

local pieces = {}

-- In a split screen everything is smaller, but not as small as the part of the window itself.
local function scaleOf(view)
    return math.max(1, 0.6 * view.pixel)
end

function pieces.place(view)
    local place = view.rider.place()
    if place then
        local scale = scaleOf(view)
        draw.text(place .. "/" .. racers.count(view.race), MARGIN * scale, MARGIN * scale, { size = 11.5 * scale, color = Color.CREAM })
    end
end

function pieces.lap(view)
    if not view.race.isCircuit() then
        return
    end
    local scale = scaleOf(view)
    local text = langText("race.hud.lap", { n = view.rider.lap(), all = view.rider.laps() })
    draw.text(text, MARGIN * scale, 27 * scale, { size = 6.7 * scale, color = Color.CREAM })
end

function pieces.time(view)
    local scale = scaleOf(view)
    local text = view.race.timeText(view.rider.time())
    draw.text(text, view.width - MARGIN * scale, MARGIN * scale, { size = 9 * scale, color = Color.CREAM, align = Align.RIGHT })
end

function pieces.speedometer(view)
    local scale = scaleOf(view)
    local right, bottom = view.width - MARGIN * scale, view.height - MARGIN * scale
    local unit, unit_look = langText("race.hud.mph"), { size = 6.2 * scale, color = Color.CREAM, align = Align.RIGHT }
    draw.text(unit, right, bottom - 6.2 * scale, unit_look)
    draw.text(math.floor(view.rider.mph()), right - draw.textWidth(unit, unit_look) - 4 * scale, bottom - 16 * scale,
              { size = 16 * scale, color = Color.CREAM, align = Align.RIGHT })
end

function pieces.health(view)
    local scale = scaleOf(view)
    local left, top = MARGIN * scale, view.height - (MARGIN + 5) * scale
    local width, height = 58 * scale, 5 * scale
    local health = view.rider.health() / view.rider.maxHealth()
    draw.text(langText("race.hud.bike"), left, top - 9 * scale, { size = 5.3 * scale, color = Color.CREAM })
    draw.box(left - 1, top - 1, width + 2, height + 2, Color.EDGE)
    draw.box(left, top, width * health, height, health > 0.3 and Color.CREAM or Color.RED)
end

-- Once he can't ride any more, while others still do.
function pieces.status(view)
    if racers.isInRace(view.rider) or view.race.phase() ~= RacePhase.RACING then
        return
    end
    local text = langText(view.rider.isFinished() and "race.hud.finished" or "race.hud.wrecked")
    draw.text(text, view.width / 2, view.height * 0.25, { size = 13.3 * scaleOf(view), color = Color.CREAM, align = Align.CENTER })
end

return pieces
