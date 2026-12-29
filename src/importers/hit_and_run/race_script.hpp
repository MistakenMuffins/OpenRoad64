// The script of the imported mod: the music, who rides, and what they say. Before it come the lists CHARACTERS, POLICE and SPEECH, which the importer writes:
// SPEECH.homer.crash is a list of { sound, seconds }.
#pragma once

constexpr const char* RACE_SCRIPT = R"lua(-- The music of the street races, on their own maps only.
local SONGS = { "hit_and_run:song_burning_rubber", "hit_and_run:song_streetracer_anthem" }

local characters = {}
for _, name in ipairs(CHARACTERS) do
    content.addRiderModel("hit_and_run:rider_" .. name, { sport = "hit_and_run:model_rider_" .. name .. "_sport", cruiser = "hit_and_run:model_rider_" .. name .. "_cruiser" })
    if SPEECH[name] then
        local function groupOf(kind) return SPEECH[name][kind] and "hit_and_run:" .. name .. "_" .. kind end
        content.addVoice("hit_and_run:voice_" .. name, { light = groupOf("light"), hard = groupOf("hard"), knocked_out = groupOf("knocked_out") })
    end
    if name ~= POLICE and name ~= options.player then characters[#characters + 1] = name end
end

-- By rider: their character, how they were in the last step, and what they are saying.
local cast = {}

local function dress(rider, name)
    rider.setModel("hit_and_run:rider_" .. name)
    if options.voices and SPEECH[name] then
        rider.setVoice("hit_and_run:voice_" .. name)
        cast[rider] = { speech = SPEECH[name], quiet_until = 0, is_on_bike = true, flight = 0 }
    end
end

-- Nobody rides twice until all have had their turn.
local function dressAll()
    local left = {}
    local function nextOne()
        if #left == 0 then
            for i, name in ipairs(characters) do left[i] = name end
        end
        return table.remove(left, random.int(#left))
    end
    for _, rider in ipairs(race.riders()) do
        if rider.control() == RiderControl.PLAYER then
            if options.player == "random" then
                dress(rider, nextOne())
            elseif options.player ~= "usual" then
                dress(rider, options.player)
            end
        elseif options.others then
            dress(rider, rider.isPolice() and POLICE or nextOne())
        end
    end
end

-- Everybody has a break after each line, else nobody could be understood.
local PAUSE = 4

local function hush(actor, seconds)
    if actor.sound then sound.stop(actor.sound) end
    actor.sound = nil
    actor.quiet_until = math.max(actor.quiet_until, race.time() + seconds)
end

-- `is_urgent`: even in the middle of another line.
local function say(rider, what, chance, is_urgent)
    local actor = rider and cast[rider]
    local lines = actor and actor.speech[what]
    if not lines or (not is_urgent and race.time() < actor.quiet_until) or random.float(1) > chance then return end
    local number = random.int(#lines)
    if lines[number] == actor.last then number = number % #lines + 1 end
    local line = lines[number]
    if actor.sound then sound.stop(actor.sound) end
    actor.last = line
    actor.sound = sound.play("hit_and_run:" .. line[1], { rider = rider })
    actor.quiet_until = race.time() + line[2] + PAUSE
end

events.onRaceStart(function()
    local number = string.match(race.track(), "^hit_and_run:map_level_%d+_race_(%d+)$")
    if number then
        music.play(SONGS[(tonumber(number) - 1) % #SONGS + 1])
    end
    if number or options.everywhere then dressAll() end
end)

-- The game cries out for whoever is hit, with the voice from above.
events.onBlow(function(blow)
    local actor = cast[blow.rider]
    if actor then hush(actor, 2) end
end)
events.onHit(function(attacker, victim)
    if cast[victim] then cast[victim].is_knocked_down = true end
    if attacker ~= victim then say(attacker, "downs", 0.8) end
end)
events.onPersonHit(function(event) say(event.rider, "hits_person", 0.7) end)
events.onChaseStart(function(event) say(event.police, "passes", 1) end)
events.onFinish(function(rider) say(rider, (rider.place() or 99) <= 3 and "wins" or "loses", 1, true) end)

local JUMP = 0.6  -- seconds in the air that are worth a word
local START = 5   -- seconds in which all are still finding their places

events.onStep(function()
    local step = 1 / race.stepsPerSecond()
    for _, rider in ipairs(race.riders()) do
        local actor = cast[rider]
        if actor then
            local is_on_bike = rider.isOnBike() or rider.seat() ~= nil
            if actor.is_on_bike and not is_on_bike and not actor.is_knocked_down then say(rider, "crash", 1, true) end
            if is_on_bike then actor.is_knocked_down = false end
            actor.is_on_bike = is_on_bike

            -- Whoever falls freely gets faster downward in every step.
            local _, _, rise = rider.velocity()
            local is_flying = is_on_bike and actor.rise and rise < actor.rise - 5 * step
            actor.flight = is_flying and actor.flight + step or 0
            actor.rise = rise
            if actor.flight > JUMP then
                say(rider, "jump", 0.6)
                actor.flight = 0
            end

            local place = rider.place()
            if rider.isRacing() and race.time() > START and place and actor.place and place ~= actor.place then
                say(rider, place < actor.place and "passes" or "passed", 0.35)
            end
            actor.place = place
        end
    end
end)
)lua";
