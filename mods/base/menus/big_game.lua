-- The Big Game: a new or a saved game, the bike shop, the gangs, the page between races and what comes after one. The rules and
-- the money are in big_game.*, their settings in mods/base/big_game; these pages only show them and say what the player wants.

local choices = require("menus/choices")
local finish_page = require("menus/finish_page")
local deeds = require("menus/deeds")
local talking = require("menus/talk")
local original = require("menus/original")
local thrash = require("menus/thrash")
local nextOf, entryOf = choices.nextOf, choices.entryOf

local BACKDROP = talking.BACKDROP
local tell, wrapped = talking.tell, talking.wrapped
local text, box = original.text, original.box
local SMALL = 10
local GREY, GREEN, MONEY = original.GREY, original.GREEN, original.MONEY

local function money(amount)
    return langText("big_game.money", { n = string.format("%d", amount) })
end

local function levelText(number)
    return langText("race.level.number", { n = number })
end

-- What is said now, see menus/talk.lua.
local talk = { lines = {}, rows = {} }

local function say(page)
    talk = page
    menu.open("base:big_game_talk")
end

talking.addPage("base:big_game_talk", function() return talk end)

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

-- The original's letters, for a gamepad and the mouse. Whoever has a keyboard types.
local LETTERS = { "ABCDEFGH", "IJKLMNOP", "QRSTUVWX", "YZ.!?$()" }
local LETTERS_LEFT, LETTERS_TOP, LETTER_STEP = 100, 100, 20
local NAME_LEFT, NAME_TOP, NAME_STEP = 40, 70, 12

local function lettersOf(name)
    local letters = {}
    for _, code in utf8.codes(name) do
        table.insert(letters, utf8.char(code))
    end
    return letters
end

