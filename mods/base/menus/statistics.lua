-- The rap sheet after the results of every race: what the players have done to others, one line after the other, each with its sound.
-- A player alone sees his own numbers, several see who was the worst. Awards only go to players who were the worst of all. Players
-- who are the police see how many they have caught.

local deeds = require("menus/deeds")
local sheet = require("menus/sheet")

local FIRST_AFTER, EACH = 0.3, 1.5  -- seconds

local DEEDS = {
    { name = "hits", sound = "batteries", key = "race.statistics.batteries" },
    { name = "accidents", sound = "accidents", key = "race.statistics.accidents" },
    { name = "people_hit", sound = "hit_and_runs", key = "race.statistics.hit_and_runs" },
    { name = "hit_by_cops", sound = "resisted", key = "race.statistics.resisted" },
    { name = "cops_hit", sound = "assaulted", key = "race.statistics.assaulted" },
}
local AWARDS = {
    { name = "cops_crashed", least = 1, sound = "most_wanted", key = "race.statistics.most_wanted" },
    { name = "was_hit", least = 2, sound = "punching_bag", key = "race.statistics.punching_bag" },
    { name = "stolen", least = 1, sound = "weapons", key = "race.statistics.master_thief" },
    { name = "vehicles_hit", least = 2, sound = "cage_rattler", key = "race.statistics.cage_rattler" },
    { name = "lost", least = 1, sound = "weapons", key = "race.statistics.butterfingers" },
    { name = "stunned", least = 2, sound = "lightning_rod", key = "race.statistics.lightning_rod" },
}

local lines, heard = {}, 0  -- of the last race that was over

local function isPlayer(rider) return rider.control() == RiderControl.PLAYER end

local function players()
    local list = {}
    for _, rider in ipairs(race.riders()) do
        if isPlayer(rider) then
            table.insert(list, rider)
        end
    end
    return list
end

-- Who is wrecked is caught, too.
local function policeLines(all)
    local caught, at_large = 0, 0
    for _, rider in ipairs(race.riders()) do
        if not rider.isPolice() then
            local is_caught = rider.isBusted() or rider.isWrecked()
            caught = caught + (is_caught and 1 or 0)
            at_large = at_large + (is_caught and 0 or 1)
        end
    end
    local list = {}
    local function add(text, name, ink)
        table.insert(list, { text = text, right = name, color = ink or Color.WHITE })
    end
    if caught > 0 then
        add(langText("race.statistics.caught", { n = caught }))
    end
    for _, rider in ipairs(all) do
        local number = rider.score()
        add(langText(number > 0 and "race.statistics.you_got" or "race.statistics.you_got_none", { n = number }), #all > 1 and rider.name() or nil)
    end
    add(langText(at_large > 0 and "race.statistics.at_large" or "race.statistics.nobody_got_away", { n = at_large }), nil, sheet.YELLOW)
    return list
end

local function racerLines(all)
    local list = {}
    local alone = #all == 1 and all[1]
    local function add(entry, rider, number, ink)
        local text = langText(entry.key, { n = number })
        table.insert(list, { text = text, right = not alone and rider.name() or nil, sound = entry.sound, color = ink })
    end
    for _, entry in ipairs(DEEDS) do
        local rider, number = alone, alone and deeds.of(alone, entry.name)
        if not alone then
            rider, number = deeds.most(entry.name)
        end
        if rider and number > 0 and isPlayer(rider) then
            add(entry, rider, number, Color.WHITE)
        end
    end
    for _, entry in ipairs(AWARDS) do
        local rider, number = deeds.most(entry.name)
        if rider and number >= entry.least and isPlayer(rider) then
            add(entry, rider, number, sheet.YELLOW)
        end
    end
    if #list == 0 then
        table.insert(list, { text = langText("race.statistics.nothing"), color = Color.WHITE })
    end
    return list
end

events.onRaceEnd(function()
    local all = players()
    lines, heard = race.mode() == GameMode.COP and policeLines(all) or racerLines(all), 0
end)

sheet.addPage("base:statistics", {
    title_key = "race.statistics.title",
    wait = 0.9,
    lines = function(seconds)
        local shown = {}
        for number = 1, math.min(math.floor((seconds - FIRST_AFTER) / EACH) + 1, #lines) do
            shown[number] = lines[number]
        end
        while heard < #shown do
            heard = heard + 1
            if lines[heard].sound then
                sound.play(lines[heard].sound)
            end
        end
        return shown
    end,
})
