-- The Big Game: a new or a saved game, the bike shop, the gangs, the page between races and what comes after one. The rules and
-- the money are in big_game.*, their settings in mods/base/big_game; these pages only show them and say what the player wants.

local choices = require("menus/choices")
local deeds = require("menus/deeds")
local drawBike = require("menus/thrash").drawBike
local nextOf, entryOf = choices.nextOf, choices.entryOf

local BACKDROP = "base:sprite_big_game_backdrop"
local SMALL = 10
local GREY = color(0.7, 0.7, 0.7)
local MONEY = color(0.5, 1, 0.5)
local SHADE = color(0, 0, 0, 0.3)

local function money(amount)
    return langText("big_game.money", { n = string.format("%d", amount) })
end

local function levelText(number)
    return langText("race.level.number", { n = number })
end

-- --- Somebody or something talks to the player ---

-- What is said: face, a picture's ID or nil; lines, a list of texts; rows; on_back.
local talk = { lines = {}, rows = {} }

local function say(page)
    talk = page
    menu.open("base:big_game_talk")
end

local function goOnRow(on_use)
    return { kind = Row.ACTION, key = "go_on", label_key = "big_game.go_on", on_use = on_use }
end

-- The text in as many lines as it needs.
local function wrapped(text, width, look)
    local lines, line = {}, ""
    for word in text:gmatch("%S+") do
        local longer = line == "" and word or line .. " " .. word
        if line ~= "" and draw.textWidth(longer, look) > width then
            table.insert(lines, line)
            longer = word
        end
        line = longer
    end
    table.insert(lines, line)
    return lines
end

local function drawTalk(page, view)
    local left = view.width / 2 - 160
    local look = { size = 7.5, font = Font.GAME, shadow = true }
    local text_left = 50
    draw.box(left + 39, 58, 243, 94, SHADE)
    if page.face and draw.hasPictures() then
        local width, height = draw.pictureSize(page.face)
        draw.picture(page.face, left + 78 - width / 2, 105 - height / 2)
        text_left = 116
    end
    local y = 65
    for _, text in ipairs(page.lines) do
        for _, line in ipairs(wrapped(text, 276 - text_left, look)) do
            draw.text(line, left + text_left, y, look)
            y = y + 12
        end
        y = y + 2
    end
end

local function addTalk(id, pageNow)
    menu.add(id, {
        look = Look.GAME,
        background = BACKDROP,
        title_key = "main.big_game",
        top = 162, bottom = 200, size = 12,
        draw = function(view) drawTalk(pageNow(), view) end,
        rows = function() return pageNow().rows end,
        on_back = function() pageNow().on_back() end,
    })
end

addTalk("base:big_game_talk", function() return talk end)

-- With one row to go on, and going back does the same.
local function tell(face, lines, on_done)
    local function goOn()
        menu.close()
        if on_done then
            on_done()
        end
    end
    return { face = face, lines = lines, rows = { goOnRow(goOn) }, on_back = goOn }
end

-- --- A new game, or one of the saved ones ---

local function saveRow(place, saved, is_enabled, on_use)
    local row = { kind = Row.ACTION, key = "save_" .. place, size = SMALL, indent = 8, is_enabled = is_enabled, on_use = on_use }
    if saved.is_empty or saved.is_damaged then
        row.label_key = saved.is_empty and "big_game.empty" or "big_game.damaged"
    else
        row.label = langText("big_game.saved_game", { name = saved.name == "" and langText("online.nameless") or saved.name, level = saved.level, money = money(saved.money) })
    end
    return row
end

menu.add("base:big_game", {
    look = Look.GAME,
    background = BACKDROP,
    title_key = "main.big_game",
    top = 52, size = 14,
    rows = function()
        local rows = {
            {
                kind = Row.ACTION, key = "new", label_key = "big_game.new", is_enabled = big_game.settings().can_play,
                on_use = function()
                    big_game.newGame()
                    menu.open("base:big_game_name")
                end,
            },
            { kind = Row.HEADING, label_key = "big_game.load" },
        }
        for place, saved in ipairs(big_game.saves()) do
            table.insert(rows, saveRow(place, saved, not saved.is_empty and not saved.is_damaged, function()
                if big_game.load(place) then
                    menu.open("base:big_game_races")
                end
            end))
        end
        return rows
    end,
})

