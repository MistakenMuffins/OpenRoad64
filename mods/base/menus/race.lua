-- The page before a race: which track, how many laps, who rides what with which controls. Also where one hosts or joins a
-- race; then the lobby opens over it (online.lua). setup.* has what is chosen, online.* the game with others.

local HERE, HOST, JOIN = "race.play.here", "race.play.host", "race.play.join"
local PLAY = { HERE, HOST, JOIN }
local PLAY_HELP = { [HERE] = "race.play.here.help", [HOST] = "race.play.host.help", [JOIN] = "race.play.join.help" }

local MODES = {
    [GameMode.THRASH] = "race.mode.thrash",
    [GameMode.ONE_LAP] = "race.mode.one_lap",
    [GameMode.THREE_LAPS] = "race.mode.three_laps",
    [GameMode.SEVEN_LAPS] = "race.mode.seven_laps",
}
local LAP_MODES = { GameMode.ONE_LAP, GameMode.THREE_LAPS, GameMode.SEVEN_LAPS }

-- false is automatic.
local LEVELS = { false, RaceLevel.LEVEL_1, RaceLevel.LEVEL_2, RaceLevel.LEVEL_3, RaceLevel.LEVEL_4, RaceLevel.LEVEL_5, RaceLevel.SCOOTER, RaceLevel.INSANITY }

local HANDLINGS = { [Handling.ORIGINAL] = "race.handling.original", [Handling.QUICK] = "race.handling.quick" }

-- The original's few, some and lots are 4, 7 and 10. More was too much for it.
local COMPUTER_RIDERS = { 0, 1, 2, 4, 7, 10, 13, 20, 30, 50, 75, 100, 150, 200 }
-- Vehicles for each kilometre. False is as many as the original has in such a race.
local VEHICLES = { false, 0, 1.5, 5, 9 }
local VEHICLE_KEYS = { [0] = "race.amount.none", [1.5] = "race.amount.few", [5] = "race.amount.some", [9] = "race.amount.lots" }
local SKILLS = { 0, 25, 50, 75, 100 }
local SKILL_KEYS = { [0] = "race.skill.easiest", [25] = "race.skill.easy", [50] = "race.skill.average", [75] = "race.skill.tougher", [100] = "race.skill.toughest" }
local MEN = 10  -- the first riders; as many women follow

local play = HERE
local shown_player = 1
local port_text = nil  -- as it is typed

