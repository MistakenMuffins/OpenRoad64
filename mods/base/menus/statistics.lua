-- What the players have done to others, after the results: one line after the other, each with its sound. A player alone sees
-- his own numbers, several see who was the worst. Awards only go to players who were the worst of all.

local deeds = require("menus/deeds")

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

local lines, heard, seconds = {}, 0, 0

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

local function makeLines()
    local list = {}
    local all = players()
    local alone = #all == 1 and all[1]
    local function add(entry, rider, number, color)
        local text = langText(entry.key, { n = number })
        table.insert(list, { text = text, name = alone and "" or rider.name(), sound = entry.sound, color = color })
    end
    for _, entry in ipairs(DEEDS) do
        local rider, number = alone, alone and deeds.of(alone, entry.name)
        if not alone then
            rider, number = deeds.most(entry.name)
        end
        if rider and number > 0 and isPlayer(rider) then
            add(entry, rider, number, Color.CREAM)
        end
    end
    for _, entry in ipairs(AWARDS) do
        local rider, number = deeds.most(entry.name)
        if rider and number >= entry.least and isPlayer(rider) then
            add(entry, rider, number, Color.RED)
        end
    end
    if #list == 0 then
        table.insert(list, { text = langText("race.statistics.nothing"), name = "", color = Color.CREAM })
    end
    return list
end

local function shownCount()
    return math.max(math.min(math.floor((seconds - FIRST_AFTER) / EACH) + 1, #lines), 0)
end

menu.add("base:statistics", {
    title_key = "race.statistics.title",
    help_key = "race.results.go_on",
    width = 250,
    top = 44,
    wait = 0.9,
    rows = function()
        local rows = {}
        for number = 1, shownCount() do
            local line = lines[number]
            table.insert(rows, { kind = Row.INFO, key = "line_" .. number, label = line.text, right = line.name, color = line.color })
        end
        return rows
    end,
    draw = function(view)
        seconds = view.seconds
        while heard < shownCount() do
            heard = heard + 1
            if lines[heard].sound then
                sound.play(lines[heard].sound)
            end
        end
    end,
    on_click = function() game.leave() end,
    on_back = game.leave,
})

local statistics = {}

-- Not where the results have said it already, nor for a player alone who is out: he has his own page.
function statistics.areShown()
    local all = players()
    local is_out = #all == 1 and (all[1].isBusted() or all[1].isWrecked())
    return race.mode() ~= GameMode.COP and #all > 0 and not is_out
end

function statistics.open()
    lines, heard, seconds = makeLines(), 0, 0
    menu.open("base:statistics")
end

return statistics