menu.add("base:big_game_name", {
    look = Look.GAME,
    background = BACKDROP,
    title_key = "main.big_game",
    top = 60, size = 14,
    rows = function()
        local name = big_game.player().name
        return {
            {
                kind = Row.TEXT, key = "name", label_key = "big_game.name", text = name, max_length = big_game.settings().longest_name,
                value = name == "" and langText("online.nameless") or name, on_text = big_game.setName,
            },
            { kind = Row.ACTION, key = "done", label_key = "big_game.done", on_use = function() menu.open("base:big_game_shop") end },
        }
    end,
    on_back = function()
        menu.close()
        big_game.leave()
    end,
})

-- --- The bike shop and the gangs ---

local FACES = { thrashers = "base:sprite_face_thrasher", rumblers = "base:sprite_face_rumbler" }
local REFUSALS = { thrashers = "big_game.thrashers.refuse", rumblers = "big_game.rumblers.refuse" }

-- What a gang says, by the offer's kind: whether he is new, was with them before, or is with the other gang.
local OFFERS = {
    thrashers = {
        join = { "big_game.thrashers.join", "big_game.thrashers.ask_join" },
        rejoin = { "big_game.thrashers.rejoin", "big_game.thrashers.ask_rejoin" },
        switch = { "big_game.thrashers.switch", "big_game.thrashers.ask_join" },
    },
    rumblers = {
        join = { "big_game.rumblers.join", "big_game.rumblers.ask_join" },
        rejoin = { "big_game.rumblers.rejoin", "big_game.rumblers.ask_rejoin" },
        switch = { "big_game.rumblers.switch", "big_game.rumblers.ask_join" },
    },
}
local ANSWERS = { join = "big_game.join", rejoin = "big_game.rejoin", switch = "big_game.switch" }

local function sayWelcome()
    say(tell(nil, { langText("big_game.welcome", { n = big_game.player().level }) }))
end

local function sayOffer()
    local offer = big_game.offer()
    local function answered()
        menu.close()
        if big_game.levelUp() then
            sayWelcome()
        end
    end
    local function goSolo()
        big_game.goSolo()
        answered()
    end
    local words = OFFERS[offer.gang][offer.kind]
    say({
        face = FACES[offer.gang],
        lines = {
            langText(words[1]),
            langText(words[2]),
            langText("big_game.dues", { dues = money(offer.dues), money = money(big_game.player().money) }),
        },
        rows = {
            {
                kind = Row.ACTION, key = "join", label_key = ANSWERS[offer.kind], is_enabled = offer.can_pay,
                on_use = function()
                    if big_game.join() then
                        answered()
                    end
                end,
            },
            { kind = Row.ACTION, key = "solo", label_key = "big_game.solo", on_use = goSolo },
        },
        on_back = goSolo,
    })
end

local shown_bike, shown_rider  -- nil: the first one, and who comes with the bike

local function offeredBike()
    local shop = big_game.shop()
    return entryOf(shop, shown_bike) or shop[1], shop
end

local function buy(bike, rider)
    local is_first = big_game.player().bike == nil
    if not big_game.buy(bike.id, rider) then
        return
    end
    shown_bike, shown_rider = nil, nil
    menu.close()
    if is_first then
        menu.close()  -- the name
        menu.open("base:big_game_races")
        local gang = big_game.offer().gang
        say(tell(FACES[gang], { langText(REFUSALS[gang]) }))
    else
        sayOffer()
    end
end

menu.add("base:big_game_shop", {
    look = Look.GAME,
    background = BACKDROP,
    title_key = "big_game.shop",
    top = 50, bottom = 94, size = SMALL,
    draw = function(view)
        local bike = offeredBike()
        if not bike then
            return
        end
        drawBike(view, bike.id, shown_rider or bike.rider)
        local left = view.width / 2 - 160
        draw.text(langText("big_game.you_have_money", { money = money(big_game.player().money) }), left + 40, 168, { size = 8, font = Font.GAME, shadow = true, color = MONEY })
        if not bike.can_pay then
            draw.text(langText("big_game.need_money"), left + 40, 184, { size = 8, font = Font.GAME, shadow = true, color = GREY })
        end
    end,
    rows = function()
        local bike, shop = offeredBike()
        if not bike then
            return { { kind = Row.ACTION, key = "back", label_key = "ui.back", on_use = menu.close } }
        end
        local rider = shown_rider or bike.rider
        return {
            {
                kind = Row.CHOICE, key = "bike", label_key = "race.bike", value_key = entryOf(setup.bikes(), bike.id).name_key,
                on_change = function(direction)
                    shown_bike = nextOf(shop, nil, direction, function(other) return other.id == bike.id end).id
                end,
            },
            {
                kind = Row.CHOICE, key = "rider", label_key = "race.rider", value = choices.riderText(rider),
                on_change = function(direction) shown_rider = (rider - 1 + direction) % setup.riderCount() + 1 end,
            },
            {
                kind = Row.ACTION, key = "buy", label = langText("big_game.buy", { money = money(bike.price) }), is_enabled = bike.can_pay,
                on_use = function() buy(bike, rider) end,
            },
        }
    end,
})

