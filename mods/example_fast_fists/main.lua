-- Fast Fists: the more often you hit in a race, the harder you hit.
-- An example to learn from. docs/modding.md explains every function used here.

-- 1. What we add. This part runs while the mod loads, before any race.
-- IDs begin with the mod's own ID. The name is a key: the words are in lang/en.json.
content.addBike("example_fast_fists:brawler", {
    name_key = "example_fast_fists.bike.brawler",
    like = "base:bike_dumoto_500",  -- it is that bike, but for what comes now
    max_torque = 90,
})

local EXTRA_DAMAGE = 2  -- for each hit before this one
local MAX_EXTRA_DAMAGE = 10

local hits = {}  -- how often each rider has hit somebody: hits[rider]

-- 2. What we do during a race. The game calls these functions when something happens.
events.onRaceStart(function()
    hits = {}
    -- A shared value: every player's game knows it. Its full name is
    -- "example_fast_fists:most_hits", so it can't clash with another mod's.
    shared.most_hits = 0
    race.addRider({ name = "Knuckles", bike = "example_fast_fists:brawler", control = RiderControl.COMPUTER })
end)

events.onHit(function(attacker, victim)
    local before = hits[attacker] or 0
    hits[attacker] = before + 1

    victim.addDamage(math.min(before * EXTRA_DAMAGE, MAX_EXTRA_DAMAGE))
    attacker.addScore(10)

    if hits[attacker] > shared.most_hits then
        shared.most_hits = hits[attacker]
        log(attacker.name(), "leads with", shared.most_hits, "hits")
    end
end)
