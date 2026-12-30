-- The weather and the time of day of the next race: a row with the usual kinds, and a page where each part of it is chosen by itself.

local choices = require("menus/choices")
local nextOf = choices.nextOf

local weather = {}

local RANDOM = { key = "race.random" }    -- before the usual kinds and times: drawn anew for each race

local function withRandom(list)
    return { RANDOM, table.unpack(list) }
end

-- In the order of the page.
local PARTS = { "rain", "snow", "fog", "fog_clouds", "clouds", "darkness", "wind", "lightning", "wet_road", "heat" }
local PART_KEYS = {
    rain = "race.weather.part.rain", snow = "race.weather.part.snow", fog = "race.weather.part.fog", fog_clouds = "race.weather.part.fog_clouds", clouds = "race.weather.part.clouds",
    darkness = "race.weather.part.darkness", wind = "race.weather.part.wind", lightning = "race.weather.part.lightning", wet_road = "race.weather.part.wet_road",
    heat = "race.weather.part.heat",
}
local STRENGTHS = { 0, 0.25, 0.5, 0.75, 1 }

-- How many minutes a whole day takes. 0: the time stands still.
local DAYS = { 0, 24, 12, 10, 6, 3 }
-- After how many minutes other weather comes. 0: never.
local WEATHER_LENGTHS = { 0, 20, 10, 5, 2 }

local function kindOf(kinds, now)
    for _, kind in ipairs(kinds) do
        local is_same = true
        for _, part in ipairs(PARTS) do
            is_same = is_same and math.abs(now[part] - kind.parts[part]) < 0.001
        end
        if is_same then
            return kind
        end
    end
end

-- The rows for the page of a race.
function weather.addRows(rows)
    local race = setup.race()
    local times, time = withRandom(setup.dayTimes()), race.is_time_random and RANDOM or nil
    for _, other in ipairs(times) do
        time = not race.is_time_random and other.sun_height == race.sun_height and other or time
    end
    table.insert(rows, {
        kind = Row.CHOICE, key = "time", label_key = "race.time", help_key = "race.time.help",
        value = time and langText(time.key) or langText("race.time.degrees", { n = string.format("%g", race.sun_height) }),
        on_change = function(direction) setup.setSunHeight(nextOf(times, time, direction).sun_height) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "day_length", label_key = "race.day_length", help_key = "race.day_length.help",
        value = race.day_minutes == 0 and langText("race.day_length.still") or langText("race.day_length.minutes", { n = string.format("%g", race.day_minutes) }),
        on_change = function(direction) setup.setDayLength(nextOf(DAYS, race.day_minutes, direction)) end,
    })
    local usual_kinds = setup.weatherKinds()
    local kinds = withRandom(usual_kinds)
    local kind = race.is_weather_random and RANDOM or kindOf(usual_kinds, race.weather)
    table.insert(rows, {
        kind = Row.CHOICE, key = "weather", label_key = "race.weather", help_key = "race.weather.help", value_key = kind and kind.key or "race.weather.own",
        on_change = function(direction) setup.setWeather(nextOf(kinds, kind, direction).parts) end,
    })
    table.insert(rows, {
        kind = Row.CHOICE, key = "weather_length", label_key = "race.weather_length", help_key = "race.weather_length.help",
        value = race.weather_minutes == 0 and langText("race.weather_length.never") or langText("race.weather_length.minutes", { n = string.format("%g", race.weather_minutes) }),
        on_change = function(direction) setup.setWeatherLength(nextOf(WEATHER_LENGTHS, race.weather_minutes, direction)) end,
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
