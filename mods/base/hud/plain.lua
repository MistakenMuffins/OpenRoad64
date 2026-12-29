-- The plain HUD: only the numbers, in sharp letters.

local racers = require("hud/racers")

local MARGIN = 10

local pieces = {}

-- In a split screen everything is smaller, but not as small as the part of the window itself.
local function scaleOf(view)
    return math.max(1, 0.6 * view.pixel)
end

function pieces.place(view)
    local place = racers.placeOf(view.rider)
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
    if view.race.mode() == GameMode.FREE_ROAM then
        return
    end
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

-- At the lower left, `up` above the edge.
local function drawHealth(view, up, name, health)
    local scale = scaleOf(view)
    local left, top = MARGIN * scale, view.height - (MARGIN + 5 + up) * scale
    local width, height = 58 * scale, 5 * scale
    draw.text(name, left, top - 9 * scale, { size = 5.3 * scale, color = Color.CREAM })
    draw.box(left - 1, top - 1, width + 2, height + 2, Color.EDGE)
    draw.box(left, top, width * math.max(health, 0), height, health > 0.3 and Color.CREAM or Color.RED)
end

function pieces.health(view)
    local rider = view.rider
    drawHealth(view, 0, langText("race.hud.bike"), rider.health() / rider.maxHealth())
    drawHealth(view, 17, langText("race.hud.rider"), rider.bodyHealth() / rider.maxBodyHealth())
end

local WEAPON_NAMES = {
    [Weapon.SPIKED_CLUB] = "race.weapon.spiked_club",
    [Weapon.LEAD_PIPE] = "race.weapon.lead_pipe",
    [Weapon.BASEBALL_BAT] = "race.weapon.baseball_bat",
    [Weapon.BATON] = "race.weapon.baton",
    [Weapon.HAMMER] = "race.weapon.hammer",
    [Weapon.POOL_CUE] = "race.weapon.pool_cue",
    [Weapon.PIPE_WRENCH] = "race.weapon.pipe_wrench",
    [Weapon.BANANA] = "race.weapon.banana",
    [Weapon.CATTLE_PROD] = "race.weapon.cattle_prod",
    [Weapon.TAZER] = "race.weapon.tazer",
    [Weapon.MACE_SPRAY] = "race.weapon.mace_spray",
    [Weapon.NUNCHAKU] = "race.weapon.nunchaku",
    [Weapon.CHAIN] = "race.weapon.chain",
}
local POWER_UP_TIMES = { [PowerUp.DOUBLE_DAMAGE] = 2, [PowerUp.QUAD_DAMAGE] = 4 }

-- What he has in his hand, and above it what makes his blows harder. Nothing for his fists.
function pieces.weapon(view)
    local rider, scale = view.rider, scaleOf(view)
    local left, top, look = MARGIN * scale, view.height - (MARGIN + 43) * scale, { size = 6.7 * scale, color = Color.CREAM }
    local weapon = rider.weapon()
    local name = WEAPON_NAMES[weapon] and langText(WEAPON_NAMES[weapon])
    if name then
        local count = rider.weapons()[weapon] or 1
        draw.text(count > 1 and langText("race.hud.weapon_count", { weapon = name, n = count }) or name, left, top, look)
    end
    local power_up, seconds = rider.powerUp()
    if POWER_UP_TIMES[power_up] then
        draw.text(langText("race.hud.power_up", { times = POWER_UP_TIMES[power_up], seconds = math.ceil(seconds) }), left, top - 10 * scale, look)
    end
end

-- In the mode TAG.
function pieces.it(view)
    if view.rider.isIt() and racers.isInRace(view.rider) then
        draw.text(langText("race.hud.you_are_it"), view.width / 2, view.height * 0.2, { size = 10 * scaleOf(view), color = Color.RED, align = Align.CENTER })
    end
end

-- Once he can't ride any more, while others still do.
function pieces.status(view)
    if racers.isInRace(view.rider) or view.race.phase() ~= RacePhase.RACING then
        return
    end
    local rider = view.rider
    local text = langText(rider.isFinished() and "race.hud.finished" or rider.isBusted() and "race.hud.busted" or "race.hud.wrecked")
    draw.text(text, view.width / 2, view.height * 0.25, { size = 13.3 * scaleOf(view), color = Color.CREAM, align = Align.CENTER })
end

return pieces