-- The entry beside `now` in the list, round from one end to the other. The first one if `now` isn't in it.
local function nextOf(list, now, direction, isSame)
    for i, entry in ipairs(list) do
        if entry == now or (isSame and isSame(entry)) then
            return list[(i - 1 + direction) % #list + 1]
        end
    end
    return list[1]
end

local function entryOf(list, id)
    for _, entry in ipairs(list) do
        if entry.id == id then
            return entry
        end
    end
end

local function levelText(level)
    if level == RaceLevel.SCOOTER then
        return langText("race.level.scooter")
    elseif level == RaceLevel.INSANITY then
        return langText("race.level.insanity")
    end
    return langText("race.level.number", { n = level:match("%d+$") or level })
end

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

local function whereWePlay()
    if online.isOnline() then
        play = online.isHost() and HOST or JOIN
    end
    return play
end

-- --- The race itself ---

-- What the host chose, for whoever has joined him.
local function addHostsRace(rows)
    local race = online.race()
    local track = race and entryOf(setup.tracks(), race.track)
    if not track then
        return
    end
    local function show(key, label_key, value)
        table.insert(rows, { kind = Row.CHOICE, key = key, label_key = label_key, value = value, is_enabled = false, help_key = "race.host_decides" })
    end
    show("track", "race.track", langText(track.name_key))
    show("mode", "race.mode", langText(MODES[race.mode] or MODES[GameMode.THRASH]))
    show("level", "race.level", levelText(race.level))
    show("physics", "race.physics", physicsText(race))
    show("handling", "race.handling", langText(HANDLINGS[race.handling]))
    show("computer_riders", "race.computer_riders", computerRidersText(race))
    if race.computer_riders > 0 then
        show("skill", "race.skill", skillText(race))
    end
    show("traffic", "race.traffic", amountText(race.vehicles_per_km, VEHICLE_KEYS))
end

local function addRace(rows)
    local race = setup.race()
    local track = entryOf(setup.tracks(), race.track)
    table.insert(rows, {
        kind = Row.CHOICE, key = "track", label_key = "race.track", value_key = track.name_key,
        help = langText(track.is_circuit and "race.track.circuit" or "race.track.help", { km = string.format("%.1f", track.metres / 1000) }),
        on_change = function(direction) setup.setTrack(nextOf(setup.tracks(), track, direction, function(other) return other.id == track.id end).id) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "mode", label_key = "race.mode", value_key = MODES[race.mode], is_enabled = track.is_circuit,
        help_key = track.is_circuit and "race.mode.help" or "race.mode.no_laps",
        on_change = function(direction) setup.setMode(nextOf(LAP_MODES, race.mode, direction)) end,
    })
    local level = levelText(race.level)
    table.insert(rows, {
        kind = Row.CHOICE, key = "level", label_key = "race.level", help_key = "race.level.help",
        value = race.is_level_automatic and langText("race.level.automatic", { level = level }) or level,
        on_change = function(direction) setup.setLevel(nextOf(LEVELS, not race.is_level_automatic and race.level, direction) or nil) end,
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
        kind = Row.CHOICE, key = "computer_riders", label_key = "race.computer_riders", value = computerRidersText(race), help_key = "race.computer_riders.help",
        on_change = function(direction) setup.setComputerRiders(nextOf(COMPUTER_RIDERS, race.computer_riders, direction)) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "skill", label_key = "race.skill", value = skillText(race), is_enabled = race.computer_riders > 0, help_key = "race.skill.help",
        on_change = function(direction) setup.setComputerSkill(nextOf(SKILLS, race.computer_skill, direction)) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "traffic", label_key = "race.traffic", help_key = "race.traffic.help",
        value = amountText(race.vehicles_per_km, VEHICLE_KEYS, race.is_traffic_automatic),
        on_change = function(direction) setup.setVehicles(nextOf(VEHICLES, not race.is_traffic_automatic and race.vehicles_per_km, direction) or nil) end,
    })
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
    if whereWePlay() ~= HERE and not online.isOnline() then
        table.insert(rows, {
            kind = Row.TEXT, key = "name", label_key = "race.name", text = player.name, max_length = 24, note_key = "race.paste", help_key = "race.name.help",
            value = player.name == "" and langText("online.nameless") or player.name, on_text = function(text) setup.setName(shown_player, text) end,
        })
    end
    local bike = entryOf(setup.bikes(), player.bike)
    table.insert(rows, {
        kind = Row.CHOICE, key = "bike", label_key = "race.bike", value_key = bike.name_key, help_key = bike.is_cruiser and "race.bike.cruiser" or "race.bike.sport",
        on_change = function(direction)
            setup.setBike(shown_player, nextOf(setup.bikes(), bike, direction, function(other) return other.id == bike.id end).id)
        end,
    })
    local is_woman = player.rider > MEN
    table.insert(rows, {
        kind = Row.CHOICE, key = "rider", label_key = "race.rider", help_key = "race.rider.help",
        value = langText(is_woman and "race.rider.woman" or "race.rider.man", { n = (player.rider - 1) % MEN + 1 }),
        on_change = function(direction) setup.setRider(shown_player, (player.rider - 1 + direction) % setup.riderCount() + 1) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "device", label_key = "race.device", value = player.device,
        help = player.rides_with == "" and langText("race.device.none") or langText("race.device.help", { devices = player.rides_with }),
        on_change = function(direction) setup.changeDevice(shown_player, direction) end,
    })
end

-- --- Online ---

-- Opens or joins the game; the message says why if that can't be.
local function goOnline()
    local problem = play == HOST and online.host() or play == JOIN and online.join()
    if problem then
        menu.showMessage(problem)
    end
    if online.isOnline() then
        menu.select(play == HOST and "track" or "bike")  -- for when he comes back here
        menu.open("base:lobby")
    end
end

local function addWayOnline(rows)
    if play == HOST then
        table.insert(rows, {
            kind = Row.TEXT, key = "port", label_key = "race.port", text = port_text or tostring(online.port()), max_length = 5,
            note_key = "race.paste", help_key = "race.port.help",
            on_text = function(text)
                port_text = text:gsub("%D", "")
                online.setPort(math.max(1, math.min(tonumber(port_text) or 1, 65535)))
            end,
        })
        local to_network = online.isOpenToNetwork()
        table.insert(rows, {
            kind = Row.CHOICE, key = "open_to", label_key = "race.open_to",
            value_key = to_network and "race.open_to.network" or "race.open_to.this_pc", help_key = to_network and "race.open_to.network.help" or "race.open_to.this_pc.help",
            on_change = function() online.setOpenToNetwork(not to_network) end,
        })
        table.insert(rows, { kind = Row.ACTION, key = "host", label_key = "race.host", help_key = "race.host.help", on_use = goOnline })
    else
        table.insert(rows, {
            kind = Row.TEXT, key = "address", label_key = "race.address", text = online.address(), max_length = 24, note_key = "race.paste",
            help_key = "race.address.help", on_text = online.setAddress,
        })
        table.insert(rows, { kind = Row.ACTION, key = "join", label_key = "race.join", help_key = "race.join.help", on_use = goOnline })
    end
end

-- --- The page ---

menu.add("base:race", {
    look = Look.PAGE,
    title_key = "race.title",
    status = function() return online.status() end,

    rows = function()
        local where = whereWePlay()
        local rows = {}
        if online.isOnline() then
            table.insert(rows, { kind = Row.CHOICE, key = "play", label_key = "race.play", value_key = where, help_key = "race.play.online", is_enabled = false })
        else
            table.insert(rows, {
                kind = Row.CHOICE, key = "play", label_key = "race.play", value_key = where, help_key = PLAY_HELP[where],
                on_change = function(direction) play = nextOf(PLAY, play, direction) end,
            })
        end
        if where == JOIN then
            addHostsRace(rows)
        else
            addRace(rows)
        end
        addPlayers(rows)
        if where == HERE then
            table.insert(rows, { kind = Row.ACTION, key = "start", label_key = "race.start", help_key = "race.start.help", on_use = setup.start })
        elseif online.isOnline() then
            table.insert(rows, { kind = Row.ACTION, key = "lobby", label_key = "race.to_lobby", help_key = "race.to_lobby.help",
                                 on_use = function() menu.open("base:lobby") end })
        else
            addWayOnline(rows)
        end
        return rows
    end,

    -- The online game goes on until somebody leaves it in the lobby.
    on_back = function()
        if online.isOnline() then
            menu.open("base:lobby")
        else
            menu.close()
        end
    end,
})
