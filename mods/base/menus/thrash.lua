-- A race of its own, without the Big Game: its kind, the level and the track with its picture, the options and the bikes.
-- What is chosen is in setup.*; these pages only remember what they show.

local choices = require("menus/choices")
local original = require("menus/original")
local players_box = require("menus/players_box")
local nextOf, entryOf, placeOf = choices.nextOf, choices.entryOf, choices.placeOf

local thrash = {}

-- --- The kind of race ---

local RACING, PED_HUNT, LAPS, TAG, DEATHMATCH, FREE_ROAM = "thrash.racing", "thrash.ped_hunt", "thrash.laps", "thrash.tag", "thrash.deathmatch", "thrash.free_roam"
local TYPE_HELP = {
    [RACING] = "thrash.racing.help", [PED_HUNT] = "thrash.ped_hunt.help", [LAPS] = "thrash.laps.help", [TAG] = "thrash.tag.help", [DEATHMATCH] = "thrash.deathmatch.help",
    [FREE_ROAM] = "thrash.free_roam.help",
}
local TYPES = { RACING, PED_HUNT, LAPS, TAG, DEATHMATCH, FREE_ROAM }
local FIRST_MODE = {
    [RACING] = GameMode.THRASH, [PED_HUNT] = GameMode.PED_HUNT, [LAPS] = GameMode.THREE_LAPS, [TAG] = GameMode.TAG, [DEATHMATCH] = GameMode.DEATHMATCH,
    [FREE_ROAM] = GameMode.FREE_ROAM,
}
-- Racing in another way. The level goes with it: scooters have one of their own, and so have players who are the police.
local NORMAL, SCOOTERS, COP_MODE = "thrash.normal", "thrash.scooters", "thrash.cop_mode"
local STYLE_LEVELS = { [NORMAL] = RaceLevel.LEVEL_1, [SCOOTERS] = RaceLevel.SCOOTER, [COP_MODE] = RaceLevel.COP }
local STYLE_HELP = { [NORMAL] = "thrash.style.help", [SCOOTERS] = "thrash.style.help", [COP_MODE] = "thrash.cop_mode.help" }
local IS_ON_ROADS = { [RACING] = true, [PED_HUNT] = true, [FREE_ROAM] = true }  -- the others are for the arenas

local function typeOf(race)
    if race.mode == GameMode.COP then
        return RACING
    end
    for _, kind in ipairs({ RACING, PED_HUNT, TAG, DEATHMATCH, FREE_ROAM }) do
        if race.mode == FIRST_MODE[kind] then
            return kind
        end
    end
    return LAPS
end

local function styleOf(race)
    return race.mode == GameMode.COP and COP_MODE or race.level == RaceLevel.SCOOTER and SCOOTERS or NORMAL
end

-- Races that players have made are in one level's list, or in the custom one.
local function isOwnRace(track, kind, level)
    return track.list_level == level and (kind == FREE_ROAM or track.is_circuit ~= (IS_ON_ROADS[kind] or false))
end

local function ownRaces(kind, level)
    local own = {}
    for _, track in ipairs(setup.tracks()) do
        if isOwnRace(track, kind, level) then
            table.insert(own, track.id)
        end
    end
    return own
end

-- The level in whose list the race is. Its riders and bikes can be those of another one.
local function listLevel(race)
    local track = entryOf(setup.tracks(), race.track)
    return track and track.list_level ~= "" and race.level ~= RaceLevel.COP and track.list_level or race.level
end

