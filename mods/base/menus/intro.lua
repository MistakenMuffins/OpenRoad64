-- What the program begins with: the logos, the title, and the demo that comes when nobody presses anything. They are over
-- base:main, so closing the title goes on to the main menu. All pictures are from the player's ROM.

local GREY, YELLOW = { 0.7, 0.7, 0.7 }, { 1, 1, 0 }

-- When each is seen, in seconds.
local LOGOS = {
    { picture = "base:sprite_logo_nintendo", from = 0.7, to = 6.7 },
    { picture = "base:sprite_logo_thq", from = 6.7, to = 10 },
    { picture = "base:sprite_logo_pcpl", from = 10, to = 13.3 },
}
local NOTICE_FROM, NOTICE_TO = 13.3, 18.3
local TITLE_SECONDS = 10  -- then the demo begins

local function drawInMiddle(view, picture)
    if draw.hasPicture(picture) then
        local width, height = draw.pictureSize(picture)
        draw.picture(picture, (view.width - width) / 2, (view.height - height) / 2)
    end
end

-- From yellow to grey and back, as whatever is selected.
local function drawPressStart(view)
    local part = math.cos(view.seconds * 10) / 2 + 0.5
    local function mix(number) return YELLOW[number] * part + GREY[number] * (1 - part) end
    draw.text(langText("intro.press_start"), view.width / 2, 200, { size = 11, align = Align.CENTER, font = Font.GAME, shadow = true, color = color(mix(1), mix(2), mix(3)) })
end

local function drawNotice(view)
    local y = 84
    for _, key in ipairs({ "intro.notice.1", "intro.notice.2", "intro.notice.3", "intro.notice.4" }) do
        draw.text(langText(key), view.width / 2, y, { size = 8, align = Align.CENTER, font = Font.GAME, color = color(0.7, 0.7, 0.7) })
        y = y + 20
    end
end

menu.add("base:intro", {
    look = Look.GAME,
    has_hints = false,
    lasts = NOTICE_TO,
    draw = function(view)
        draw.box(0, 0, view.width, view.height, Color.BLACK)
        for _, logo in ipairs(LOGOS) do
            if view.seconds >= logo.from and view.seconds < logo.to then
                drawInMiddle(view, logo.picture)
            end
        end
        if view.seconds >= NOTICE_FROM then
            drawNotice(view)
        end
    end,
    on_click = function() menu.close() end,
    on_back = menu.close,
    on_end = menu.close,
})

menu.add("base:title", {
    look = Look.GAME,
    has_hints = false,
    lasts = TITLE_SECONDS,
    draw = function(view)
        draw.box(0, 0, view.width, view.height, Color.BLACK)
        drawInMiddle(view, "base:sprite_title")
        drawPressStart(view)
    end,
    on_click = function() menu.close() end,
    on_back = menu.close,
    on_end = function() setup.startDemo() end,
})

-- Never opened: it is drawn over the demo in place of the HUD.
menu.add("base:demo", { draw = drawPressStart })
