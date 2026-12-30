-- All settings of a race on one page: more than the original's menus have, such as the physics and hundreds of riders. Also
-- who rides with what. setup.* has what is chosen.

local choices = require("menus/choices")
local weather = require("menus/weather")
local nextOf, entryOf, levelText = choices.nextOf, choices.entryOf, choices.levelText

local MODES = choices.MODES
local MODE_HELP = {
    [GameMode.PED_HUNT] = "race.mode.ped_hunt.help", [GameMode.COP] = "race.mode.cop.help", [GameMode.FREE_ROAM] = "race.mode.free_roam.help",
}

-- false is automatic.
local LEVELS = { false, RaceLevel.LEVEL_1, RaceLevel.LEVEL_2, RaceLevel.LEVEL_3, RaceLevel.LEVEL_4, RaceLevel.LEVEL_5, RaceLevel.SCOOTER, RaceLevel.INSANITY }
local POLICE_LEVELS = table.move(LEVELS, 1, #LEVELS, 1, {})
table.insert(POLICE_LEVELS, RaceLevel.COP)

local HANDLINGS = { [Handling.ORIGINAL] = "race.handling.original", [Handling.QUICK] = "race.handling.quick" }

-- The original's few, some and lots are 4, 7 and 10. More was too much for it.
local COMPUTER_RIDERS = { 0, 1, 2, 4, 7, 10, 13, 20, 30, 50, 75, 100, 150, 200 }
-- Vehicles for each kilometre. False is as many as the original has in such a race.
local function amountsOf(original)
    return { false, 0, original.FEW, original.SOME, original.LOTS },
        { [0] = "race.amount.none", [original.FEW] = "race.amount.few", [original.SOME] = "race.amount.some", [original.LOTS] = "race.amount.lots" }
end
local VEHICLES, VEHICLE_KEYS = amountsOf(choices.VEHICLES)
local PEOPLE, PEOPLE_KEYS = amountsOf(choices.PEOPLE)
-- Six are the original's ped hunt. Then more than it ever had.
table.move({ 6, 12, 25 }, 1, 3, #PEOPLE + 1, PEOPLE)
local POLICE_KEYS = {
    [0] = "race.amount.none", [choices.POLICE.FEW] = "race.amount.few", [choices.POLICE.SOME] = "race.amount.some", [choices.POLICE.LOTS] = "race.amount.lots",
}
local POLICE = { false, 0, 1, 2, 3, 5, 8, 15, 30 }  -- from five on more than the original had
local SKILLS, SKILL_KEYS = choices.SKILLS, choices.SKILL_KEYS

local shown_player = 1

local function physicsText(race)
    return langText(race.has_n64_jumps and "race.physics.n64_jumps" or "race.physics.rate", { n = race.steps_per_second })
end

local function computerRidersText(race)
    return race.computer_riders == 0 and langText("race.computer_riders.none") or tostring(race.computer_riders)
end

local function skillText(race)
    local key = SKILL_KEYS[race.computer_skill]
    return key and langText(key) or race.computer_skill .. " %"
end

-- How many of something there are for each kilometre: "Few", or a number if it has no name.
local function amountText(per_km, keys, is_original)
    local text = keys[per_km] and langText(keys[per_km]) or langText("race.amount.per_km", { n = string.format("%g", per_km) })
    return is_original and langText("race.amount.original", { amount = text }) or text
end

local function policeText(race)
    local riders = race.police_riders
    local text = POLICE_KEYS[riders] and langText(POLICE_KEYS[riders]) or langText("race.police.number", { n = riders })
    return race.is_police_automatic and langText("race.amount.original", { amount = text }) or text
end

local function aggressionRow(race)
    local kinds = setup.aggressions()
    local now = 0
    for i, kind in ipairs(kinds) do
        now = math.abs(kind.factor - race.computer_aggression) < 0.001 and i or now
    end
    return {
        kind = Row.CHOICE, key = "aggression", label_key = "race.aggression", is_enabled = race.computer_riders > 0, help_key = "race.aggression.help",
        value = kinds[now] and langText(kinds[now].key) or "x " .. string.format("%g", race.computer_aggression),
        on_change = function(direction) setup.setComputerAggression(nextOf(kinds, kinds[now], direction).factor) end,
    }
end

-- --- The race itself ---

local function addRace(rows)
    local race = setup.race()
    local track = entryOf(setup.tracks(), race.track)
    local has_racers = race.mode ~= GameMode.FREE_ROAM  -- the computer's, and the police
    table.insert(rows, {
        kind = Row.CHOICE, key = "track", label_key = "race.track", value_key = track.name_key,
        help = langText(track.is_circuit and "race.track.circuit" or "race.track.help", { km = choices.kilometres(track) }),
        on_change = function(direction) setup.setTrack(nextOf(setup.tracks(), track, direction, function(other) return other.id == track.id end).id) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "mode", label_key = "race.mode", value_key = MODES[race.mode],
        help_key = MODE_HELP[race.mode] or track.is_circuit and "race.mode.help" or "race.mode.no_laps",
        on_change = function(direction) setup.setMode(nextOf(track.is_circuit and choices.CIRCUIT_MODES or choices.ROAD_MODES, race.mode, direction)) end,
    })
    local level = levelText(race.level)
    table.insert(rows, {
        kind = Row.CHOICE, key = "level", label_key = "race.level", help_key = "race.level.help",
        value = race.is_level_automatic and langText("race.level.automatic", { level = level }) or level,
        on_change = function(direction)
            local chosen = nextOf(race.mode == GameMode.COP and POLICE_LEVELS or LEVELS, not race.is_level_automatic and race.level, direction)
            setup.setLevel(chosen or nil)
            if chosen then
                setup.giveBikes(chosen)
            end
        end,
    })
    local function isChosen(choice)
        return choice.steps_per_second == race.steps_per_second and choice.has_n64_jumps == race.has_n64_jumps
    end
    table.insert(rows, {
        kind = Row.CHOICE, key = "physics", label_key = "race.physics", value = physicsText(race),
        help = langText(race.has_n64_jumps and "race.physics.n64_jumps.help" or "race.physics.help", { n = race.steps_per_second }),
        on_change = function(direction)
            local choice = nextOf(setup.physicsChoices(), nil, direction, isChosen)
            setup.setPhysics(choice.steps_per_second, choice.has_n64_jumps)
        end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "handling", label_key = "race.handling", value_key = HANDLINGS[race.handling], help_key = "race.handling.help",
        on_change = function() setup.setHandling(race.handling == Handling.QUICK and Handling.ORIGINAL or Handling.QUICK) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "computer_riders", label_key = "race.computer_riders", value = computerRidersText(race), help_key = "race.computer_riders.help", is_enabled = has_racers,
        on_change = function(direction) setup.setComputerRiders(nextOf(COMPUTER_RIDERS, race.computer_riders, direction)) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "skill", label_key = "race.skill", value = skillText(race), is_enabled = race.computer_riders > 0, help_key = "race.skill.help",
        on_change = function(direction) setup.setComputerSkill(nextOf(SKILLS, race.computer_skill, direction)) end,
    })
    table.insert(rows, aggressionRow(race))
    table.insert(rows, {
        kind = Row.CHOICE, key = "traffic", label_key = "race.traffic", help_key = "race.traffic.help",
        value = amountText(race.vehicles_per_km, VEHICLE_KEYS, race.is_traffic_automatic),
        on_change = function(direction) setup.setVehicles(nextOf(VEHICLES, not race.is_traffic_automatic and race.vehicles_per_km, direction) or nil) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "people", label_key = "race.people", help_key = "race.people.help",
        value = amountText(race.people_per_km, PEOPLE_KEYS, race.is_people_automatic),
        on_change = function(direction) setup.setPeople(nextOf(PEOPLE, not race.is_people_automatic and race.people_per_km, direction) or nil) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "police", label_key = "race.police", help_key = "race.police.help", value = policeText(race), is_enabled = has_racers,
        on_change = function(direction) setup.setPolice(nextOf(POLICE, not race.is_police_automatic and race.police_riders, direction) or nil) end,
    })
    weather.addRows(rows)
end

-- --- The players at this PC ---

local function addPlayers(rows)
    local count = setup.playerCount()
    shown_player = math.min(shown_player, count)
    if not online.isOnline() then  -- the host has been told how many we are
        table.insert(rows, {
            kind = Row.CHOICE, key = "players", label_key = "race.players", value = count, help_key = "race.players.help",
            on_change = function(direction) setup.setPlayerCount((count - 1 + direction) % setup.mostPlayers() + 1) end,
        })
    end
    if count > 1 then
        table.insert(rows, {
            kind = Row.CHOICE, key = "screen", label_key = "race.screen", help_key = "race.screen.help",
            value_key = setup.hasOwnWindows() and "race.screen.windows" or "race.screen.split",
            on_change = function() setup.setOwnWindows(not setup.hasOwnWindows()) end,
        })
        table.insert(rows, {
            kind = Row.CHOICE, key = "player_shown", label_key = "race.player_shown", value = langText("race.player", { n = shown_player }),
            help_key = "race.player_shown.help", on_change = function(direction) shown_player = (shown_player - 1 + direction) % count + 1 end,
        })
    end

    local player = setup.player(shown_player)
    table.insert(rows, {
        kind = Row.CHOICE, key = "device", label_key = "race.device", value = player.device,
        help = player.rides_with == "" and langText("race.device.none") or langText("race.device.help", { devices = player.rides_with }),
        on_change = function(direction) setup.changeDevice(shown_player, direction) end,
    })
end

-- --- The page ---

menu.add("base:race", {
    look = Look.GAME,
    background = "base:sprite_thrash_backdrop",
    title_key = "race.title",
    size = 11,
    rows = function()
        local rows = {}
        addRace(rows)
        addPlayers(rows)
        if not online.isOnline() then
            table.insert(rows, { kind = Row.ACTION, key = "start", label_key = "race.start", help_key = "race.start.help", on_use = setup.start })
        end
        return rows
    end,
})
