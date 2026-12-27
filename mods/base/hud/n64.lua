-- The HUD as the N64 has it. All places and sizes are its own: pixels of a screen 320 wide and 240 high, and in a split screen
-- of each player's part of it, 320x120 or 160x120.

local racers = require("hud/racers")

local pieces = {}

local function rgb(red, green, blue, alpha)
    return color(red / 255, green / 255, blue / 255, (alpha or 255) / 255)
end

-- `cell` is the height of a letter's cell. Its first row is empty, but draw.text and draw.fontSize count it in as well.
local SMALL = { font = Font.ORIGINAL_SMALL, cell = 12 }
local DIGITS = { font = Font.ORIGINAL_MEDIUM, cell = 16 }
local LARGE = { font = Font.ORIGINAL_LARGE, cell = 20 }

local GOLD = rgb(200, 150, 40, 200)
local ORANGE = rgb(255, 150, 40, 200)
local SPEED_GREEN = rgb(0, 255, 50)
local DIAL_WHITE = rgb(222, 222, 222)
local DIAL_ORANGE = rgb(231, 57, 41)
local DIAL_RED = rgb(247, 24, 24)
local HUB_GREY = rgb(82, 82, 82)
local BOX_GREEN = rgb(0, 128, 0, 96)
local BOX_RED = rgb(128, 0, 0, 96)

-- Where everything is. What a layout lacks isn't shown there. A text's place is the upper left corner of its first cell, all
-- others are the middle. The lower half of the screen has everything nearer to its upper edge.
local LAYOUTS = {
    whole = {
        width = 320,
        dial = { 260, 190 },
        speed = { 262, 200, scale = 0.85, box = rgb(0, 0, 0, 64), shadow = true },
        place = { 84, 18 }, place_when_out = { 25, 18 },
        lap = { 256, 26 }, score = { 256, 26 },
        gap = { 20, 210 },
        did = { 20, 50 }, suffered = { 20, 82 },
        bars = { 40, 30, rider = { -6, -3 }, bike = { 3, 6 } },
        status = { 130, 23 }, it = { 150, 210 },
        sign = { 160, 32, scale = 0.75 },
        finish = { 155, 210 },
    },
    upper = {
        width = 320,
        speed = { 250, 90, scale = 1, box = rgb(0, 0, 0, 128) },
        place = { 84, 14 }, place_when_out = { 25, 14 },
        lap = { 248, 24 }, score = { 248, 24 },
        gap = { 20, 105 },
        did = { 20, 50 }, suffered = { 20, 82 },
        bars = { 40, 25, rider = { -8, -4 }, bike = { 3, 8 } },
        status = { 130, 23 }, it = { 150, 105 },
        sign = { 160, 20, scale = 0.5 },
        finish = { 155, 105 },
    },
    lower = {
        width = 320,
        speed = { 250, 80, scale = 1, box = rgb(0, 0, 0, 128) },
        place = { 84, 0 }, place_when_out = { 25, 0 },
        lap = { 248, 10 }, score = { 248, 10 },
        gap = { 20, 90 },
        did = { 20, 46 }, suffered = { 20, 74 },
        bars = { 40, 12, rider = { -8, -4 }, bike = { 3, 8 } },
        status = { 130, 12 }, it = { 150, 90 },
        sign = { 160, 12, scale = 0.5 },
        finish = { 155, 90 },
    },
    upper_left = {
        width = 160,
        speed = { 120, 100, scale = 0.7, box = rgb(0, 0, 0, 128) },
        place = { 20, 18 }, place_when_out = { 20, 18 },
        lap = { 118, 24 }, score = { 118, 24 },
        status = { 55, 23 }, it = { 55, 105 },
    },
    upper_right = {
        width = 160,
        speed = { 100, 100, scale = 0.7, box = rgb(0, 0, 0, 128) },
        place = { 0, 18 }, place_when_out = { 0, 18 },
        lap = { 88, 24 }, score = { 98, 24 },
        status = { 35, 23 }, it = { 35, 105 },
    },
    lower_left = {
        width = 160,
        speed = { 120, 90, scale = 0.7, box = rgb(0, 0, 0, 128) },
        place = { 20, 0 }, place_when_out = { 20, 0 },
        lap = { 118, 10 }, score = { 118, 10 },
        status = { 55, 12 }, it = { 55, 90 },
    },
    lower_right = {
        width = 160,
        speed = { 100, 90, scale = 0.7, box = rgb(0, 0, 0, 128) },
        place = { 0, 0 }, place_when_out = { 0, 0 },
        lap = { 88, 10 }, score = { 98, 10 },
        status = { 35, 12 }, it = { 35, 90 },
    },
}

