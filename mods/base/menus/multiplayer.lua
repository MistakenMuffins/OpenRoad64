-- Playing with others: at this PC, or online as the host or in somebody else's game. Then comes the kind of race, and the
-- track (thrash.lua). What happens online before that is in online.lua.

local thrash = require("menus/thrash")
local players_box = require("menus/players_box")

local is_online_wanted = false

local function goOnline(connect, page)
    local problem = connect()
    if problem then
        menu.showMessage(problem)
    end
    if online.isOnline() then
        menu.open(page)
    end
end

menu.add("base:multiplayer", {
    look = Look.GAME,
    background = "base:sprite_multiplayer_backdrop",
    title_key = "main.multiplayer",
    top = 50, bottom = 172, size = 14,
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
            table.insert(rows, { kind = Row.ACTION, key = "host", label_key = "multiplayer.host", help_key = "multiplayer.host.help", gap = 4,
                                 on_use = function() goOnline(online.host, "base:hosting") end })
            table.insert(rows, { kind = Row.ACTION, key = "join", label_key = "multiplayer.join", help_key = "multiplayer.join.help", on_use = function() menu.open("base:join") end })
        else
            thrash.addTypeRows(rows)
            table.insert(rows, {
                kind = Row.ACTION, key = "go_on", label_key = "multiplayer.go_on", gap = 4,
                on_use = function()
                    thrash.prepare()
                    menu.open("base:thrash")
                end,
            })
        end
        return rows
    end,
})

-- The host's, once he goes on from the page where he waits for the others.
menu.add("base:online_race", {
    look = Look.GAME,
    background = "base:sprite_multiplayer_backdrop",
    title_key = "main.multiplayer",
    top = 50, bottom = 165, size = 14,
    draw = function(view) players_box(view, 128) end,  -- above the help
    rows = function()
        local rows = {}
        thrash.addTypeRows(rows)
        table.insert(rows, { kind = Row.ACTION, key = "go_on", label_key = "multiplayer.go_on", gap = 4, on_use = function() menu.open("base:thrash") end })
        return rows
    end,
})
