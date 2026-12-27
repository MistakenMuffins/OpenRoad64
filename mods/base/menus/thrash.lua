-- A race of its own, without the Big Game: its kind, the level and the track with its picture, the options and the bikes.
-- What is chosen is in setup.*; these pages only remember what they show.

local choices = require("menus/choices")
local players_box = require("menus/players_box")
local nextOf, entryOf, placeOf = choices.nextOf, choices.entryOf, choices.placeOf

local thrash = {}

-- --- The kind of race ---

local RACING, PED_HUNT, LAPS, TAG, DEATHMATCH = "thrash.racing", "thrash.ped_hunt", "thrash.laps", "thrash.tag", "thrash.deathmatch"
local TYPE_HELP = {
    [RACING] = "thrash.racing.help", [PED_HUNT] = "thrash.ped_hunt.help", [LAPS] = "thrash.laps.help", [TAG] = "thrash.tag.help", [DEATHMATCH] = "thrash.deathmatch.help",
}
local TYPES = { RACING, PED_HUNT, LAPS, TAG, DEATHMATCH }
local FIRST_MODE = {
    [RACING] = GameMode.THRASH, [PED_HUNT] = GameMode.PED_HUNT, [LAPS] = GameMode.THREE_LAPS, [TAG] = GameMode.TAG, [DEATHMATCH] = GameMode.DEATHMATCH,
}
-- Racing in another way. The level goes with it: scooters have one of their own, and so have players who are the police.
local NORMAL, SCOOTERS, COP_MODE = "thrash.normal", "thrash.scooters", "thrash.cop_mode"
local STYLE_LEVELS = { [NORMAL] = RaceLevel.LEVEL_1, [SCOOTERS] = RaceLevel.SCOOTER, [COP_MODE] = RaceLevel.COP }
local STYLE_HELP = { [NORMAL] = "thrash.style.help", [SCOOTERS] = "thrash.style.help", [COP_MODE] = "thrash.cop_mode.help" }
local IS_ON_ROADS = { [RACING] = true, [PED_HUNT] = true }  -- the others are for the arenas

local GREEN = color(0.5, 1, 0.5)
local SHADE = color(0, 0, 0, 0.3)

local function typeOf(race)
    if race.mode == GameMode.COP then
        return RACING
    end
    for _, kind in ipairs({ RACING, PED_HUNT, TAG, DEATHMATCH }) do
        if race.mode == FIRST_MODE[kind] then
            return kind
        end
    end
    return LAPS
end

local function styleOf(race)
    return race.mode == GameMode.COP and COP_MODE or race.level == RaceLevel.SCOOTER and SCOOTERS or NORMAL
end