local function layoutOf(view)
    if view.players == 1 then
        return LAYOUTS.whole
    elseif view.players == 2 then
        return view.row == 1 and LAYOUTS.upper or LAYOUTS.lower
    elseif view.row == 1 then
        return view.column == 1 and LAYOUTS.upper_left or LAYOUTS.upper_right
    end
    return view.column == 1 and LAYOUTS.lower_left or LAYOUTS.lower_right
end

-- A view wider than the N64's has more room in the middle: what was at an edge stays as far from it as it was.
local LEFT, MIDDLE, RIGHT = 0, 0.5, 1

local function leftOf(view, x, side)
    return x + (view.width / view.pixel - layoutOf(view).width) * side
end

-- --- Texts ---

-- `x` and `y` are in the N64's pixels. `look` has font, scale, color, box and shadow.
local function write(view, text, x, y, look)
    local pixel, scale = view.pixel, look.scale or 1
    local options = {
        font = look.font.font, size = draw.fontSize(look.font.font) * scale * pixel, color = look.color, shadow = look.shadow,
    }
    if look.box then
        local width = look.width or draw.textWidth(text, options) / pixel
        draw.box((x - 2 * scale) * pixel, (y - 3 * scale) * pixel, (width + 4 * scale) * pixel, (look.font.cell + 6) * scale * pixel, look.box)
    end
    draw.text(text, x * pixel, y * pixel, options)
end

-- --- Speed ---

-- The number follows the bike a little late. The N64 did a tenth of the way in each picture, about 25 times a second.
local PICTURES_PER_SECOND = 25
local shown_speeds = {}  -- of each rider: mph, and when that was

local function shownSpeed(view)
    local shown = shown_speeds[view.rider]
    if not shown then
        shown = { mph = view.rider.mph(), seconds = view.seconds }
        shown_speeds[view.rider] = shown
    end
    local passed = math.max(view.seconds - shown.seconds, 0)
    shown.mph = shown.mph + (view.rider.mph() - shown.mph) * (1 - 0.9 ^ (passed * PICTURES_PER_SECOND))
    shown.seconds = view.seconds
    return shown.mph
end