-- --- Between the races ---

local function drawRace(view)
    local player = big_game.player()
    local race = big_game.races()[player.race]
    local track = entryOf(setup.tracks(), race.track)
    local left = view.width / 2 - 160
    if draw.hasPictures() then
        local width, height = draw.pictureSize(track.id)
        draw.picture(track.id, left + 209 - width / 2, 118 - height / 2)
    end
    local function text(words, x, y, size, ink)
        draw.text(words, left + x, y, { size = size, font = Font.GAME, shadow = true, color = ink })
    end
    draw.box(left + 222, 61, 62, 40, SHADE)
    text(levelText(player.level), 226, 64, 8, GREY)
    text(langText("big_game.you_have"), 226, 76, 6.5, GREY)
    text(money(player.money), 229, 86, 9, MONEY)
    if race.is_qualified then
        text(langText("big_game.is_qualified"), 45, 145, 8, MONEY)
    end
    text(langText("big_game.first_prize", { money = money(race.first_prize) }), 45, 158, 8, GREY)
    draw.box(left + 40, 171, 148, 31, SHADE)
    text(race.name ~= "" and race.name or langText(track.name_key), 45, 176, 8, GREY)
    text(langText("thrash.length", { km = choices.kilometres(track) }), 45, 189, 8, GREY)
end

local function askToQuit()
    menu.open("base:big_game_quit")
end

menu.add("base:big_game_races", {
    look = Look.GAME,
    background = BACKDROP,
    title_key = "main.big_game",
    top = 46, bottom = 142, width = 118, size = 14,
    draw = drawRace,
    rows = function()
        local race, count = big_game.player().race, #big_game.races()
        return {
            {
                kind = Row.CHOICE, key = "race", label_key = "thrash.race", value = race,
                on_change = function(direction) big_game.setRace((race - 1 + direction) % count + 1) end,
            },
            { kind = Row.ACTION, key = "start", label_key = "thrash.go", on_use = big_game.start },
            { kind = Row.ACTION, key = "shop", label_key = "big_game.shop", size = SMALL, on_use = function() menu.open("base:big_game_shop") end },
            { kind = Row.ACTION, key = "save", label_key = "big_game.save", size = SMALL, on_use = function() menu.open("base:big_game_save") end },
            { kind = Row.ACTION, key = "quit", label_key = "thrash.quit", size = SMALL, on_use = askToQuit },
        }
    end,
    on_back = askToQuit,
})

-- Closes that many pages, down to the first one of the Big Game, and the game with them.
local function leaveGame(pages)
    for _ = 1, pages do
        menu.close()
    end
    big_game.leave()
end

menu.add("base:big_game_quit", {
    look = Look.GAME,
    background = BACKDROP,
    title_key = "main.big_game",
    top = 60, size = 14,
    rows = function()
        return {
            { kind = Row.HEADING, label_key = "big_game.quit" },
            { kind = Row.ACTION, key = "no", label_key = "big_game.no", on_use = menu.close },
            { kind = Row.ACTION, key = "yes", label_key = "big_game.yes", on_use = function() leaveGame(2) end },
        }
    end,
})

-- --- Saving ---

local function save(place)
    local is_saved = big_game.save(place)
    menu.close()
    say(tell(nil, { langText(is_saved and "big_game.is_saved" or "big_game.not_saved") }))
end

menu.add("base:big_game_save", {
    look = Look.GAME,
    background = BACKDROP,
    title_key = "big_game.save",
    top = 52, size = 14,
    rows = function()
        local rows = { { kind = Row.HEADING, label_key = "big_game.save_where" } }
        for place, saved in ipairs(big_game.saves()) do
            table.insert(rows, saveRow(place, saved, true, function()
                if saved.is_empty then
                    save(place)
                    return
                end
                say({
                    lines = { langText("big_game.overwrite") },
                    rows = {
                        { kind = Row.ACTION, key = "no", label_key = "big_game.no", on_use = menu.close },
                        {
                            kind = Row.ACTION, key = "yes", label_key = "big_game.yes",
                            on_use = function()
                                menu.close()
                                save(place)
                            end,
                        },
                    },
                    on_back = menu.close,
                })
            end))
        end
        return rows
    end,
})

