-- Who rides with whom and what: at this PC or online, hosting or joining, and the kind of race. Then come the track
-- (thrash.lua) or, online, the lobby (online.lua).

local choices = require("menus/choices")
local thrash = require("menus/thrash")

local LONGEST_NAME = 24

local is_online_wanted = false
local is_host = true
local port_text = nil  -- as it is typed

-- Opens or joins the game; the message says why if that can't be.
local function goOnline()
    local problem
    if is_host then
        problem = online.host()
    else
        problem = online.join()
    end
    if problem then
        menu.showMessage(problem)
    end
    if online.isOnline() then
        menu.open("base:lobby")
    end
end

local function goOn()
    if is_online_wanted then
        if is_host then
            thrash.prepare()
        end
        goOnline()
    else
        thrash.prepare()
        menu.open("base:thrash")
    end
end

local function addOnlineRows(rows)
    table.insert(rows, {
        kind = Row.CHOICE, key = "online", label_key = "multiplayer.online", value_key = is_host and "multiplayer.host" or "multiplayer.join",
        help_key = is_host and "race.play.host.help" or "race.play.join.help", on_change = function() is_host = not is_host end,
    })
    local name = setup.player(1).name
    table.insert(rows, {
        kind = Row.TEXT, key = "name", label_key = "race.name", text = name, max_length = LONGEST_NAME, help_key = "race.name.help",
        value = name == "" and langText("online.nameless") or name, on_text = function(text) setup.setName(1, text) end,
    })
    if not is_host then
        table.insert(rows, {
            kind = Row.TEXT, key = "address", label_key = "race.address", text = online.address(), max_length = 24,
            help_key = "race.address.help", on_text = online.setAddress,
        })
        return
    end
    table.insert(rows, {
        kind = Row.TEXT, key = "port", label_key = "race.port", text = port_text or tostring(online.port()), max_length = 5, help_key = "race.port.help",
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
end

menu.add("base:multiplayer", {
    look = Look.GAME,
    background = "base:sprite_multiplayer_backdrop",
    title_key = "main.multiplayer",
    top = 50, bottom = 172,
    rows = function()
        local count = setup.playerCount()
        local rows = {
            {
                kind = Row.CHOICE, key = "play", label_key = "race.play", value_key = is_online_wanted and "multiplayer.play.online" or "multiplayer.play.local",
                help_key = is_online_wanted and "multiplayer.play.online.help" or "race.play.here.help", on_change = function() is_online_wanted = not is_online_wanted end,
            },
            {
                kind = Row.CHOICE, key = "players", label_key = "race.players", value = count, help_key = "race.players.help",
                on_change = function(direction) setup.setPlayerCount((count - 1 + direction) % setup.mostPlayers() + 1) end,
            },
        }
        if is_online_wanted then
            addOnlineRows(rows)
        end
        if is_host or not is_online_wanted then
            thrash.addTypeRows(rows)
        end
        table.insert(rows, { kind = Row.ACTION, key = "go_on", label_key = "multiplayer.go_on", gap = 4, on_use = goOn })
        for _, row in ipairs(rows) do
            row.size = is_online_wanted and 9 or 14  -- so that all of them fit
        end
        return rows
    end,
})
