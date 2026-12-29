-- What both kinds of the HUD ask about a race and its riders.

local racers = {}

function racers.isInRace(rider)
    return not (rider.isFinished() or rider.isWrecked() or rider.isBusted())
end

-- Whether the HUD still shows how he rides. As on the N64 that is so for somebody whom the police has, until the race is over.
function racers.isShown(rider)
    return not (rider.isFinished() or rider.isWrecked())
end

-- Whom the police still have to catch.
function racers.countAtLarge(race)
    local count = 0
    for _, rider in ipairs(race.riders()) do
        if not (rider.isPolice() or rider.isBesideRace()) and racers.isInRace(rider) then
            count = count + 1
        end
    end
    return count
end

-- The rider's place, or nil where none is shown.
function racers.placeOf(rider)
    if rider.isPolice() and not settings.showsPolicePlace() then
        return nil
    end
    return rider.place()
end

-- Without the police.
function racers.count(race)
    local count = 0
    for _, rider in ipairs(race.riders()) do
        if not (rider.isPolice() or rider.isBesideRace()) then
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