-- --- After a race ---

local BILLS = {
    busted = { face = "base:sprite_face_cop_male", said = "big_game.busted", bill = "big_game.fine" },
    wrecked = { face = "base:sprite_face_mechanic", said = "big_game.wrecked", bill = "big_game.repair" },
}

local function sayGameOver()
    sound.play("game_over")
    say(tell(nil, { langText("big_game.game_over") }, function() leaveGame(1) end))
end

local function billPage(result)
    local bill = BILLS[result.kind]
    local face = result.kind == "busted" and deeds.busted_by_woman and "base:sprite_face_cop_female" or bill.face
    local left = result.is_game_over and langText("big_game.cant_pay") or langText("big_game.left", { money = money(big_game.player().money) })
    return tell(face, { langText(bill.said), langText(bill.bill, { money = money(result.bill) }), left }, result.is_game_over and sayGameOver or nil)
end

-- Copies of the word go round, each at its own pace, and are brightest in the middle. After five seconds they fade away.
local COPIES, RADIUS = 24, 40
local FADE_AFTER, FADE_SPEED = 5, 0.18

local function drawWon(view)
    local text = langText("big_game.congratulations")
    local look = { size = 14, align = Align.CENTER, font = Font.GAME }
    local shown = math.max(math.min(1 - (view.seconds - FADE_AFTER) * FADE_SPEED, 1), 0)
    for i = 1, COPIES do
        -- The original draws lots for paces and places. These are as mixed, and the same each time.
        local across = math.sin(i * 12.9) * 3 * (1 + view.seconds)
        local down = math.sin(i * 78.2) * 3 * (1 + view.seconds)
        local x, y = math.cos(across) * RADIUS, math.sin(down) * RADIUS
        local alpha = math.max(1 - math.sqrt(x * x + y * y) / RADIUS, 0) * shown
        look.color = i % 2 == 0 and color(1, 0.75, 0, alpha) or color(1, 0, 0, alpha)
        draw.text(text, view.width / 2 + x, 104 + y, look)
    end
    look.color = color(0, 0, 0, shown)
    draw.text(text, view.width / 2, 104, look)
    local small = { size = 8, align = Align.CENTER, font = Font.GAME, shadow = true, color = GREY }
    for i, line in ipairs(wrapped(langText("big_game.won"), 230, small)) do
        draw.text(line, view.width / 2, 162 + i * 12, small)
    end
end

local function goToCredits()
    menu.close()
    menu.open("base:credits")
end

menu.add("base:big_game_won", {
    look = Look.GAME,
    background = BACKDROP,
    title_key = "big_game.winner",
    has_confirm = false,
    back_key = "big_game.go_on",
    wait = 1,
    draw = drawWon,
    on_click = goToCredits,
    on_back = goToCredits,
})

local function afterRace(result)
    if result.is_game_won then
        menu.open("base:big_game_won")
    elseif result.is_level_up then
        sayWelcome()
    elseif result.needs_bike then
        menu.select("shop")
    end
end

local function finishPage(result)
    local lines = {
        langText("big_game.placed", { n = result.place }) .. " " .. langText(result.is_qualified and "big_game.qualified" or "big_game.not_qualified"),
    }
    if result.prize > 0 then
        table.insert(lines, langText("big_game.prize", { money = money(result.prize) }))
    elseif result.consolation_prize ~= "" then
        table.insert(lines, langText("big_game.consolation", { prize = result.consolation_prize }))
    end
    if result.bonus > 0 then
        table.insert(lines, langText("big_game.bonus", { money = money(result.bonus) }))
    end
    table.insert(lines, langText("big_game.you_have_money", { money = money(big_game.player().money) }))
    if result.needs_bike then
        table.insert(lines, langText("big_game.needs_bike"))
    end
    return tell(nil, lines, function() afterRace(result) end)
end

-- The program opens this one when the race has been left.
addTalk("base:big_game_result", function()
    local result = big_game.result()
    if BILLS[result.kind] then
        deeds.hearOut(result.kind == "busted")
    end
    return result.kind == "finished" and finishPage(result) or billPage(result)
end)
