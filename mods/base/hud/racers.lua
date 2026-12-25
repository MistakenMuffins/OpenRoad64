-- What both kinds of the HUD ask about a race and its riders.

local racers = {}

function racers.isInRace(rider)
    return not (rider.isFinished() or rider.isWrecked() or rider.isBusted())
end

-- Without the police.
function racers.count(race)
    local count = 0
    for _, rider in ipairs(race.riders()) do
        if not rider.isPolice() then
            count = count + 1
        end
    end
    return count
end

local SCORE_MODES = { [GameMode.PED_HUNT] = true, [GameMode.DEATHMATCH] = true, [GameMode.TAG] = true, [GameMode.COP] = true }

-- Whether points decide the race, and not who is first.
function racers.hasScore(race)
    return SCORE_MODES[race.mode()] == true
end

return racers
