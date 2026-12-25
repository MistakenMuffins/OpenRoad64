# Making mods

A mod is a folder in `mods/`. It can add bikes and tracks, change existing ones, and react to what
happens in a race. The base game is a mod too (`mods/base`), so it has nothing that yours can't use.
`mods/example_fast_fists` is a small finished mod to copy from.

    mods/my_mod/
        mod.json          what it is
        main.lua          runs when the mod loads (optional)
        lang/en.json      its words, one file per language (optional)

## mod.json

    {
        "id": "my_mod",
        "version": 1,
        "name": "My Mod",
        "kind": "gameplay",
        "needs": ["base"]
    }

| Entry | What |
|---|---|
| `id` | Small letters, digits and `_`, at most 32. No two mods can have the same |
| `version` | A whole number from 1. Raise it with every release |
| `name` | What players see |
| `kind` | `gameplay` (the default) changes the race, so every player in it needs the mod. `visual` is only for this player: it can look at the race but not change it |
| `needs` | Mods that must load before yours, such as one whose bikes you change. Optional |

`base` always loads first, then what a mod needs, otherwise by ID.

Files can be `.lua`, `.json`, `.txt`, `.md`, `.png`, `.jpg`, `.ogg`, `.wav` and `.glb`. Names of files
and folders have only small letters, digits, `_` and `-`. Text is saved as UTF-8. Other files and
links are left out, and the game says which. A mod can be sent to another player if it is at most
32 MB in all.

## A first script

    content.addBike("my_mod:chopper", { name_key = "my_mod.bike.chopper", like = "base:bike_dumoto_500", mass = 250 })

    events.onHit(function(attacker, victim)
        victim.addDamage(5)
        log(attacker.name(), "hit", victim.name())
    end)

    events.onRaceStart(function()
        sky.setWeather(Weather.RAIN)
        race.addRider({ name = "Bo", bike = "my_mod:chopper" })
    end)

`main.lua` itself runs once, while the mod loads. That is the time to add content and to say which
events you want. The functions you give to `events` run during a race, on the host only; the other
players are told the result. Each function works only at its time, and says so otherwise.

## Every function

*Loading*: while `main.lua` runs. *Race*: inside an event. A dot and a colon both work:
`rider.addDamage(20)` and `rider:addDamage(20)`.

| Function | When | What |
|---|---|---|
| `race.addRider({ name =, bike =, control = })` | Race | Adds a rider at the back and returns it. Without `bike` it gets the first bike there is, without `control` it is `RiderControl.COMPUTER` |
| `race.riders()` | Race | A list of all riders |
| `race.track()` | Race | The track's ID |
| `race.isRunning()` | Always | `false` while loading |
| `race.step()` | Race | Steps since the race began |
| `race.stepsPerSecond()` | Race | How many steps a second has: 17, 20, 25, 30 or 60, the same for the whole race. The host chooses it |
| `race.change(track)` | Race | Goes to another track, after this step |
| `race.exit()` | Race | Ends the race, after this step |
| `rider.name()` | Race | |
| `rider.bike()` | Race | The bike's ID |
| `rider.health()` | Race | What is left of the bike, from 0 to 100. At 0 the next crash is the end of the race |
| `rider.setHealth(health)` | Race | From 0 to 100; more or less is cut off. A rider you have just added has his bike, and health, from the next step on |
| `rider.addDamage(amount)` | Race | Takes health away |
| `rider.score()` | Race | |
| `rider.addScore(amount)` | Race | Less than 0 takes score away; it stops at 0 |
| `rider.place()` | Race | From 1, or `nil` as long as there is none |
| `rider.isInRace()` | Race | `false` once the rider has left. Then every other function of the rider is an error |
| `sky.changeSun({ height = })` | Race | Degrees above the horizon, -90 to 90 |
| `sky.sunHeight()` | Race | |
| `sky.setWeather(weather)` | Race | `Weather.CLEAR`, `Weather.RAIN` or `Weather.SNOW` |
| `sky.weather()` | Race | |
| `content.addBike(id, { name_key =, like =, mass =, max_torque =, max_rpm =, max_braking_torque = })` | Loading | The ID begins with your mod's: `my_mod:chopper`. `name_key` is needed. A bike has over a hundred values that fit together, so a new one is a copy of the bike in `like` (without it, of the first one) in how it looks and rides, but for what you name: `mass` in kg, torques in Nm |
| `content.changeBike(id, { ... })` | Loading | Changes any mod's bike; what you leave out stays |
| `content.bike(id)` | Always | A copy of its values: `content.bike("base:bike_dumoto_500").mass` |
| `content.bikes()` | Always | A list of all IDs |
| `content.addTrack(id, { name_key =, like = })` | Loading | A track that goes the same way as the one in `like`. Ways of your own come later |
| `content.changeTrack(id, { ... })` | Loading | |
| `content.track(id)` | Always | `name_key`, and `length` in metres |
| `content.tracks()` | Always | |
| `events.onRaceStart(function() end)` | Loading | When a race begins |
| `events.onStep(function() end)` | Loading | In every step of the race, so keep it short |
| `events.onHit(function(attacker, victim) end)` | Loading | When `attacker` makes `victim` crash. `attacker` can be `nil` |
| `events.onFinish(function(rider) end)` | Loading | |
| `shared.my_name = value` | Race | A value that every player's game knows, see below |
| `random.int(count)` | Race | A whole number from 1 to `count`: `riders[random.int(#riders)]` |
| `random.float(max)` | Race | From 0 to `max` |
| `log(...)` | Always | A line in the log. `print` is the same |
| `print(...)` | Always | |
| `langText(key, { name = value })` | Loading | The words for a key, in this player's language. Not in events, see below |
| `require(file)` | Always | Runs another file of your mod once and returns what it returned: `require("ai/chase")` for `ai/chase.lua` |

Choices such as the weather are always written with their name, `Weather.RAIN`. A misspelt one is an
error, and so is a misspelt function or option.

## Shared values

    shared.score_multiplier = 2

This is a value called `my_mod:score_multiplier`, and every player's game gets it. It is `true`,
`false`, a number, or a text of at most 16384 bytes; `nil` removes it. You can read another mod's
with `shared["other_mod:laps"]`, but only that mod can set it. One that was never set is `nil`.
Shared values stay when the next race begins, so set yours in `events.onRaceStart`.

## Words

`lang/en.json` has the English words, `lang/de.json` the German ones and so on:

    { "my_mod.bike.chopper": "Chopper" }

In a script use the key and not the words, as each player may have another language. That is also why
`langText` is an error in events: they run on the host, for everyone.

## When something is wrong

The log has the file, the line and the calls that led there, at the moment it happens:

    my_mod/main.lua:4: race has no 'addRidder'

A mistake while loading stops the race from starting. One in an event only ends that call; the race
and the other mods go on. If it happens in every step, only the 1st, 2nd, 4th, 8th... are logged.

## Limits

Scripts come from strangers, so they can't reach files, the system, the clock or the internet. Of
Lua 5.4 there is `string`, `table`, `math`, `utf8` and the usual basic functions, without
`coroutine`, `xpcall`, `load`, `math.random` (use `random`) and `__gc`. These tables can't be changed.

- An event may take some 5 million Lua instructions, and never more than about a second. After three
  events that ran too long or out of memory, a mod's events are off until the mods load again.
- 64 MB of memory for each mod, 1 MB for a single text.
- `pairs` goes through a table in no fixed order if its keys are tables, such as riders. Use lists and
  `ipairs` for whatever changes the race, so that the same race goes the same way twice.
- Your variables are your own: two mods can use the same names. Only `shared` is seen by others.