-- Each corner is { angle, radius }, or for the needle { along it, beside it }.
local TICKS = {}
for angle = 0, 270, 30 do
    TICKS[#TICKS + 1] = { angle = angle, color = angle == 270 and DIAL_RED or angle == 240 and DIAL_ORANGE or DIAL_WHITE }
end
local TICK_TIP, TICK_BASE, TICK_HALF_WIDTH = 21.0, 27.7, 2.33
local NEEDLE_ROOT = { 3.67, 0 }  -- the hub's edge
local NEEDLE_OUTLINE = { { 2.33, 2.67 }, { 25.3, 0.67 }, { 26.0, 0 }, { 25.3, -0.67 }, { 2.33, -2.67 } }
local HUB_RADIUS, HUB_CORNERS = 3.67, 12

-- What is drawn around the middle of the dial. Angles go clockwise from straight down.
local function dialCorners(view, middle_x, middle_y)
    local corners, pixel = {}, view.pixel
    return corners, function(angle, along, beside, corner_color)
        local sine, cosine = math.sin(math.rad(angle)), math.cos(math.rad(angle))
        corners[#corners + 1] = {
            (middle_x - sine * along + cosine * beside) * pixel, (middle_y + cosine * along + sine * beside) * pixel, color = corner_color,
        }
    end
end

-- The new graphics have pictures of both, the needle straight down and its hub in the middle.
local DIAL_PICTURE, NEEDLE_PICTURE = "base:sprite_speedometer_dial", "base:sprite_speedometer_needle"
local DIAL_PICTURE_SIZE = 60

local function drawDialPictures(view, x, y, angle)
    local size = DIAL_PICTURE_SIZE * view.pixel
    local left, top = x * view.pixel - size / 2, y * view.pixel - size / 2
    draw.picture(DIAL_PICTURE, left, top, { width = size, height = size })
    draw.picture(NEEDLE_PICTURE, left, top, { width = size, height = size, turn = angle })
end

local function drawDial(view, x, y)
    local angle = view.rider.rpm() / view.rider.maxRpm() * 270  -- a little beyond the last tick at full speed
    if draw.hasPicture(DIAL_PICTURE) and draw.hasPicture(NEEDLE_PICTURE) then
        drawDialPictures(view, x, y, angle)
        return
    end
    local corners, add = dialCorners(view, x, y)
    for i = 1, #NEEDLE_OUTLINE - 1 do
        local from, to = NEEDLE_OUTLINE[i], NEEDLE_OUTLINE[i + 1]
        add(angle, NEEDLE_ROOT[1], NEEDLE_ROOT[2], DIAL_RED)
        add(angle, from[1], from[2], DIAL_RED)
        add(angle, to[1], to[2], DIAL_RED)
    end
    for i = 1, HUB_CORNERS do
        add(0, 0, 0, HUB_GREY)
        add(i * 360 / HUB_CORNERS, HUB_RADIUS, 0, HUB_GREY)
        add((i + 1) * 360 / HUB_CORNERS, HUB_RADIUS, 0, HUB_GREY)
    end
    for _, tick in ipairs(TICKS) do
        add(tick.angle, TICK_TIP, 0, tick.color)
        add(tick.angle, TICK_BASE, TICK_HALF_WIDTH, tick.color)
        add(tick.angle, TICK_BASE, -TICK_HALF_WIDTH, tick.color)
    end
    draw.triangles(corners)
end

function pieces.speedometer(view)
    local layout = layoutOf(view)
    local mph = shownSpeed(view)
    if not racers.isShown(view.rider) then
        return
    end
    if layout.dial then
        drawDial(view, leftOf(view, layout.dial[1], RIGHT), layout.dial[2])
    end
    local place = layout.speed
    write(view, string.format("%03d", math.floor(mph)), leftOf(view, place[1], RIGHT), place[2],
          { font = DIGITS, scale = place.scale, color = SPEED_GREEN, box = place.box, shadow = place.shadow })
end

-- --- Condition ---

local BAR_WIDTH = 36

-- From green to red, as it gets shorter.
local function drawBar(view, x, y, rows, fill, brightness)
    fill = math.max(0, math.min(fill, 1))
    local green = fill * brightness
    draw.box((x - 16) * view.pixel, (y + rows[1]) * view.pixel, BAR_WIDTH * fill * view.pixel, (rows[2] - rows[1]) * view.pixel,
             rgb(brightness - green, green, 0))
end

-- A sprite by its middle.
local function drawSprite(view, id, x, y, scale, tint)
    local width, height = draw.pictureSize(id)
    width, height = width * scale * view.pixel, height * scale * view.pixel
    draw.picture(id, x * view.pixel - width / 2, y * view.pixel - height / 2, { width = width, height = height, color = tint })
end

-- The rider's own above, his bike's below.
function pieces.health(view)
    local place, rider = layoutOf(view).bars, view.rider
    if not place or not racers.isShown(rider) then
        return
    end
    local x, y = leftOf(view, place[1], LEFT), place[2]
    drawBar(view, x, y, place.rider, rider.bodyHealth() / rider.maxBodyHealth(), 200)
    drawBar(view, x, y, place.bike, rider.health() / rider.maxHealth(), 255)
    drawSprite(view, "base:sprite_hud_bar_frame", x, y, 1)
end

local WEAPONS = {  -- each has its picture, and a word for what it does
    [Weapon.HANDS] = { picture = "base:sprite_weapon_hands", hit_by = "race.message.hit_by.hands" },
    [Weapon.SPIKED_CLUB] = { picture = "base:sprite_weapon_spiked_club", hit_by = "race.message.hit_by.spiked_club" },
    [Weapon.LEAD_PIPE] = { picture = "base:sprite_weapon_lead_pipe", hit_by = "race.message.hit_by.lead_pipe" },
    [Weapon.BASEBALL_BAT] = { picture = "base:sprite_weapon_baseball_bat", hit_by = "race.message.hit_by.baseball_bat" },
    [Weapon.BATON] = { picture = "base:sprite_weapon_baton", hit_by = "race.message.hit_by.baton" },
    [Weapon.HAMMER] = { picture = "base:sprite_weapon_hammer", hit_by = "race.message.hit_by.hammer" },
    [Weapon.POOL_CUE] = { picture = "base:sprite_weapon_pool_cue", hit_by = "race.message.hit_by.pool_cue" },
    [Weapon.PIPE_WRENCH] = { picture = "base:sprite_weapon_pipe_wrench", hit_by = "race.message.hit_by.pipe_wrench" },
    [Weapon.BANANA] = { picture = "base:sprite_weapon_banana", hit_by = "race.message.hit_by.banana" },
    [Weapon.CATTLE_PROD] = { picture = "base:sprite_weapon_cattle_prod", hit_by = "race.message.hit_by.cattle_prod" },
    [Weapon.TAZER] = { picture = "base:sprite_weapon_tazer", hit_by = "race.message.hit_by.tazer" },
    [Weapon.MACE_SPRAY] = { picture = "base:sprite_weapon_mace_spray", hit_by = "race.message.hit_by.mace_spray" },
    [Weapon.NUNCHAKU] = { picture = "base:sprite_weapon_nunchaku", hit_by = "race.message.hit_by.nunchaku" },
    [Weapon.CHAIN] = { picture = "base:sprite_weapon_chain", hit_by = "race.message.hit_by.chain" },
}
local POWER_UPS = {
    [PowerUp.DOUBLE_DAMAGE] = "base:sprite_pickup_double_damage",
    [PowerUp.QUAD_DAMAGE] = "base:sprite_pickup_quad_damage",
}
local POWER_UP_BLINKS_FROM = 5  -- seconds before it ends

-- The one in his hand, how many of it he carries, and over it what makes his blows harder.
function pieces.weapon(view)
    local place, rider = layoutOf(view).bars, view.rider
    if not place or not racers.isShown(rider) then
        return
    end
    local x, y = leftOf(view, place[1] + 32, LEFT), place[2]
    local weapon = rider.weapon()
    if WEAPONS[weapon] then
        drawSprite(view, WEAPONS[weapon].picture, x, y, 1)
    end
    local count = rider.weapons()[weapon] or 0
    if count >= 2 then
        write(view, tostring(count), x, y, { font = DIGITS, scale = 0.5, color = Color.WHITE })
    end
    local power_up, seconds = rider.powerUp()
    if POWER_UPS[power_up] and (seconds > POWER_UP_BLINKS_FROM or math.floor(view.race.clock() * 6) % 2 == 0) then
        drawSprite(view, POWER_UPS[power_up], x, y, 0.5, Color.RED)
    end
end

-- --- Place, laps and points ---

function pieces.place(view)
    local place = racers.placeOf(view.rider)
    if not place or view.race.mode() == GameMode.TAG then
        return
    end
    local layout = layoutOf(view)
    local at = racers.isShown(view.rider) and layout.place or layout.place_when_out
    write(view, place .. "/" .. racers.count(view.race), leftOf(view, at[1], LEFT), at[2], { font = LARGE, color = GOLD, shadow = true })
end

function pieces.lap(view)
    if racers.hasScore(view.race) or view.race.laps() <= 1 or not racers.isShown(view.rider) then
        return
    end
    local place = layoutOf(view).lap
    write(view, langText("race.hud.lap_number", { n = view.rider.lap() }), leftOf(view, place[1], RIGHT), place[2],
          { font = SMALL, color = ORANGE, shadow = true })
end

function pieces.score(view)
    if not racers.hasScore(view.race) then
        return
    end
    local place = layoutOf(view).score
    local text, x = langText("race.hud.points", { n = view.rider.score() }), place[1]
    if view.race.mode() == GameMode.COP and view.players == 1 then
        text, x = langText("race.hud.at_large", { n = racers.countAtLarge(view.race) }), x - 8
    end
    write(view, text, leftOf(view, x, RIGHT), place[2], { font = SMALL, color = ORANGE, shadow = true })
end

-- --- In the middle: what is wrong, the way to go, or how far it still is. Only the first of these ---

local DROWNING_DEPTH = 0.15
local CATCH_UP_GAP = 400   -- metres
local FINISH_SHOWN_FROM = 750

local function statusOf(view)
    local rider = view.rider
    if rider.isWrecked() then
        return langText("race.hud.wrecked")
    elseif rider.isBusted() and #view.race.ownRiders() > 1 then
        return langText("race.hud.busted")  -- alone the message says it, and the race is over soon
    elseif rider.waterDepth() > DROWNING_DEPTH then
        return langText("race.hud.in_water")
    elseif #view.race.ownRiders() > 1 and not view.race.isCircuit() and racers.isShown(rider) and not rider.isPolice() and (rider.metresBehindLeader() or 0) > CATCH_UP_GAP then
        return langText("race.hud.catch_up")
    end
end

-- A junction's sign blinks, twice a second. The way back to the track stays.
local function signOf(view)
    if not racers.isShown(view.rider) then
        return nil
    end
    local turn, is_way_back = view.rider.sign()
    local is_shown = is_way_back or math.floor(view.race.clock() * 4) % 2 == 1
    return is_shown and turn or nil
end

local SIGNS = {
    [Turn.STRAIGHT] = "base:sprite_turn_straight",
    [Turn.BACK] = "base:sprite_turn_back",
    [Turn.LEFT] = "base:sprite_turn_left",
    [Turn.LEFT_SHARP] = "base:sprite_turn_left_sharp",
    [Turn.RIGHT] = "base:sprite_turn_right",
    [Turn.RIGHT_SHARP] = "base:sprite_turn_right_sharp",
}

function pieces.status(view)
    local text = statusOf(view)
    if text then
        local place = layoutOf(view).status
        write(view, text, leftOf(view, place[1], MIDDLE), place[2], { font = SMALL, color = Color.WHITE, box = BOX_RED, shadow = true })
    end
end

-- In the mode TAG.
function pieces.it(view)
    if view.rider.isIt() and not statusOf(view) and not signOf(view) then
        local place = layoutOf(view).it
        write(view, langText("race.hud.you_are_it"), leftOf(view, place[1], MIDDLE), place[2], { font = SMALL, color = Color.WHITE, box = BOX_RED, shadow = true })
    end
end

function pieces.sign(view)
    local place = layoutOf(view).sign
    if not place or statusOf(view) then
        return
    end
    local turn = signOf(view)
    if turn then
        drawSprite(view, SIGNS[turn], leftOf(view, place[1], MIDDLE), place[2], place.scale)
    end
end

function pieces.finish_distance(view)
    local place, rider = layoutOf(view).finish, view.rider
    if not place or racers.hasScore(view.race) or not racers.isShown(rider) then
        return
    end
    local metres = rider.distanceLeft()
    if metres and metres > 0 and metres < FINISH_SHOWN_FROM and not statusOf(view) and not signOf(view) then
        write(view, string.format("%.1f", metres), leftOf(view, place[1], MIDDLE), place[2],
              { font = SMALL, color = rgb(255, 128, 0), box = rgb(32, 32, 32, 128), shadow = true })
    end
end

-- --- The nearest rider ---

function pieces.gap(view)
    local place = layoutOf(view).gap
    if not place or not racers.isShown(view.rider) or view.race.mode() == GameMode.TAG then
        return
    end
    local other, metres = view.rider.nearest()
    if not other then
        return
    end
    local look = { font = SMALL, scale = 0.85, color = Color.WHITE, shadow = true }
    local measure = { font = SMALL.font, size = draw.fontSize(SMALL.font) * look.scale }
    local number, x = string.format("%.1f", metres), leftOf(view, place[1], LEFT)
    local digits = #number:gsub("%.", "")
    local name_at = math.max(draw.textWidth(number, measure), digits * 10 * look.scale)
    look.width = name_at + draw.textWidth(other.name(), measure)
    look.box = metres >= 0 and BOX_GREEN or BOX_RED
    write(view, number, x, place[2], look)
    look.box = nil
    write(view, other.name(), x + name_at, place[2], look)
end

-- --- Messages: above what a rider did to others, below what happened to him ---

local MESSAGE_START, MESSAGE_FADE, MESSAGE_END = 255, 63.75, 84.15  -- how solid; what it loses in a second; then it is gone
local messages = { did = {}, suffered = {} }  -- the last one of each rider

local function tell(line, rider, key, values)
    messages[line][rider] = { text = langText(key, values or {}), time = race.clock() }
end

local function angleOf(event)
    return { angle = math.floor((event.strength + 45) / 90) * 90 }
end

-- For whoever did something to `event.rider`, and for him.
local function tellBoth(event, did, suffered)
    if event.other and event.other ~= event.rider then
        tell("did", event.other, did, { name = event.rider.name() })
        tell("suffered", event.rider, suffered, { name = event.other.name() })
    end
end

local function tellRider(key)
    return function(event)
        if event.other then
            tell("suffered", event.rider, key, { name = event.other.name() })
        end
    end
end

local function tellPerson(key)
    return function(event)
        tell("did", event.rider, key)
        tell("suffered", event.rider, "race.message.people_total", { n = event.rider.peopleHit() })
    end
end

local TELL = {
    [RideEvent.BLOW] = function(event)
        tellBoth(event, "race.message.hit", (WEAPONS[event.weapon] or WEAPONS[Weapon.HANDS]).hit_by)
    end,
    [RideEvent.WHEEL_JAMMED] = function(event) tellBoth(event, "race.message.jammed", "race.message.jammed_by") end,
    [RideEvent.STUNNED] = tellRider("race.message.stunned_by"),
    [RideEvent.BLINDED] = tellRider("race.message.blinded_by"),
    [RideEvent.BUSTED] = tellRider("race.message.busted_by"),
    [RideEvent.ROADKILL] = function(event) tell("suffered", event.rider, "race.message.roadkill") end,
    [RideEvent.PERSON_KNOCKED_DOWN] = tellPerson("race.message.person_knocked_down"),
    [RideEvent.PERSON_RUN_OVER] = tellPerson("race.message.person_run_over"),
    [RideEvent.WEAPON_STOLEN] = function(event)
        if event.other then
            tell("suffered", event.other, "race.message.stole_weapon", { name = event.rider.name() })
            tell("suffered", event.rider, "race.message.weapon_stolen_by", { name = event.other.name() })
        end
    end,
    [RideEvent.CRASH] = function(event)
        if event.other and event.other ~= event.rider then
            tell("did", event.other, "race.message.crashed", { name = event.rider.name() })
            tell("suffered", event.rider, "race.message.crashed_by", { name = event.other.name() })
        else
            tell("suffered", event.rider, "race.message.fell", { name = event.rider.name() })
        end
    end,
    [RideEvent.KNOCKED_OUT] = function(event)
        tellBoth(event, "race.message.knocked_out", "race.message.knocked_out_by")
    end,
    [RideEvent.SLIDE_START] = function(event) tell("suffered", event.rider, "race.message.slide") end,
    [RideEvent.SLIDE_SAVED] = function(event) tell("suffered", event.rider, "race.message.slide_saved") end,
    [RideEvent.ROTATION] = function(event) tell("suffered", event.rider, "race.message.rotation", angleOf(event)) end,
    [RideEvent.ENDO] = function(event) tell("suffered", event.rider, "race.message.endo", angleOf(event)) end,
    [RideEvent.BARREL_ROLL] = function(event) tell("suffered", event.rider, "race.message.barrel_roll", angleOf(event)) end,
    [RideEvent.SHORTCUT] = function(event)
        local key = event.strength >= 0.05 and "race.message.shortcut_large" or event.strength >= 0.025 and "race.message.shortcut_middle"
                    or "race.message.shortcut_small"
        tell("suffered", event.rider, key)
    end,
}

local function drawMessage(view, line, box_red, box_green)
    local place, message = layoutOf(view)[line], messages[line][view.rider]
    if not place or not message or not racers.isShown(view.rider) then
        return
    end
    local alpha = MESSAGE_START - math.max(view.race.clock() - message.time, 0) * MESSAGE_FADE
    if alpha > MESSAGE_END then
        write(view, message.text, leftOf(view, place[1], LEFT), place[2],
              { font = SMALL, scale = 0.75, color = rgb(255, 255, 255, alpha), box = rgb(box_red, box_green, 0, alpha / 2), shadow = true })
    end
end

function pieces.messages(view)
    drawMessage(view, "did", 0, 255)
    drawMessage(view, "suffered", 255, 0)
end

events.onRide(function(event)
    local tellIt = TELL[event.kind]
    if tellIt then
        tellIt(event)
    end
end)

events.onRaceStart(function()
    shown_speeds = {}
    messages = { did = {}, suffered = {} }
end)

-- Once the race is over the results are there instead.
for name, drawPiece in pairs(pieces) do
    pieces[name] = function(view)
        if view.race.phase() ~= RacePhase.OVER then
            drawPiece(view)
        end
    end
end

return pieces
