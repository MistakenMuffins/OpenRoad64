-- The rap sheet after the results of every race: what the players have done to others, one line after the other, each with its sound.
-- A player alone sees his own numbers, several see who was the worst. Awards only go to players who were the worst of all. Players
-- who are the police see how many they have caught.

local deeds = require("menus/deeds")
local original = require("menus/original")

local FIRST_AFTER, EACH = 0.3, 1.5  -- seconds

local DEEDS = {
    { name = "hits", sound = "batteries", key = "race.statistics.batteries" },
    { name = "accidents", sound = "accidents", key = "race.statistics.accidents" },
    { name = "people_hit", sound = "hit_and_runs", key = "race.statistics.hit_and_runs" },
    { name = "hit_by_cops", sound = "resisted", key = "race.statistics.resisted" },
    { name = "cops_hit", sound = "assaulted", key = "race.statistics.assaulted" },
}
local AWARDS = {
    { name = "cops_crashed", least = 1, sound = "most_wanted", key = "race.statistics.most_wanted", did = "race.statistics.crashed", did_once = "race.statistics.crashed.one" },
    { name = "was_hit", least = 2, sound = "punching_bag", key = "race.statistics.punching_bag", did = "race.statistics.hit" },
    { name = "stolen", least = 1, sound = "weapons", key = "race.statistics.master_thief", did = "race.statistics.stole", did_once = "race.statistics.stole.one" },
    { name = "vehicles_hit", least = 2, sound = "cage_rattler", key = "race.statistics.cage_rattler", did = "race.statistics.damaged" },
    { name = "lost", least = 1, sound = "weapons", key = "race.statistics.butterfingers", did = "race.statistics.lost", did_once = "race.statistics.lost.one" },
    { name = "stunned", least = 2, sound = "lightning_rod", key = "race.statistics.lightning_rod", did = "race.statistics.shocked" },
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
    local function add(text, is_small)
        table.insert(list, { text = text, is_small = is_small })
    end
    if caught > 0 then
        add(langText("race.statistics.caught", { n = caught }))
    end
    for _, rider in ipairs(all) do
        local number = rider.score()
        local line = langText(number > 0 and "race.statistics.you_got" or "race.statistics.you_got_none", { n = number })
        add(#all > 1 and langText("race.statistics.police_name", { name = rider.name(), line = line }) or line)
    end
    add(langText(at_large > 0 and "race.statistics.at_large" or "race.statistics.nobody_got_away", { n = at_large }), true)
    return list
end

local function racerLines(all)
    local list = {}
    local alone = #all == 1 and all[1]
    for _, entry in ipairs(DEEDS) do
        local rider, number = alone, alone and deeds.of(alone, entry.name)
        if not alone then
            rider, number = deeds.most(entry.name)
        end
        if rider and number > 0 and isPlayer(rider) then
            local line = langText(entry.key, { n = number })
            table.insert(list, { text = alone and line or langText("race.statistics.by", { line = line, name = rider.name() }), sound = entry.sound })
        end
    end
    for _, entry in ipairs(AWARDS) do
        local rider, number = deeds.most(entry.name)
        if rider and number >= entry.least and isPlayer(rider) then
            local did = langText(number == 1 and entry.did_once or entry.did, { n = number })
            local key = alone and "race.statistics.award" or "race.statistics.award_of"
            table.insert(list, { text = langText(key, { award = langText(entry.key), name = rider.name(), did = did }), sound = entry.sound })
        end
    end
    if #list == 0 then
        table.insert(list, { text = langText("race.statistics.nothing") })
    end
    return list
end

events.onRaceEnd(function()
    local all = players()
    lines, heard = race.mode() == GameMode.COP and policeLines(all) or racerLines(all), 0
end)

-- How large the letters are, for which that many lines still fit. The original's get smaller as the lines come.
local function sizeFor(count)
    local TOP, BOTTOM, STEP = 55, 200, 24
    return math.min(0.9, (BOTTOM - TOP) / (math.max(count, 1) * STEP)), TOP, STEP
end

local function hearNew(count)
    while heard < count do
        heard = heard + 1
        if lines[heard].sound then
            sound.play(lines[heard].sound)
        end
    end
end

menu.add("base:statistics", {
    look = Look.GAME,
    background = "base:sprite_thrash_backdrop",
    title_key = "race.statistics.title",
    has_back = false,
    confirm_key = "big_game.go_on",
    wait = 0.9,
    draw = function(view)
        deeds.has_seen_end = true
        local count = math.min(math.max(math.floor((view.seconds - FIRST_AFTER) / EACH) + 1, 0), #lines)
        hearNew(count)
        local scale, y, step = sizeFor(count)
        for i = 1, count do
            local size = scale * (lines[i].is_small and original.SMALL or original.LARGE)
            original.text(view, lines[i].text, 40, y, { size = size, width = 242 })
            y = y + scale * step
        end
    end,
    on_click = function() menu.close() end,
    on_back = menu.close,
})