-- On the last place each letter takes that of the one before, as in the original.
local function addLetter(letter)
    local letters = lettersOf(big_game.player().name)
    local longest = big_game.settings().longest_name
    letters[math.min(#letters + 1, longest)] = letter
    big_game.setName(table.concat(letters))
end

local function eraseLetter()
    local letters = lettersOf(big_game.player().name)
    if #letters == 0 then
        return false
    end
    table.remove(letters)
    big_game.setName(table.concat(letters))
    return true
end

local function endName()
    menu.open("base:big_game_shop")
end

menu.add("base:big_game_name", {
    look = Look.GAME,
    background = BACKDROP,
    title_key = "main.big_game",
    size = 16,
    confirm_key = "big_game.select", back_key = "big_game.delete",
    draw = function(view)
        text(view, langText("big_game.enter_name"), 40, 46)
        local letters = lettersOf(big_game.player().name)
        local next_place = math.min(#letters + 1, big_game.settings().longest_name)
        local pulse = math.cos(view.seconds * 10) * 0.5 + 0.5
        for place = 1, big_game.settings().longest_name do
            local ink = place == next_place and color(0.7 + 0.3 * pulse, 0.7 + 0.3 * pulse, 0.7 - 0.7 * pulse) or GREY
            text(view, letters[place] or "_", NAME_LEFT + (place - 0.5) * NAME_STEP, NAME_TOP, { size = 13, width = NAME_STEP, color = ink, is_centered = true })
        end
    end,
    rows = function()
        local rows = {}
        for line, letters in ipairs(LETTERS) do
            for column = 1, #letters do
                local letter = letters:sub(column, column)
                table.insert(rows, {
                    kind = Row.ACTION, key = "letter_" .. letter, label = letter, width = LETTER_STEP, height = 17,
                    x = LETTERS_LEFT - 6 + (column - 1) * LETTER_STEP, y = LETTERS_TOP + 3 + (line - 1) * LETTER_STEP,
                    on_use = function() addLetter(letter) end,
                })
            end
        end
        table.insert(rows, { kind = Row.ACTION, key = "done", label_key = "big_game.done", x = 160, y = 183, width = 48, height = 17, on_use = endName })
        return rows
    end,
    -- Whoever types is done with Enter.
    on_letters = function(typed)
        for _, code in utf8.codes(typed) do
            addLetter(utf8.char(code))
        end
        menu.select("done")
    end,
    on_erase = eraseLetter,
    on_start = endName,
    on_back = function()
        if not eraseLetter() then
            menu.close()
            big_game.leave()
        end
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

-- Copies of the words go round, each at its own pace, and are brightest in the middle. After five seconds they fade away.
local COPIES, RADIUS = 24, 40
local FADE_AFTER, FADE_SPEED = 5, 0.18

local function drawCirclingWords(view, words)
    local look = { size = original.LARGE, align = Align.CENTER, font = Font.GAME }
    look.size = look.size * math.min(1, 200 / draw.textWidth(words, look))
    local shown = math.max(math.min(1 - (view.seconds - FADE_AFTER) * FADE_SPEED, 1), 0)
    for i = 1, COPIES do
        -- The original draws lots for paces and places. These are as mixed, and the same each time.
        local across = math.sin(i * 12.9) * 3 * (1 + view.seconds)
        local down = math.sin(i * 78.2) * 3 * (1 + view.seconds)
        local x, y = math.cos(across) * RADIUS, math.sin(down) * RADIUS
        local alpha = math.max(1 - math.sqrt(x * x + y * y) / RADIUS, 0) * shown
        look.color = i % 2 == 0 and color(1, 0.75, 0, alpha) or color(1, 0, 0, alpha)
        draw.text(words, view.width / 2 + x, 118 + y, look)
    end
    look.color = color(0, 0, 0, shown)
    draw.text(words, view.width / 2, 118, look)
end

local function sayWelcome()
    local page = tell(nil, {})
    page.draw = function(view) drawCirclingWords(view, langText("big_game.welcome", { n = big_game.player().level })) end
    say(page)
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
                kind = Row.ACTION, key = "join", label_key = ANSWERS[offer.kind], is_enabled = offer.can_pay, x = 100, y = 158,
                on_use = function()
                    if big_game.join() then
                        answered()
                    end
                end,
            },
            { kind = Row.ACTION, key = "solo", label_key = "big_game.solo", x = 100, y = 181, on_use = goSolo },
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
    confirm_key = "big_game.buy", back_key = "big_game.exit",
    draw = function(view)
        local bike = offeredBike()
        if not bike then
            return
        end
        local mine = big_game.player().money
        thrash.drawBike(view, bike.id, shown_rider or bike.rider, "base:sprite_shop_panel")
        original.textOnBlack(view, langText("big_game.cost"), 185, 70)
        text(view, money(bike.price), 210, 82, { size = original.LARGE, color = MONEY })
        original.textOnBlack(view, langText("big_game.you_have_now"), 45, 156)
        text(view, money(mine), 50, 176, { size = original.LARGE, color = MONEY })
        if not bike.can_pay then
            local lines = wrapped(langText("big_game.need_money"), 133, { size = original.SMALL, font = Font.GAME })
            box(view, 126, 112, 141, 6 + 14 * #lines)
            for i, line in ipairs(lines) do
                text(view, line, 128, 100 + 14 * i, { color = GREEN })
            end
        end
    end,
    rows = function()
        local bike, shop = offeredBike()
        if not bike then
            return { { kind = Row.ACTION, key = "back", label_key = "ui.back", on_use = menu.close } }
        end
        local rider = shown_rider or bike.rider
        local row = thrash.bikeRow()
        row.on_change = function(direction)
            shown_bike = nextOf(shop, nil, direction, function(other) return other.id == bike.id end).id
        end
        row.on_up_down = function(direction) shown_rider = (rider - 1 - direction) % setup.riderCount() + 1 end
        row.on_use = function()
            if bike.can_pay then
                buy(bike, rider)
            end
        end
        return { row }
    end,
})

-- --- Between the races ---

local GANG_KEYS = { thrashers = "big_game.thrashers", rumblers = "big_game.rumblers" }

-- Lines below each other, all in the middle of their box. `gap` is the room above one.
local function drawPlayer(view, player)
    local LEFT, TOP, WIDTH, EDGE = 227, 61, 57, 4
    local lines = {
        { words = levelText(player.level), size = 10, gap = 0 },
        { words = langText("big_game.you_have"), size = 7, gap = 6 },
        { words = money(player.money), size = 12, gap = 3, color = MONEY },
        { words = langText(player.gang and "big_game.member" or "big_game.you_ride"), size = 7, gap = 6 },
        { words = langText(player.gang and GANG_KEYS[player.gang] or "big_game.alone"), size = 10, gap = 3 },
    }
    local height = 2 * EDGE
    for _, line in ipairs(lines) do
        height = height + line.gap + line.size
    end
    box(view, LEFT, TOP, WIDTH, height)
    local y = TOP + EDGE - 1  -- text() begins one lower
    for _, line in ipairs(lines) do
        y = y + line.gap
        text(view, line.words, LEFT + WIDTH / 2, y, { size = line.size, width = WIDTH - 2 * EDGE, color = line.color, is_centered = true })
        y = y + line.size
    end
end

local function drawRace(view)
    local player = big_game.player()
    local race = big_game.races()[player.race]
    local track = entryOf(setup.tracks(), race.track)
    original.picture(view, track.id, 160, 120)
    drawPlayer(view, player)
    local y = race.is_qualified and 146 or 162
    box(view, 40, y - 3, 148, 213 - y + 3)
    local function add(words, ink)
        text(view, words, 44, y, { width = 141, color = ink })
        y = y + 16
    end
    if race.is_qualified then
        add(langText("big_game.is_qualified"), GREEN)
    end
    add(race.name ~= "" and race.name or langText(track.name_key))
    add(langText("big_game.first_prize", { money = money(race.first_prize) }))
    add(langText("thrash.length", { km = choices.kilometres(track) }))
end

local function askToQuit()
    menu.open("base:big_game_quit")
end

local seconds = 0  -- since the page was opened

menu.add("base:big_game_races", {
    look = Look.GAME,
    background = BACKDROP,
    title_key = "main.big_game",
    top = 44, bottom = 142, width = 150, size = original.LARGE, row_height = 24,
    confirm_key = "big_game.done", back_key = "big_game.exit",
    draw = function(view)
        seconds = view.seconds
        drawRace(view)
    end,
    rows = function()
        local player = big_game.player()
        local race, count = player.race, #big_game.races()
        -- The way to the next level. It blinks.
        local shop_color = player.is_level_done and seconds % 1 < 0.5 and original.RED or nil
        return {
            {
                kind = Row.CHOICE, key = "race", label_key = "thrash.race", value = race,
                on_change = function(direction) big_game.setRace((race - 1 + direction) % count + 1) end,
            },
            { kind = Row.ACTION, key = "start", label_key = "thrash.go", on_use = big_game.start },
            { kind = Row.ACTION, key = "shop", label_key = "big_game.shop", size = original.SMALL, gap = 1, color = shop_color, on_use = function() menu.open("base:big_game_shop") end },
            { kind = Row.ACTION, key = "save", label_key = "big_game.save", size = original.SMALL, gap = 1, on_use = function() menu.open("base:big_game_save") end },
            { kind = Row.ACTION, key = "quit", label_key = "thrash.quit", size = original.SMALL, gap = 1, on_use = askToQuit },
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
    busted = { title_key = "race.results.busted", said = "big_game.busted", bill = "big_game.fine" },
    wrecked = { title_key = "race.hud.wrecked", said = "big_game.wrecked", bill = "big_game.repair" },
}

local function sayGameOver()
    sound.play("game_over")
    local page = tell(nil, {}, function() leaveGame(1) end)
    page.confirm_key = "big_game.bummer"
    page.draw = function(view)
        text(view, langText("big_game.game_over"), 160, 106, { size = 1.5 * original.LARGE, width = 230, color = GREEN, is_centered = true })
    end
    say(page)
end

local function billPage(result)
    local bill = BILLS[result.kind]
    local left = result.is_game_over and langText("big_game.cant_pay") or langText("big_game.left", { money = money(big_game.player().money) })
    local page = tell(talking.faceOfOut(result.kind == "busted"), {}, result.is_game_over and sayGameOver or nil, bill.title_key)
    page.draw = function(view)
        talking.drawBox(view, page.face)
        text(view, langText(bill.said), 116, 81, { width = 162 })
        text(view, langText(bill.bill, { money = money(result.bill) }), 116, 102, { size = original.LARGE, width = 162, color = MONEY })
        text(view, left, 116, 129, { width = 162 })
    end
    return page
end

local function drawWon(view)
    original.picture(view, "base:model_trophy", 160, 120)
    drawCirclingWords(view, langText("big_game.congratulations"))
    local small = { size = 8, font = Font.GAME }
    for i, line in ipairs(wrapped(langText("big_game.won"), 230, small)) do
        text(view, line, 160, 170 + i * 11, { size = 8, is_centered = true })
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
    has_back = false,
    confirm_key = "big_game.go_on",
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

-- The program opens this one when the race has been left, below the results and the rap sheet if it was over.
talking.addPage("base:big_game_result", function()
    local result = big_game.result()
    if BILLS[result.kind] then
        deeds.hearOut(result.kind == "busted")
    end
    if result.kind ~= "finished" then
        return billPage(result)
    end
    local function amount(number)
        return number > 0 and money(number) or nil
    end
    return finish_page.of({
        place = result.place, is_winner = result.is_qualified, has_money = true, prize = amount(result.prize), bonus = amount(result.bonus),
        present = result.consolation_prize ~= "" and result.consolation_prize or nil, total = money(big_game.player().money),
        is_qualified = result.is_qualified, needs_bike = result.needs_bike,
    }, function() afterRace(result) end)
end)