-- Players are the police only in a race to the finish.
local function levelsFor(kind)
    local levels = table.move(choices.LEVELS, 1, #choices.LEVELS, 1, {})
    if kind == RACING then
        table.insert(levels, RaceLevel.COP)
    end
    return levels
end

local function modeFor(kind, level)
    return level == RaceLevel.COP and GameMode.COP or FIRST_MODE[kind]
end

local function tracksFor(kind, level)
    if IS_ON_ROADS[kind] then
        return setup.tracksOf(level)
    end
    local arenas = {}
    for _, track in ipairs(setup.tracks()) do
        if track.is_circuit then
            table.insert(arenas, track.id)
        end
    end
    return arenas
end

-- The race of that kind and level that has the same number, or the first one.
local function chooseRace(kind, level)
    local race = setup.race()
    local old_kind = typeOf(race)
    local old_place = placeOf(tracksFor(old_kind, race.level), race.track)
    if kind ~= RACING and level == RaceLevel.COP then
        level = RaceLevel.LEVEL_1
    end
    local tracks = tracksFor(kind, level)
    if not placeOf(tracks, race.track) then
        setup.setTrack(tracks[old_place or 1] or tracks[1])
    end
    if kind ~= typeOf(setup.race()) or (level == RaceLevel.COP) ~= (setup.race().mode == GameMode.COP) then
        setup.setMode(modeFor(kind, level))
    end
    if kind ~= old_kind then
        -- Only a race to the finish lets one choose these, and a number from there would stay without being seen.
        setup.setVehicles(nil)
        setup.setPeople(nil)
        choices.setPolice(nil)
    end
    setup.setLevel(level)
    setup.giveBikes(level)
end

-- Whatever was chosen elsewhere becomes something that these pages can show.
function thrash.prepare()
    local race = setup.race()
    chooseRace(typeOf(race), race.mode == GameMode.COP and RaceLevel.COP or race.level)
end

function thrash.addTypeRows(rows)
    local race = setup.race()
    local kind = typeOf(race)
    table.insert(rows, {
        kind = Row.CHOICE, key = "type", label_key = "thrash.type", value_key = kind, help_key = TYPE_HELP[kind],
        on_change = function(direction) chooseRace(nextOf(TYPES, kind, direction), race.level) end,
    })
    local style = styleOf(race)
    local styles = kind == RACING and { NORMAL, SCOOTERS, COP_MODE } or { NORMAL, SCOOTERS }
    table.insert(rows, {
        kind = Row.CHOICE, key = "style", label_key = "thrash.style", value_key = style, help_key = STYLE_HELP[style],
        on_change = function(direction) chooseRace(kind, STYLE_LEVELS[nextOf(styles, style, direction)]) end,
    })
end

-- --- The options, below their row ---

local are_options_open = false
-- With these all options fit above the track's name. The rows over them are smaller too while they are open.
local OPTION_SIZE, SIZE_WITH_OPTIONS = 7, 10

local FEW_RIDERS, SOME_RIDERS, LOTS_OF_RIDERS = 4, 7, 10
local VEHICLES, PEOPLE, POLICE = choices.VEHICLES, choices.PEOPLE, choices.POLICE

local RIDER_KEYS = { [0] = "thrash.opponents.none", [FEW_RIDERS] = "thrash.opponents.few", [SOME_RIDERS] = "thrash.opponents.some", [LOTS_OF_RIDERS] = "thrash.opponents.lots" }
local TRAFFIC_KEYS = { [0] = "thrash.traffic.none", [VEHICLES.FEW] = "thrash.traffic.few", [VEHICLES.SOME] = "thrash.traffic.some", [VEHICLES.LOTS] = "thrash.traffic.lots" }
local PEOPLE_KEYS = { [0] = "thrash.people.none", [PEOPLE.FEW] = "thrash.people.few", [PEOPLE.SOME] = "thrash.people.some", [PEOPLE.LOTS] = "thrash.people.lots" }
local POLICE_KEYS = { [0] = "thrash.police.none", [POLICE.FEW] = "thrash.police.few", [POLICE.SOME] = "thrash.police.some", [POLICE.LOTS] = "thrash.police.lots" }
local SKILL_KEYS = { [0] = "thrash.skill.easiest", [25] = "thrash.skill.easy", [50] = "thrash.skill.average", [75] = "thrash.skill.tougher", [100] = "thrash.skill.toughest" }

-- One of a list with an end, which has no bracket there. Something else, from the page with all settings, has both.
local function optionRow(key, list, now, text, set)
    local place = placeOf(list, now)
    return {
        kind = Row.CHOICE, key = key, value = text, size = OPTION_SIZE, indent = 4, has_left = place ~= 1, has_right = place ~= #list,
        on_change = function(direction) set(nextOf(list, now, direction)) end,
    }
end

local function amountRow(key, amounts, now, keys, number_key, set)
    local text = keys[now] and langText(keys[now]) or langText(number_key, { n = string.format("%g", now) })
    return optionRow(key, { 0, amounts.FEW, amounts.SOME, amounts.LOTS }, now, text, set)
end

-- As on the N64, lots of vehicles and lots of people don't go together here, and neither do lots of opponents and lots of police:
-- what wasn't changed last drops to some. The page with all settings has no such rule.
local function addOpponents(rows, race)
    local is_racing = typeOf(race) == RACING
    local amounts = { 0, FEW_RIDERS, SOME_RIDERS, LOTS_OF_RIDERS }
    if race.mode == GameMode.COP then
        table.remove(amounts, 1)  -- the police needs somebody to chase
    end
    local riders = race.computer_riders
    table.insert(rows, optionRow("opponents", amounts, riders,
        RIDER_KEYS[riders] and langText(RIDER_KEYS[riders]) or langText("thrash.opponents.number", { n = riders }), function(number)
            setup.setComputerRiders(number)
            if is_racing and number >= LOTS_OF_RIDERS and race.police_riders >= POLICE.LOTS then
                choices.setPolice(POLICE.SOME)
            end
        end))
    if is_racing then
        table.insert(rows, amountRow("police", POLICE, race.police_riders, POLICE_KEYS, "thrash.police.number", function(number)
            choices.setPolice(number)
            if number >= POLICE.LOTS and riders >= LOTS_OF_RIDERS then
                setup.setComputerRiders(SOME_RIDERS)
            end
        end))
    end
end

local function addWhatComes(rows, race)
    table.insert(rows, amountRow("traffic", VEHICLES, race.vehicles_per_km, TRAFFIC_KEYS, "thrash.traffic.number", function(number)
        setup.setVehicles(number)
        if number >= VEHICLES.LOTS and race.people_per_km >= PEOPLE.LOTS then
            setup.setPeople(PEOPLE.SOME)
        end
    end))
    table.insert(rows, amountRow("people", PEOPLE, race.people_per_km, PEOPLE_KEYS, "thrash.people.number", function(number)
        setup.setPeople(number)
        if number >= PEOPLE.LOTS and race.vehicles_per_km >= VEHICLES.LOTS then
            setup.setVehicles(VEHICLES.SOME)
        end
    end))
end

local function addOptions(rows)
    local race = setup.race()
    if typeOf(race) == LAPS then
        table.insert(rows, optionRow("laps", choices.LAP_MODES, race.mode, langText(choices.MODES[race.mode]), setup.setMode))
    end
    local riders = race.computer_riders
    if riders > 0 then
        local text = SKILL_KEYS[race.computer_skill] and langText(SKILL_KEYS[race.computer_skill]) or langText("thrash.skill.percent", { n = race.computer_skill })
        table.insert(rows, optionRow("skill", choices.SKILLS, race.computer_skill, text, setup.setComputerSkill))
    end
    addOpponents(rows, race)
    if typeOf(race) == RACING then
        addWhatComes(rows, race)
    end
    table.insert(rows, { kind = Row.ACTION, key = "more", label_key = "thrash.more", size = OPTION_SIZE, indent = 4, on_use = function() menu.open("base:race") end })
end

-- --- The page with the track ---

local ARENA_PICTURES = {
    ["base:track_double_eight"] = "base:sprite_arena_2",
    ["base:track_pit_of_despair"] = "base:sprite_arena_3",
    ["base:track_sewers"] = "base:sprite_arena_5",
    ["base:track_figure_eight"] = "base:sprite_arena_1",
    ["base:track_gravel_pit"] = "base:sprite_arena_4",
}

local function drawArena(picture, x, y)
    local width, height = draw.pictureSize(picture)
    draw.box(x + width / 2, y - height / 2 + 5, 5, height, color(0, 0, 0, 0.5))
    draw.box(x - width / 2 + 5, y + height / 2, width - 5, 5, color(0, 0, 0, 0.5))
    draw.picture(picture, x - width / 2, y - height / 2)
end

-- `race`: as setup.race() or online.race() give it.
function thrash.drawTrack(view, race)
    if not draw.hasPictures() then
        return
    end
    local track = entryOf(setup.tracks(), race.track)
    if not track then
        return
    end
    local left = view.width / 2 - 160
    if track.is_circuit then
        if ARENA_PICTURES[track.id] then
            drawArena(ARENA_PICTURES[track.id], left + 213, 118)
        end
    else
        local width, height = draw.pictureSize(track.id)
        draw.picture(track.id, left + 209 - width / 2, 118 - height / 2)
    end
    local kind = typeOf(race)
    local line = IS_ON_ROADS[kind] and langText("thrash.length", { km = choices.kilometres(track) })
        or langText(kind == LAPS and choices.MODES[race.mode] or kind == TAG and "thrash.tag.goal" or "thrash.deathmatch.goal")
    local look = { size = 8, font = Font.GAME, shadow = true, color = color(0.7, 0.7, 0.7) }
    draw.text(langText(kind), left + 40, 34, { size = 8, font = Font.GAME, shadow = true, color = GREEN })
    draw.box(left + 40, 171, 148, 31, SHADE)
    draw.text(langText(track.name_key), left + 45, 176, look)
    draw.text(line, left + 45, 189, look)
end

local function levelValue(race) return race.level:match("%d+$") or choices.levelText(race.level) end

local function amountText(amount, keys, number_key) return keys[amount] and langText(keys[amount]) or langText(number_key, { n = string.format("%g", amount) }) end

-- What somebody else has chosen, only to look at.
function thrash.addRaceInfo(rows, race)
    local kind = typeOf(race)
    local function show(key, label_key, value)
        table.insert(rows, { kind = Row.INFO, key = key, label = label_key and langText(label_key) or value, value = label_key and value or nil })
    end
    show("level", "race.level", levelValue(race))
    show("race", "thrash.race", placeOf(tracksFor(kind, race.level), race.track) or "")
    show("opponents", nil, amountText(race.computer_riders, RIDER_KEYS, "thrash.opponents.number"))
    if race.computer_riders > 0 then
        show("skill", nil, amountText(race.computer_skill, SKILL_KEYS, "thrash.skill.percent"))
    end
    if IS_ON_ROADS[kind] then
        show("police", nil, amountText(race.police_riders, POLICE_KEYS, "thrash.police.number"))
        show("traffic", nil, amountText(race.vehicles_per_km, TRAFFIC_KEYS, "thrash.traffic.number"))
        show("people", nil, amountText(race.people_per_km, PEOPLE_KEYS, "thrash.people.number"))
    end
end

menu.add("base:thrash", {
    look = Look.GAME,
    background = "base:sprite_thrash_backdrop",
    title_key = "thrash.title",
    top = 46, bottom = 170, width = 118, size = 14,
    draw = function(view)
        thrash.drawTrack(view, setup.race())
        players_box(view)
    end,
    rows = function()
        local race = setup.race()
        local kind = typeOf(race)
        local tracks = tracksFor(kind, race.level)
        local rows = {
            {
                kind = Row.CHOICE, key = "level", label_key = "race.level", value = levelValue(race),
                on_change = function(direction) chooseRace(kind, nextOf(levelsFor(kind), race.level, direction)) end,
            },
            {
                kind = Row.CHOICE, key = "race", label_key = "thrash.race", value = placeOf(tracks, race.track) or 1,
                on_change = function(direction) setup.setTrack(nextOf(tracks, race.track, direction)) end,
            },
        }
        -- Online everybody picks a bike then, and the race waits for that.
        table.insert(rows, { kind = Row.ACTION, key = "start", label_key = "thrash.go", on_use = online.isOnline() and online.letPick or setup.start })
        table.insert(rows, { kind = Row.ACTION, key = "options", label_key = "main.options", on_use = function() are_options_open = not are_options_open end })
        if are_options_open then
            for _, row in ipairs(rows) do
                row.size = SIZE_WITH_OPTIONS
            end
            addOptions(rows)
        else
            if not online.isOnline() then
                table.insert(rows, { kind = Row.ACTION, key = "bikes", label_key = "thrash.bikes", size = 10, on_use = function() menu.open("base:bikes") end })
                table.insert(rows, { kind = Row.ACTION, key = "quit", label_key = "thrash.quit", size = 10, on_use = menu.close })
            end
        end
        return rows
    end,
    on_back = function()
        if are_options_open then
            are_options_open = false
            menu.select("options")
        else
            menu.close()
        end
    end,
})

-- --- The bikes ---

local shown_player = 1

local STATS = { { "acceleration", "bikes.acceleration" }, { "handling", "bikes.handling" }, { "durability", "bikes.durability" } }

-- With its rider, who counts from 1. Also for the Big Game's shop.
function thrash.drawBike(view, id, rider)
    local bike = entryOf(setup.bikes(), id)
    local left = view.width / 2 - 160
    local BAR = color(0.8, 0.7, 0.2)
    for i, entry in ipairs(STATS) do
        local stat, name_key = entry[1], entry[2]
        local y = 98 + 22 * (i - 1)
        draw.text(langText(name_key), left + 40, y, { size = 7.5, font = Font.GAME, shadow = true, color = color(0.7, 0.7, 0.7) })
        draw.box(left + 42, y + 12, bike[stat] * 0.7, 6, Color.BLACK)
        draw.box(left + 40, y + 10, bike[stat] * 0.7, 6, BAR)
    end
    if draw.hasPictures() then
        local width, height = draw.pictureSize(bike.id)
        draw.picture(bike.id, left + 205 - width / 2, 120 - height / 2, { rider = rider })
    end
end

function thrash.drawShownBike(view)
    local player = setup.player(math.min(shown_player, setup.playerCount()))
    thrash.drawBike(view, player.bike, player.rider)
end

function thrash.bikeRows()
    local count = setup.playerCount()
    shown_player = math.min(shown_player, count)
    local player = setup.player(shown_player)
    local bike = entryOf(setup.bikes(), player.bike)
    local offered = {}
    for _, other in ipairs(setup.bikes()) do
        if other.level == setup.race().level then
            table.insert(offered, other)
        end
    end
    local rows = {}
    if count > 1 then
        table.insert(rows, {
            kind = Row.CHOICE, key = "player_shown", label_key = "bikes.player", value = shown_player,
            on_change = function(direction) shown_player = (shown_player - 1 + direction) % count + 1 end,
        })
    end
    table.insert(rows, {
        kind = Row.CHOICE, key = "bike", label_key = "race.bike", value_key = bike.name_key,
        on_change = function(direction)
            setup.setBike(shown_player, nextOf(offered, nil, direction, function(other) return other.id == bike.id end).id)
        end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "rider", label_key = "race.rider", value = choices.riderText(player.rider, setup.race().mode),
        on_change = function(direction) setup.setRider(shown_player, choices.nextRider(player.rider, direction)) end,
    })
    return rows
end

menu.add("base:bikes", {
    look = Look.GAME,
    background = "base:sprite_thrash_backdrop",
    title_key = "thrash.bikes",
    top = 50, bottom = 94, size = 11,
    draw = thrash.drawShownBike,
    has_confirm = false,
    rows = thrash.bikeRows,
})

return thrash
