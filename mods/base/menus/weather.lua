-- The weather and the time of day of the next race: a row with the usual kinds, and a page where each part of it is chosen by itself.

local choices = require("menus/choices")
local nextOf = choices.nextOf

local weather = {}

-- In the order of the page. What a kind doesn't name is 0.
local PARTS = { "rain", "snow", "fog", "fog_clouds", "clouds", "darkness", "wind", "lightning", "wet_road" }
local PART_KEYS = {
    rain = "race.weather.part.rain", snow = "race.weather.part.snow", fog = "race.weather.part.fog", fog_clouds = "race.weather.part.fog_clouds", clouds = "race.weather.part.clouds",
    darkness = "race.weather.part.darkness", wind = "race.weather.part.wind", lightning = "race.weather.part.lightning", wet_road = "race.weather.part.wet_road",
}
local KINDS = {
    { key = "race.weather.clear", parts = {} },
    { key = "race.weather.cloudy", parts = { clouds = 0.5, wind = 0.25 } },
    { key = "race.weather.fog", parts = { fog = 0.75, clouds = 0.25 } },
    { key = "race.weather.fog_clouds", parts = { fog = 0.25, fog_clouds = 1, clouds = 0.25 } },
    { key = "race.weather.rain", parts = { rain = 0.5, clouds = 0.75, darkness = 0.25, wind = 0.25, wet_road = 1 } },
    { key = "race.weather.storm", parts = { rain = 1, clouds = 1, darkness = 0.75, wind = 0.75, lightning = 0.75, wet_road = 1 } },
    { key = "race.weather.dry_storm", parts = { clouds = 1, darkness = 0.75, wind = 0.5, lightning = 1 } },
    { key = "race.weather.snow", parts = { snow = 0.5, clouds = 0.5, wind = 0.25 } },
    { key = "race.weather.blizzard", parts = { snow = 1, fog = 0.5, clouds = 1, wind = 1 } },
}
local STRENGTHS = { 0, 0.25, 0.5, 0.75, 1 }

-- How high the sun stands, in degrees.
local TIMES = { 45, 10, -24 }
local TIME_KEYS = { [45] = "race.time.day", [10] = "race.time.evening", [-24] = "race.time.night" }
-- How many minutes a whole day takes. 0: the time stands still.
local DAYS = { 0, 24, 12, 6, 3 }

local function kindOf(now)
    for _, kind in ipairs(KINDS) do
        local is_same = true
        for _, part in ipairs(PARTS) do
            is_same = is_same and math.abs(now[part] - (kind.parts[part] or 0)) < 0.001
        end
        if is_same then
            return kind
        end
    end
end

-- The rows for the page of a race.
function weather.addRows(rows)
    local race = setup.race()
    table.insert(rows, {
        kind = Row.CHOICE, key = "time", label_key = "race.time", help_key = "race.time.help",
        value = TIME_KEYS[race.sun_height] and langText(TIME_KEYS[race.sun_height]) or langText("race.time.degrees", { n = string.format("%g", race.sun_height) }),
        on_change = function(direction) setup.setSunHeight(nextOf(TIMES, race.sun_height, direction)) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "day_length", label_key = "race.day_length", help_key = "race.day_length.help",
        value = race.day_minutes == 0 and langText("race.day_length.still") or langText("race.day_length.minutes", { n = string.format("%g", race.day_minutes) }),
        on_change = function(direction) setup.setDayLength(nextOf(DAYS, race.day_minutes, direction)) end,
    })
    local kind = kindOf(race.weather)
    table.insert(rows, {
        kind = Row.CHOICE, key = "weather", label_key = "race.weather", help_key = "race.weather.help", value_key = kind and kind.key or "race.weather.own",
        on_change = function(direction) setup.setWeather(nextOf(KINDS, kind, direction).parts) end,
    })
    table.insert(rows, { kind = Row.ACTION, key = "own_weather", label_key = "race.weather.make", help_key = "race.weather.make.help", on_use = function() menu.open("base:weather") end })
end

menu.add("base:weather", {
    look = Look.GAME,
    background = "base:sprite_thrash_backdrop",
    title_key = "race.weather",
    size = 11,
    rows = function()
        local rows = {}
        local now = setup.race().weather
        for _, part in ipairs(PARTS) do
            table.insert(rows, {
                kind = Row.CHOICE, key = part, label_key = PART_KEYS[part], help_key = "race.weather.part.help",
                value = now[part] == 0 and langText("race.amount.none") or string.format("%.0f %%", now[part] * 100),
                on_change = function(direction)
                    now[part] = nextOf(STRENGTHS, now[part], direction)
                    setup.setWeather(now)
                end,
            })
        end
        return rows
    end,
})

return weather
