-- What the pages before a race share: going through lists, and the names of what one chooses there.

local MEN = 10  -- the first riders; as many women follow
local POLICE_MEN, POLICE_WOMEN = 2, 3  -- so many uniforms there are
local choices = {}

choices.LEVELS = { RaceLevel.LEVEL_1, RaceLevel.LEVEL_2, RaceLevel.LEVEL_3, RaceLevel.LEVEL_4, RaceLevel.LEVEL_5, RaceLevel.INSANITY, RaceLevel.SCOOTER }

choices.MODES = {
    [GameMode.THRASH] = "race.mode.thrash",
    [GameMode.PED_HUNT] = "race.mode.ped_hunt",
    [GameMode.ONE_LAP] = "race.mode.one_lap",
    [GameMode.THREE_LAPS] = "race.mode.three_laps",
    [GameMode.SEVEN_LAPS] = "race.mode.seven_laps",
    [GameMode.TAG] = "race.mode.tag",
    [GameMode.DEATHMATCH] = "race.mode.deathmatch",
    [GameMode.COP] = "race.mode.cop",
    [GameMode.FREE_ROAM] = "race.mode.free_roam",
}
-- What fits a road to a finish, and what fits a circuit. A free roam can begin on any.
choices.ROAD_MODES = { GameMode.THRASH, GameMode.PED_HUNT, GameMode.COP, GameMode.FREE_ROAM }
choices.CIRCUIT_MODES = { GameMode.ONE_LAP, GameMode.THREE_LAPS, GameMode.SEVEN_LAPS, GameMode.TAG, GameMode.DEATHMATCH, GameMode.FREE_ROAM }
choices.LAP_MODES = { GameMode.ONE_LAP, GameMode.THREE_LAPS, GameMode.SEVEN_LAPS }

choices.SKILLS = { 0, 25, 50, 75, 100 }
choices.SKILL_KEYS = { [0] = "race.skill.easiest", [25] = "race.skill.easy", [50] = "race.skill.average", [75] = "race.skill.tougher", [100] = "race.skill.toughest" }

-- The original's few, some and lots, for each kilometre.
choices.VEHICLES = { FEW = 1.5, SOME = 5, LOTS = 9 }
choices.PEOPLE = { FEW = 1, SOME = 2.5, LOTS = 3 }
-- Of the police so many ride at once. How many come for each kilometre goes with that; more than three are ours.
choices.POLICE = { FEW = 1, SOME = 2, LOTS = 3 }
choices.POLICE_PER_KM = { [0] = 0, [1] = 0.2, [2] = 0.25, [3] = 1, [5] = 1.5, [8] = 2, [15] = 4, [30] = 8 }

function choices.setPolice(number)
    setup.setPolice(number, number and choices.POLICE_PER_KM[number])
end

-- Where `now` is in the list, or nil.
function choices.placeOf(list, now)
    for i, entry in ipairs(list) do
        if entry == now then
            return i
        end
    end
end

-- The entry beside `now` in the list, round from one end to the other. The first one if `now` isn't in it.
function choices.nextOf(list, now, direction, isSame)
    for i, entry in ipairs(list) do
        if entry == now or (isSame and isSame(entry)) then
            return list[(i - 1 + direction) % #list + 1]
        end
    end
    return list[1]
end

function choices.entryOf(list, id)
    for _, entry in ipairs(list) do
        if entry.id == id then
            return entry
        end
    end
end

function choices.levelText(level)
    if level == RaceLevel.SCOOTER then
        return langText("race.level.scooter")
    elseif level == RaceLevel.INSANITY then
        return langText("race.level.insanity")
    elseif level == RaceLevel.COP then
        return langText("race.level.cop")
    end
    return langText("race.level.number", { n = level:match("%d+$") or level })
end

-- Riders count from 1, as setup.player() gives them. The police has fewer: whoever was chosen before gets one of theirs.
local function uniformOf(rider)
    return rider > MEN and MEN + (rider - 1 - MEN) % POLICE_WOMEN + 1 or (rider - 1) % POLICE_MEN + 1
end

function choices.riderText(rider, mode)
    if mode == GameMode.COP then
        rider = uniformOf(rider)
    end
    return langText(rider > MEN and "race.rider.woman" or "race.rider.man", { n = (rider - 1) % MEN + 1 })
end

function choices.nextRider(rider, direction)
    local list, is_police = {}, setup.race().mode == GameMode.COP
    for number = 1, setup.riderCount() do
        if not is_police or uniformOf(number) == number then
            table.insert(list, number)
        end
    end
    return choices.nextOf(list, is_police and uniformOf(rider) or rider, direction)
end

function choices.kilometres(track)
    return string.format("%.2f", track.metres / 1000)
end

return choices
