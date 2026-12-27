-- What the players of an online game see of each other: the lobby, where they wait for the race; the same during a race;
-- and the line in which one types while riding.

local choices = require("menus/choices")
local wrap = require("menus/wrap")

local LONGEST_LINE = 200  -- in letters
local VALUE_LEFT = 84
local CHAT_WIDTH, CHAT_LOOK = 165, { size = 6 }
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

local function areWeReady()
    for _, player in ipairs(online.players()) do
        if player.is_own then
            return player.is_ready
        end
    end
    return false
end

local function namesNotReady()
    local names = {}
    for _, player in ipairs(online.players()) do
        if not player.is_ready and not player.is_host then
            table.insert(names, player.name)
        end
    end
    return table.concat(names, ", ")
end

local function leaveOnline()
    online.leave()
    menu.close()
    menu.select("play")
end

-- --- The lobby ---

menu.add("base:lobby", {
    look = Look.GAME,
    background = "base:sprite_multiplayer_backdrop",
    title_key = "race.lobby.title",
    value_left = VALUE_LEFT, size = 10,
    status = function() return online.isRaceOn() and not online.isHost() and langText("race.lobby.race_on") or online.status() end,

    rows = function()
        local rows = {}
        local missing = online.missingMods()
        if #missing > 0 then
            table.insert(rows, {
                kind = Row.ACTION, key = "get_mods", label_key = "race.get_mods", help = langText("race.get_mods.help", { mods = table.concat(missing, ", ") }),
                on_use = online.getMods,
            })
        end
        local is_connected, is_host = online.isConnected(), online.isHost()
        if is_connected and is_host then
            local not_ready = namesNotReady()
            table.insert(rows, {
                kind = Row.ACTION, key = "start", label_key = "race.start", on_use = setup.start,
                help = not_ready == "" and langText("race.start_online.help") or langText("race.start_online.not_ready", { names = not_ready }),
            })
        elseif is_connected then
            local is_ready = areWeReady()
            local function change() online.setReady(not is_ready) end
            table.insert(rows, {
                kind = Row.CHOICE, key = "ready", label_key = "race.ready", help_key = "race.ready.help",
                value_key = is_ready and "race.ready.yes" or "race.ready.no", on_change = change,
            })
        end
        if is_connected then
            table.insert(rows, { kind = Row.ACTION, key = "choose", label_key = is_host and "race.choose.host" or "race.choose", help_key = "race.choose.help",
                                 on_use = function() menu.open("base:race") end })
            table.insert(rows, sayRow())
            table.insert(rows, phrasesRow())
        end
        table.insert(rows, {
            kind = Row.ACTION, key = "leave", on_use = leaveOnline,
            label_key = is_host and "race.stop_hosting" or "race.leave", help_key = is_host and "race.stop_hosting.help" or "race.leave.help",
        })
        if is_connected then
            addPlayers(rows)
            addChat(rows)
        end
        return rows
    end,

    -- It first only goes to the row that leaves, so that nobody does by accident.
    on_back = function()
        if menu.selected() ~= "leave" then
            menu.select("leave")
        else
            leaveOnline()
        end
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
end, { after = "race.pause.camera" })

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
