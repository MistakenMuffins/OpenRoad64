-- An online game before its races: the host waits for the others, who look for his game, then see what he chooses; and all pick
-- their bikes. Also what the players see of each other, and the line in which one types while riding.

local choices = require("menus/choices")
local original = require("menus/original")
local players_box = require("menus/players_box")
local thrash = require("menus/thrash")
local wrap = require("menus/wrap")

local LONGEST_LINE = 200  -- in letters
local VALUE_LEFT = 84
local CHAT_WIDTH, CHAT_LOOK = 165, { size = 6 }
local WATCH_WIDTH, WATCH_SIZE = 130, 8  -- of the page of whoever has joined
-- For whoever has no keyboard at hand.
local PHRASES = { "race.phrase.hello", "race.phrase.ready", "race.phrase.wait", "race.phrase.again", "race.phrase.well_done", "race.phrase.bye" }

local typed = ""
local to_remove = nil  -- LobbyPlayer's number

-- Which of the players at this PC writes. Only the menu of a race knows; on the pages before it, it is the first.
local function writer()
    return race.isRunning() and game.player() or 1
end

-- Whether it was sent.
local function say(text)
    if online.say(text, writer()) then
        return true
    end
    menu.showMessage(langText(online.isConnected() and "race.say.too_fast" or "online.silent_host"))
    return false
end

local function sayRow(on_sent)
    return {
        kind = Row.TEXT, key = "say", label_key = "race.say", text = typed, max_length = LONGEST_LINE, help_key = "race.say.help",
        on_text = function(text) typed = text end,
        on_use = function()
            if typed:match("%S") and say(typed) then
                typed = ""
                if on_sent then
                    on_sent()
                end
            end
        end,
    }
end

local function phrasesRow()
    return { kind = Row.ACTION, key = "phrases", label_key = "race.phrases", help_key = "race.phrases.help", on_use = function() menu.open("base:phrases") end }
end

local function riderText(player)
    local bike = player.bike_key and langText(player.bike_key) or player.bike
    if not player.rider then
        return bike
    end
    local race = online.race()  -- this page is also there during a race, where setup isn't
    return bike .. ", " .. choices.riderText(player.rider, race and race.mode)
end

local function stateText(player)
    if player.is_away then
        return langText("race.lobby.away")
    end
    local text = player.is_host and langText("race.lobby.is_host") or player.is_ready and langText("race.lobby.is_ready") or ""
    if not player.is_host then
        text = text .. (text == "" and "" or "   ") .. langText("race.lobby.ping", { n = player.ping })
    end
    return text
end