-- Players are the police only in a race to the finish.
local function levelsFor(kind)
    local levels = table.move(choices.LEVELS, 1, #choices.LEVELS, 1, {})
    if #ownRaces(kind, choices.CUSTOM) > 0 then
        table.insert(levels, choices.CUSTOM)
    end
    if kind == RACING then
        table.insert(levels, RaceLevel.COP)
    end
    return levels
end

local function modeFor(kind, level)
    return level == RaceLevel.COP and GameMode.COP or FIRST_MODE[kind]
end

-- The map of a mod that the race is on, or nil for the original's.
local function mapOf(race)
    local track = entryOf(setup.tracks(), race.track)
    return track and track.map ~= "" and entryOf(setup.maps(), track.map) or nil
end

-- A mod's map has the same races on every level. For a race to the finish they are roads, for laps and the like rings; a
-- free roam begins on either.
local function tracksOfMap(map, kind)
    local tracks = {}
    for _, track in ipairs(setup.tracks()) do
        if track.map == map.id and (kind == FREE_ROAM or track.is_circuit ~= (IS_ON_ROADS[kind] or false)) then
            table.insert(tracks, track.id)
        end
    end
    return tracks
end

local function tracksFor(kind, level, map)
    if map then
        return tracksOfMap(map, kind)
    end
    if level == choices.CUSTOM then
        return ownRaces(kind, level)
    end
    if IS_ON_ROADS[kind] and kind ~= FREE_ROAM then
        return setup.tracksOf(level)
    end
    local arenas = kind == FREE_ROAM and setup.tracksOf(level) or {}  -- a free roam begins anywhere
    for _, track in ipairs(setup.tracks()) do
        if track.is_circuit and track.map == "" and (track.list_level == "" or track.list_level == level) then
            table.insert(arenas, track.id)
        end
    end
    return arenas
end

-- The race of that kind and level that has the same number, or the first one.
-- `map`: a mod's; without it the original's.
local function chooseRace(kind, level, map)
    local race = setup.race()
    local old_kind = typeOf(race)
    local old_place = placeOf(tracksFor(old_kind, listLevel(race), mapOf(race)), race.track)
    if map and #tracksOfMap(map, kind) == 0 then
        map = nil
    end
    if kind ~= RACING and level == RaceLevel.COP then
        level = RaceLevel.LEVEL_1
    end
    if map and level == choices.CUSTOM then
        level = race.level
    end
    local tracks = tracksFor(kind, level, map)
    if #tracks == 0 then  -- no custom race of this kind
        level = race.level
        tracks = tracksFor(kind, level, map)
    end
    -- Only a race to the finish lets one choose these, and a number from there would stay without being seen.
    local function forgetAmounts()
        if kind ~= old_kind then
            setup.setVehicles(nil)
            setup.setPeople(nil)
            setup.setPolice(nil)
        end
    end
    forgetAmounts()
    if not placeOf(tracks, race.track) then
        setup.setTrack(tracks[old_place or 1] or tracks[1])
    end
    if kind ~= typeOf(setup.race()) or (level == RaceLevel.COP) ~= (setup.race().mode == GameMode.COP) then
        setup.setMode(modeFor(kind, level))
    end
    if listLevel(setup.race()) == level and entryOf(setup.tracks(), setup.race().track).list_level ~= "" then
        return  -- a race that somebody has made brings its own amounts, level and bikes
    end
    forgetAmounts()
    setup.setLevel(level)
    setup.giveBikes(level)
end

-- If the map has no races of this kind, it is the first kind that it has.
local function chooseMap(map)
    local race = setup.race()
    local kind = typeOf(race)
    if map and #tracksOfMap(map, kind) == 0 then
        for _, other in ipairs(TYPES) do
            if #tracksOfMap(map, other) > 0 then
                kind = other
                break
            end
        end
    end
    chooseRace(kind, listLevel(race), map)
end

-- Only there if a mod has brought a map.
local function addMapRow(rows, race)
    local maps = { {} }  -- the first one is the original's
    table.move(setup.maps(), 1, #setup.maps(), 2, maps)
    if #maps == 1 then
        return
    end
    local map = mapOf(race)
    local place = 1
    for i, other in ipairs(maps) do
        place = map and other.id == map.id and i or place
    end
    table.insert(rows, {
        kind = Row.CHOICE, key = "map", label_key = "thrash.map", value = map and map.name or langText("thrash.map.original"), size = original.SMALL,
        on_change = function(direction)
            local next = maps[(place - 1 + direction) % #maps + 1]
            chooseMap(next.id and next or nil)
        end,
    })
end

-- Whatever was chosen elsewhere becomes something that these pages can show.
function thrash.prepare()
    local race = setup.race()
    chooseRace(typeOf(race), race.mode == GameMode.COP and RaceLevel.COP or listLevel(race), mapOf(race))
end

function thrash.addTypeRows(rows)
    local race = setup.race()
    local kind = typeOf(race)
    table.insert(rows, {
        kind = Row.CHOICE, key = "type", label_key = "thrash.type", value_key = kind, help_key = TYPE_HELP[kind],
        on_change = function(direction) chooseRace(nextOf(TYPES, kind, direction), listLevel(race), mapOf(race)) end,
    })
    local style = styleOf(race)
    local styles = kind == RACING and { NORMAL, SCOOTERS, COP_MODE } or { NORMAL, SCOOTERS }
    table.insert(rows, {
        kind = Row.CHOICE, key = "style", label_key = "thrash.style", value_key = style, help_key = STYLE_HELP[style],
        on_change = function(direction) chooseRace(kind, STYLE_LEVELS[nextOf(styles, style, direction)], mapOf(race)) end,
    })
end

-- --- The options, below their row ---

local are_options_open = false
-- With these all options fit above the track's name. The rows over them are smaller too while they are open.
local OPTION_SIZE, SIZE_WITH_OPTIONS = 7.5, 11

local FEW_RIDERS, SOME_RIDERS, LOTS_OF_RIDERS = 4, 7, 10
local VEHICLES, PEOPLE, POLICE = choices.VEHICLES, choices.PEOPLE, choices.POLICE

local RIDER_KEYS = { [0] = "thrash.opponents.none", [FEW_RIDERS] = "thrash.opponents.few", [SOME_RIDERS] = "thrash.opponents.some", [LOTS_OF_RIDERS] = "thrash.opponents.lots" }
local TRAFFIC_KEYS = { [0] = "thrash.traffic.none", [VEHICLES.FEW] = "thrash.traffic.few", [VEHICLES.SOME] = "thrash.traffic.some", [VEHICLES.LOTS] = "thrash.traffic.lots" }
local PEOPLE_KEYS = { [0] = "thrash.people.none", [PEOPLE.FEW] = "thrash.people.few", [PEOPLE.SOME] = "thrash.people.some", [PEOPLE.LOTS] = "thrash.people.lots" }
local POLICE_KEYS = { [0] = "thrash.police.none", [POLICE.FEW] = "thrash.police.few", [POLICE.SOME] = "thrash.police.some", [POLICE.LOTS] = "thrash.police.lots" }
local SKILL_KEYS = { [0] = "thrash.skill.easiest", [25] = "thrash.skill.easy", [50] = "thrash.skill.average", [75] = "thrash.skill.tougher", [100] = "thrash.skill.toughest" }

-- A word for the usual amounts, a number for any other.
local function amountText(amount, keys, number_key)
    return keys[amount] and langText(keys[amount]) or langText(number_key, { n = string.format("%g", amount) })
end

-- One of a list with an end, which has no bracket there. Something else, from the page with all settings, has both.
local function optionRow(key, list, now, text, set)
    local place = placeOf(list, now)
    return {
        kind = Row.CHOICE, key = key, value = text, size = OPTION_SIZE, indent = 4, has_left = place ~= 1, has_right = place ~= #list,
        on_change = function(direction) set(nextOf(list, now, direction)) end,
    }
end

local function amountRow(key, amounts, now, keys, number_key, set)
    return optionRow(key, { 0, amounts.FEW, amounts.SOME, amounts.LOTS }, now, amountText(now, keys, number_key), set)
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
    table.insert(rows, optionRow("opponents", amounts, riders, amountText(riders, RIDER_KEYS, "thrash.opponents.number"), function(number)
        setup.setComputerRiders(number)
        if is_racing and number >= LOTS_OF_RIDERS and race.police_riders >= POLICE.LOTS then
            setup.setPolice(POLICE.SOME)
        end
    end))
    if is_racing then
        table.insert(rows, amountRow("police", POLICE, race.police_riders, POLICE_KEYS, "thrash.police.number", function(number)
            setup.setPolice(number)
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
    if race.computer_riders > 0 then
        local text = amountText(race.computer_skill, SKILL_KEYS, "thrash.skill.percent")
        table.insert(rows, optionRow("skill", choices.SKILLS, race.computer_skill, text, setup.setComputerSkill))
    end
    if typeOf(race) ~= FREE_ROAM then
        addOpponents(rows, race)
    end
    if typeOf(race) == RACING or typeOf(race) == FREE_ROAM then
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

local MAP_PICTURE = 125  -- so large is the longer side of a mod's

-- `race`: as setup.race() or online.race() give it.
function thrash.drawTrack(view, race)
    if not draw.hasPictures() then
        return
    end
    local track = entryOf(setup.tracks(), race.track)
    if not track then
        return
    end
    local map = track.map ~= "" and entryOf(setup.maps(), track.map)
    if map then
        if map.has_picture then
            local width, height = draw.pictureSize(map.id)
            local scale = MAP_PICTURE / math.max(width, height)
            draw.picture(map.id, original.left(view) + 225 - width * scale / 2, 112 - height * scale / 2, { width = width * scale, height = height * scale })
        end
    elseif not track.is_circuit then
        original.picture(view, track.id, 160, 120)
    elseif ARENA_PICTURES[track.id] then
        drawArena(ARENA_PICTURES[track.id], original.left(view) + 190, 125)
    end
    local kind = typeOf(race)
    local line = kind == FREE_ROAM and langText("thrash.free_roam.goal") or IS_ON_ROADS[kind] and langText("thrash.length", { km = choices.kilometres(track) })
        or langText(kind == LAPS and choices.MODES[race.mode] or kind == TAG and "thrash.tag.goal" or "thrash.deathmatch.goal")
    original.text(view, langText(kind), 40, 33, { size = 8, color = original.GREEN })
    original.box(view, 40, 175, 148, 38)
    original.text(view, langText(track.name_key), 44, 178, { width = 141 })
    original.text(view, line, 44, 194, { width = 141 })
end

-- What a track is called: in a free roam only the place where it begins.
local function raceKey(kind) return kind == FREE_ROAM and "thrash.free_roam.start" or "thrash.race" end

local function levelValue(race)
    local level = listLevel(race)
    return level:match("%d+$") or choices.levelText(level)
end

-- What somebody else has chosen, only to look at.
function thrash.addRaceInfo(rows, race)
    local kind = typeOf(race)
    local function show(key, label_key, value)
        table.insert(rows, { kind = Row.INFO, key = key, label = label_key and langText(label_key) or value, value = label_key and value or nil })
    end
    show("level", "race.level", levelValue(race))
    show("race", raceKey(kind), placeOf(tracksFor(kind, listLevel(race), mapOf(race)), race.track) or "")
    if kind ~= FREE_ROAM then
        show("opponents", nil, amountText(race.computer_riders, RIDER_KEYS, "thrash.opponents.number"))
    end
    if race.computer_riders > 0 then
        show("skill", nil, amountText(race.computer_skill, SKILL_KEYS, "thrash.skill.percent"))
    end
    if IS_ON_ROADS[kind] then
        if kind ~= FREE_ROAM then
            show("police", nil, amountText(race.police_riders, POLICE_KEYS, "thrash.police.number"))
        end
        show("traffic", nil, amountText(race.vehicles_per_km, TRAFFIC_KEYS, "thrash.traffic.number"))
        show("people", nil, amountText(race.people_per_km, PEOPLE_KEYS, "thrash.people.number"))
    end
end

local SIZE_WITH_MAP = 0.86 * original.LARGE  -- so that all rows fit without a scroll bar

menu.add("base:thrash", {
    look = Look.GAME,
    background = "base:sprite_thrash_backdrop",
    title_key = "thrash.title",
    top = 48, bottom = 173, width = 150, size = original.LARGE,
    draw = function(view)
        thrash.drawTrack(view, setup.race())
        players_box(view)
    end,
    rows = function()
        local race = setup.race()
        local kind = typeOf(race)
        local tracks = tracksFor(kind, listLevel(race), mapOf(race))
        local rows = {}
        addMapRow(rows, race)
        for _, row in ipairs({
            {
                kind = Row.CHOICE, key = "level", label_key = "race.level", value = levelValue(race),
                on_change = function(direction) chooseRace(kind, nextOf(levelsFor(kind), listLevel(race), direction), mapOf(race)) end,
            },
            {
                kind = Row.CHOICE, key = "race", label_key = raceKey(kind), value = placeOf(tracks, race.track) or 1,
                on_change = function(direction) setup.setTrack(nextOf(tracks, race.track, direction)) end,
            },
        }) do
            table.insert(rows, row)
        end
        -- Online everybody picks a bike then, and the race waits for that.
        table.insert(rows, { kind = Row.ACTION, key = "start", label_key = kind == FREE_ROAM and "thrash.free_roam.go" or "thrash.go", on_use = online.isOnline() and online.letPick or setup.start })
        table.insert(rows, { kind = Row.ACTION, key = "options", label_key = "main.options", on_use = function() are_options_open = not are_options_open end })
        if are_options_open then
            for _, row in ipairs(rows) do
                row.size = SIZE_WITH_OPTIONS
            end
            addOptions(rows)
        elseif not online.isOnline() then
            table.insert(rows, { kind = Row.ACTION, key = "bikes", label_key = "thrash.bikes", size = original.SMALL, on_use = function() menu.open("base:bikes") end })
            table.insert(rows, { kind = Row.ACTION, key = "quit", label_key = "thrash.quit", size = original.SMALL, on_use = menu.close })
        end
        if rows[1].key == "map" and not are_options_open then
            for _, row in ipairs(rows) do
                row.size = row.size or SIZE_WITH_MAP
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

-- With its rider, who counts from 1, before that panel. Also for the Big Game's shop.
function thrash.drawBike(view, id, rider, panel)
    local bike = entryOf(setup.bikes(), id)
    if not settings.hasNewGraphics() then
        original.picture(view, panel, 195, 143)  -- a piece of the original's background, which the new one doesn't have
    end
    original.text(view, langText(bike.name_key), 35, 32, { size = 0.9 * original.LARGE, width = 122, color = original.GREEN })
    for i, entry in ipairs(STATS) do
        local stat, name_key = entry[1], entry[2]
        local y = 56 + 26 * (i - 1)
        original.text(view, langText(name_key), 40, y)
        original.box(view, 42, y + 18, bike[stat] * 0.7, 6, Color.BLACK)
        original.box(view, 40, y + 16, bike[stat] * 0.7, 6, color(0.8, 0.7, 0.2))
    end
    original.picture(view, bike.id, 193, 120, { rider = rider })
end

local WEAPON_TOP = 74  -- above the rider

function thrash.drawShownBike(view)
    local player = setup.player(math.min(shown_player, setup.playerCount()))
    thrash.drawBike(view, player.bike, player.rider, "base:sprite_thrash_panel")
    original.text(view, langText("bikes.weapon.keys"), 225, WEAPON_TOP + 16, { size = 6, width = 130, is_centered = true })
end

-- The [ and ] on the panel around the bike are for the one before and the next. Up and Down are for its rider.
function thrash.bikeRow()
    return { kind = Row.CHOICE, key = "bike", value = "", x = 132, y = 90, width = 126, height = 104, size = 38 }
end

function thrash.changeWeapon(direction)
    local weapons = setup.weapons()
    setup.setWeapon(shown_player, nextOf(weapons, entryOf(weapons, setup.player(shown_player).weapon), direction).id)
end

-- on_done: once every player at this PC has a bike.
function thrash.bikeRows(on_done)
    local count = setup.playerCount()
    shown_player = math.min(shown_player, count)
    local player = setup.player(shown_player)
    local offered = {}
    for _, other in ipairs(setup.bikes()) do
        if other.level == setup.race().level then
            table.insert(offered, other)
        end
    end
    local row = thrash.bikeRow()
    row.on_change = function(direction)
        setup.setBike(shown_player, nextOf(offered, nil, direction, function(other) return other.id == player.bike end).id)
    end
    row.on_up_down = function(direction) setup.setRider(shown_player, choices.nextRider(player.rider, -direction)) end
    row.on_use = function()
        if shown_player < count then
            shown_player = shown_player + 1
        else
            shown_player = 1
            on_done()
        end
    end
    local weapon = entryOf(setup.weapons(), player.weapon)
    -- Up and Down are the rider's, so the page's on_shoulder changes it too.
    local rows = { row, {
        kind = Row.CHOICE, key = "weapon", value = langText("bikes.weapon", { weapon = langText(weapon.name_key) }), x = 158, y = WEAPON_TOP, width = 134, height = 16, size = original.SMALL,
        on_change = thrash.changeWeapon,
    } }
    if count > 1 then
        table.insert(rows, {
            kind = Row.CHOICE, key = "player_shown", value = langText("bikes.player", { n = shown_player }), x = 185, y = 56, width = 84, height = 16, size = original.SMALL,
            on_change = function(direction) shown_player = (shown_player - 1 + direction) % count + 1 end,
        })
    end
    return rows
end

menu.add("base:bikes", {
    look = Look.GAME,
    background = "base:sprite_thrash_backdrop",
    title_key = "thrash.bikes",
    draw = thrash.drawShownBike,
    on_shoulder = thrash.changeWeapon,
    confirm_key = "big_game.done",
    rows = function() return thrash.bikeRows(menu.close) end,
})

return thrash
