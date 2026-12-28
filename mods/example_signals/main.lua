-- Signals: traffic lights that change, crossings and barricades that blink, road arrows that shine.
-- An example to learn from. The game knows where these lamps are, but never switches one on: all of that is here.

local GREEN_SECONDS, AMBER_SECONDS = 7, 2
local HALF = GREEN_SECONDS + AMBER_SECONDS  -- then it is the other road's turn
local SAME_JUNCTION = 60                    -- metres
local COLORS = { LightKind.RED, LightKind.AMBER, LightKind.GREEN }

local traffic_lights = {}  -- { thing =, offset = seconds, color = the one that is on }
local is_on = {}           -- the signals that are switched for all things at once

-- The lights of a junction belong together: those along one road are green while those along the other are red.
local function findTrafficLights()
    traffic_lights = {}
    local junctions = {}
    for _, model in ipairs({ "base:model_traffic_light_arm", "base:model_traffic_light_arm_double", "base:model_traffic_light_pole" }) do
        for _, thing in ipairs(race.things(model)) do
            local junction
            for _, other in ipairs(junctions) do
                if math.abs(other.x - thing.x) < SAME_JUNCTION and math.abs(other.y - thing.y) < SAME_JUNCTION then
                    junction = other
                end
            end
            if not junction then
                junction = { x = thing.x, y = thing.y, heading = thing.heading, offset = random.float(2 * HALF) }
                junctions[#junctions + 1] = junction
            end
            local is_same_road = (thing.heading - junction.heading + 45) % 180 < 90
            traffic_lights[#traffic_lights + 1] = { thing = thing, offset = junction.offset + (is_same_road and 0 or HALF) }
        end
    end
end

local function colorAt(seconds)
    seconds = seconds % (2 * HALF)
    return seconds < GREEN_SECONDS and LightKind.GREEN or seconds < HALF and LightKind.AMBER or LightKind.RED
end

-- For all things. Only what changes is sent to the other players, so we only switch then.
local function setAll(kind, on)
    if is_on[kind] ~= on then
        is_on[kind] = on
        race.setSignal(kind, on)
    end
end

events.onRaceStart(function()
    is_on = {}
    findTrafficLights()
    setAll(LightKind.ARROW, true)
end)

events.onStep(function()
    local now = race.clock()
    for _, light in ipairs(traffic_lights) do
        local color = colorAt(now + light.offset)
        if light.color ~= color then
            light.color = color
            for _, each in ipairs(COLORS) do
                race.setSignal(each, each == color, light.thing)
            end
        end
    end
    local is_left = now % 1.2 < 0.6
    setAll(LightKind.CROSSING_LEFT, is_left)
    setAll(LightKind.CROSSING_RIGHT, not is_left)
    setAll(LightKind.WARNING, now % 0.9 < 0.45)
end)