-- The host can select the others, to remove them.
local function addPlayers(rows)
    local players = online.players()
    table.insert(rows, { kind = Row.HEADING, key = "players", label = langText("race.lobby.players", { n = #players }) })
    for _, player in ipairs(players) do
        local can_remove = online.isHost() and not player.is_own
        table.insert(rows, {
            kind = can_remove and Row.ACTION or Row.INFO, key = "player_" .. player.number, label = player.name, value = riderText(player), right = stateText(player),
            color = player.is_own and Color.CREAM or nil, help = can_remove and langText("race.lobby.remove.help", { name = player.name }) or nil,
            on_use = function()
                to_remove = player.number
                menu.open("base:remove")
            end,
        })
    end
end

-- The newest first, so that it is in sight. Long ones take several rows.
local broken_lines = {}
local function addChat(rows)
    local chat = online.chat()
    if #chat == 0 then
        return
    end
    table.insert(rows, { kind = Row.HEADING, key = "chat", label_key = "race.lobby.chat" })
    local still_there = {}
    for i = #chat, 1, -1 do
        local line = chat[i]
        local parts = broken_lines[line.number] or wrap(line.text, CHAT_WIDTH, CHAT_LOOK)
        still_there[line.number] = parts
        for number, part in ipairs(parts) do
            table.insert(rows, { kind = Row.INFO, key = "chat_" .. line.number .. "_" .. number, label = number == 1 and line.name or "", value = part })
        end
    end
    broken_lines = still_there
end

local function chatRow()
    return { kind = Row.ACTION, key = "talk", label_key = "race.lobby.chat", help_key = "race.talk.help", on_use = function() menu.open("base:talk") end }
end

local function exitRow()
    local is_host = online.isHost()
    return {
        kind = Row.ACTION, key = "leave", on_use = online.leave,
        label_key = is_host and "race.stop_hosting" or "multiplayer.exit", help_key = is_host and "race.stop_hosting.help" or "race.leave.help",
    }
end

-- Escape only goes to the row that leaves the online game at first, so that nobody does by accident.
local function goToExit()
    if menu.selected() ~= "leave" then
        menu.select("leave")
    else
        online.leave()
    end
end

-- --- The host waits for the others ---

menu.add("base:hosting", {
    look = Look.GAME,
    background = "base:sprite_multiplayer_backdrop",
    title_key = "multiplayer.waiting",
    value_left = VALUE_LEFT, size = 10,
    status = function() return online.status() end,
    rows = function()
        local rows = {
            {
                kind = Row.ACTION, key = "start", label_key = "multiplayer.start_now", help_key = "multiplayer.start_now.help", is_enabled = online.isConnected(),
                on_use = function()
                    thrash.prepare()
                    menu.open("base:online_race")
                end,
            },
        }
        if online.isConnected() then
            table.insert(rows, chatRow())
        end
        table.insert(rows, exitRow())
        if online.isConnected() then
            addPlayers(rows)
        end
        return rows
    end,
    on_back = goToExit,
})

-- --- Finding a game ---

local function join(address)
    local problem = online.join(address)
    if problem then
        menu.showMessage(problem)
    end
    if online.isOnline() then
        menu.open("base:watch")
    end
end

local function gameRow(game)
    local track = choices.entryOf(setup.tracks(), game.track)
    local name = game.name == "" and langText("online.nameless") or game.name
    return {
        kind = Row.ACTION, key = "game_" .. game.address, is_enabled = not game.is_other_version,
        label = game.is_other_version and game.address or name,
        value = game.is_other_version and langText("multiplayer.game.other_version") or track and langText(track.name_key) or "",
        right = not game.is_other_version and langText(game.is_race_on and "multiplayer.game.racing" or "multiplayer.game.players", { n = game.players }) or nil,
        help_key = game.is_race_on and "multiplayer.game.racing.help" or "multiplayer.game.help",
        on_use = function() join(game.address) end,
    }
end

menu.add("base:join", {
    look = Look.GAME,
    background = "base:sprite_multiplayer_backdrop",
    title_key = "multiplayer.looking",
    value_left = VALUE_LEFT, size = 10,
    rows = function()
        local rows = {}
        local games = online.games()
        for _, game in ipairs(games) do
            table.insert(rows, gameRow(game))
        end
        if #games == 0 then
            table.insert(rows, { kind = Row.INFO, key = "none", label_key = "multiplayer.nobody_yet" })
        end
        table.insert(rows, { kind = Row.ACTION, key = "refresh", label_key = "multiplayer.refresh", help_key = "multiplayer.refresh.help", on_use = online.searchAgain })
        table.insert(rows, {
            kind = Row.TEXT, key = "address", label_key = "race.address", text = online.address(), max_length = 24, gap = 6,
            note_key = "race.paste", help_key = "race.address.help", on_text = online.setAddress, on_use = function() join(online.address()) end,
        })
        table.insert(rows, { kind = Row.ACTION, key = "join", label_key = "multiplayer.join_address", help_key = "race.join.help", on_use = function() join(online.address()) end })
        return rows
    end,
})

-- --- Whoever has joined sees what the host chooses ---

menu.add("base:watch", {
    look = Look.GAME,
    background = "base:sprite_thrash_backdrop",
    title_key = "thrash.title",
    top = 62, bottom = 170, width = WATCH_WIDTH, value_left = 60, size = WATCH_SIZE,
    draw = function(view)
        local race = online.race()
        if race then
            thrash.drawTrack(view, race)
        end
        players_box(view)
    end,
    rows = function()
        local rows = {}
        local missing = online.missingMods()
        if #missing > 0 then
            table.insert(rows, { kind = Row.INFO, key = "question", label_key = "race.get_mods.question" })
            for number, mod in ipairs(missing) do
                for part, text in ipairs(wrap(mod, WATCH_WIDTH, { size = WATCH_SIZE, font = Font.GAME })) do
                    table.insert(rows, { kind = Row.INFO, key = "mod_" .. number .. "_" .. part, label = text })
                end
            end
            table.insert(rows, {
                kind = Row.ACTION, key = "get_mods", label = langText("race.get_mods", { size = online.missingSize() }), help_key = "race.get_mods.help",
                on_use = online.getMods,
            })
        end
        local race = online.race()
        if race then
            thrash.addRaceInfo(rows, race)
            table.insert(rows, chatRow())
        elseif #missing == 0 then
            table.insert(rows, { kind = Row.INFO, key = "status", label = online.status() })
        end
        table.insert(rows, exitRow())
        for _, row in ipairs(rows) do
            row.help_key = row.key == "get_mods" and row.help_key or nil  -- the track's name and the players are there
        end
        return rows
    end,
    on_back = goToExit,
})

-- --- Everybody picks a bike ---

local function getReady()
    online.setReady(true)
    menu.open("base:waiting")
end

-- The program opens it for all once the host has decided on a race, and closes it again with the one below.
menu.add("base:pick", {
    look = Look.GAME,
    background = "base:sprite_thrash_backdrop",
    title_key = "thrash.bikes",
    top = 134, bottom = 166, size = 8,
    confirm_key = "race.ready",
    on_shoulder = thrash.changeWeapon,
    draw = function(view)
        thrash.drawShownBike(view)
        players_box(view)
    end,
    rows = function()
        local rows = thrash.bikeRows(getReady)
        table.insert(rows, { kind = Row.ACTION, key = "ready", label_key = "race.ready", on_use = getReady })
        if online.isHost() then
            table.insert(rows, { kind = Row.ACTION, key = "back", label_key = "race.other_race", on_use = online.stopPicking })
        else
            table.insert(rows, exitRow())
        end
        return rows
    end,
    on_back = function()
        if online.isHost() then
            online.stopPicking()
        else
            goToExit()
        end
    end,
})

-- In place of the page that covers the loading of a race alone.
menu.add("base:waiting", {
    look = Look.GAME,
    background = "base:sprite_multiplayer_backdrop",
    title = function()
        local race = online.race()
        return langText(race and race.mode == GameMode.FREE_ROAM and "thrash.free_roam.go" or "thrash.go")
    end,
    top = 150, bottom = 200, size = original.SMALL,
    has_confirm = false, back_key = "race.ready.change",
    draw = function(view)
        local TOP, LINE, MOST = 74, 13, 4
        local waited_for = {}
        for _, player in ipairs(online.players()) do
            if not player.is_ready and not player.is_away then
                table.insert(waited_for, player.name)
            end
        end
        local shown = #waited_for > MOST and MOST - 1 or #waited_for
        original.box(view, 45, TOP - 4, 230, 14 + LINE * math.min(#waited_for, MOST))
        original.text(view, langText("race.waiting_for_players"), 160, TOP - 1, { width = 222, is_centered = true })
        for i = 1, shown do
            original.text(view, waited_for[i], 160, TOP + 1 + i * LINE, { size = 8, width = 222, color = original.GREEN, is_centered = true })
        end
        if shown < #waited_for then
            original.text(view, langText("multiplayer.more_players", { n = #waited_for - shown }), 160, TOP + 1 + MOST * LINE, { size = 8, width = 222, is_centered = true })
        end
    end,
    rows = function()
        return { online.isHost() and { kind = Row.ACTION, key = "start", label_key = "race.start_anyway", help_key = "race.start_anyway.help", on_use = setup.start } }
    end,
    on_back = function()
        online.setReady(false)
        menu.close()
    end,
})

menu.add("base:phrases", {
    title_key = "race.phrases",
    rows = function()
        local rows = {}
        for _, phrase in ipairs(PHRASES) do
            table.insert(rows, {
                kind = Row.ACTION, label_key = phrase,
                on_use = function()
                    if say(langText(phrase)) then
                        menu.close()
                    end
                end,
            })
        end
        return rows
    end,
})

-- Everybody at that PC, as they share a connection.
local function removedNames()
    local players = online.players()
    local pc
    for _, player in ipairs(players) do
        pc = player.number == to_remove and player.pc or pc
    end
    local names = {}
    for _, player in ipairs(players) do
        if player.pc == pc then
            table.insert(names, player.name)
        end
    end
    return names
end

menu.add("base:remove", {
    title_key = "race.lobby.remove",
    width = 220,
    rows = function()
        local names = removedNames()
        local help = #names == 0 and langText("race.lobby.remove.gone")
            or langText(#names > 1 and "race.lobby.remove.several" or "race.lobby.remove.one", { names = table.concat(names, ", ") })
        return {
            { kind = Row.ACTION, label_key = "race.lobby.remove.no", help = help, on_use = menu.close },
            { kind = Row.ACTION, label_key = "race.lobby.remove.yes", help = help, is_enabled = #names > 0,
              on_use = function()
                  online.kick(to_remove)
                  menu.close()
              end },
        }
    end,
})

-- --- During a race ---

menu.add("base:talk", {
    look = Look.PAGE,
    title_key = "race.talk",
    value_left = VALUE_LEFT,
    rows = function()
        local rows = { sayRow(), phrasesRow(), { kind = Row.ACTION, key = "back", label_key = "race.talk.back", on_use = menu.close } }
        addPlayers(rows)
        addChat(rows)
        return rows
    end,
})

menu.addRow("base:pause", function()
    return online.isOnline() and { kind = Row.ACTION, key = "talk", label_key = "race.talk", help_key = "race.talk.help", on_use = function() menu.open("base:talk") end }
end)

-- The game opens this one when somebody presses T. He rides on meanwhile.
menu.add("base:say", {
    look = Look.BOTTOM,
    width = 300,
    value_left = 45,
    rows = function() return { sayRow(menu.close) } end,
    on_back = function()
        typed = ""
        menu.close()
    end,
})
