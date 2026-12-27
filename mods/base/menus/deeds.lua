-- What everybody has done in this race, for the statistics after it, and what the pages after a race have to know of it.
-- Counted as the original counts it.

local deeds = {
    busted_by_woman = false,  -- the player at this PC, by a policewoman
    has_seen_end = false,     -- the race's end has been shown, and heard
}
local counts = {}

local function count(rider, name)
    if rider then
        counts[rider] = counts[rider] or {}
        counts[rider][name] = (counts[rider][name] or 0) + 1
    end
end

local function isCop(rider) return rider ~= nil and rider.gang() == Gang.COPS end

local COUNT = {
    [RideEvent.BLOW] = function(event)
        count(event.other, "hits")
        count(event.rider, "was_hit")
        if isCop(event.rider) then
            count(event.other, "cops_hit")
        end
        if isCop(event.other) then
            count(event.rider, "hit_by_cops")
        end
    end,
    [RideEvent.KNOCKED_OUT] = function(event)
        count(event.other, "accidents")
        if event.move and isCop(event.rider) then  -- with a blow, not by running into them
            count(event.other, "cops_crashed")
        end
    end,
    [RideEvent.CRASH] = function(event)
        count(event.other, "accidents")
        if isCop(event.rider) then
            count(event.other, "cops_crashed")
        end
    end,
    [RideEvent.WEAPON_STOLEN] = function(event)
        count(event.other, "stolen")
        count(event.rider, "lost")
    end,
    [RideEvent.STUNNED] = function(event) count(event.rider, "stunned") end,
    [RideEvent.BLOW_ON_THING] = function(event)
        if event.is_vehicle then
            count(event.rider, "vehicles_hit")
        end
    end,
    [RideEvent.BUSTED] = function(event)
        if event.other and event.rider == race.ownRiders()[1] then
            deeds.busted_by_woman = event.other.isWoman()
        end
    end,
}

events.onRide(function(event)
    local countIt = COUNT[event.kind]
    if countIt then
        countIt(event)
    end
end)

events.onRaceStart(function()
    counts = {}
    deeds.busted_by_woman = false
    deeds.has_seen_end = false
end)

function deeds.of(rider, name)
    if name == "people_hit" then
        return rider.peopleHit()
    end
    return counts[rider] and counts[rider][name] or 0
end

-- Who has done it most often, and how often. Of several the first one.
function deeds.most(name)
    local best, most = nil, 0
    for _, rider in ipairs(race.riders()) do
        local number = deeds.of(rider, name)
        if number > most then
            best, most = rider, number
        end
    end
    return best, most
end

-- What is heard on the page of a player who is out, once. Whoever rides with others has heard it with the results.
function deeds.hearOut(is_busted)
    if not deeds.has_seen_end then
        deeds.has_seen_end = true
        sound.play(not is_busted and "wrecked" or deeds.busted_by_woman and "busted_by_woman" or "busted_by_man")
    end
end

return deeds
