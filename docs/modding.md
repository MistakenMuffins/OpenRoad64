# Making mods

A mod is a folder in `mods/`, beside the program. It can add bikes and tracks, change existing ones, and react to what
happens in a race. The base game is a mod too (`mods/base`), so it has nothing that yours can't use.
`mods/example_fast_fists` is a small finished mod to copy from, `mods/example_gap` one that adds to the HUD and the menus,
and `mods/example_signals` makes traffic lights and railroad crossings work.

    mods/my_mod/
        mod.json          what it is
        main.lua          runs when the mod loads (optional)
        ui.lua            what a player sees: HUD, menus and drawings (optional)
        lang/en.json      its words, one file per language (optional)

## Your first mod in five minutes

1. Make the folder `mods/my_mod`, beside the others there, and put two text files into it. `mod.json`:

        { "id": "my_mod", "version": 1, "name": "My Mod", "needs": ["base"] }

   and `main.lua`:

        events.onRaceStart(function()
            for _, rider in ipairs(race.riders()) do
                rider.giveWeapon(Weapon.CHAIN)
            end
            log("everybody has a chain")
        end)

2. Start the program. Settings, Mods lists "My Mod": it is on, and if something is wrong with it, it says what.
3. Start a race: everybody has a chain in his hand.
4. The newest file in the folder `logs`, beside the program, has your line "everybody has a chain". Mistakes stand there too, with the
   file, the line and the reason. Look there first whenever nothing happens, see [When something is wrong](#when-something-is-wrong).

The program reads the files of all mods when it starts, and again when you leave the World Editor or the Animation Maker. So start it again after each change: a new
race, or switching the mod off and on, isn't enough.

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
| `kind` | `gameplay` (the default) changes the race, so every player in it needs the mod. `visual` is only for this player: it can look at the race but not change it. Of a visual mod only `ui.lua` runs, never `main.lua` |
| `shared` | `false`: the mod stays on this PC. It isn't used in online games, can't be packed into one file, and a replay only remembers its name, so it needs the mod to be there. For mods with things that aren't yours to give away, such as those that an importer makes. Optional |
| `needs` | Mods that must load before yours, such as one whose bikes you change. A gameplay mod can only need gameplay mods. Optional |
| `works_with` | Mods that load before yours if they are there, for one that adds something to them but also goes without. Optional |
| `replaces` | Your models, animations, sounds, songs and effects in the place of the game's: `{ "base:model_car_taxi": "my_mod:model_taxi" }`, see [Replacing the game's own](#replacing-the-games-own). Optional |
| `sound_groups` | Sounds that you add to groups, of which one is heard by chance, see [Groups of sounds](#groups-of-sounds). Optional |
| `songs` | Songs of yours that play in turn with the game's: `["my_mod:song_night_ride"]`. Optional |
| `options` | What players can set, see "Options". Optional |
| `inputs` | Keys and buttons for your mod, see "Controls". Only for gameplay mods. Optional |

`base` always loads first, then what a mod needs or works with, otherwise in the order of the player's list. If mods name each other in
`works_with`, in a circle, that list decides among them. If two mods replace the same thing, the last one wins.

Files can be `.lua`, `.json`, `.txt`, `.md`, `.png`, `.jpg`, `.ogg`, `.wav` and `.glb`. Names of files
and folders have only small letters, digits, `_` and `-`. Text is saved as UTF-8. Other files and
links are left out, and the game says which. A mod can be sent to another player if it is at most
32 MB in all.

## One file for others

While you make a mod it is a folder. To give it to others, choose your mod in the launcher (Settings, Mods) and then "Pack into
one file": you get `packed_mods/my_mod.or64mod`. Others put that file into their `mods` folder as it is, and that's all.

It is a ZIP file whose contents aren't compressed: `mod.json` and everything else as in the folder. So most programs for ZIP
files can open it, and make one too with their compression set to "store". The same rules hold for names and kinds of files. A
file that is damaged, compressed, has a name twice, or one that leads out of it, such as `../x`, isn't loaded at all, and the log
says why. If a folder and a file are the same mod, the folder is used. The World Editor shows the world of a packed mod but
changes none: for that you need its folder.

## The list of mods

The launcher shows all mods under Settings, Mods: which are on, their versions, and what is wrong with one that can't be used.
Off and On beside its name switch a mod. Choose its name for its page: there are its options and controls, and it can be loaded earlier or later. New mods come last and are on.
What the player has chosen is kept in `mod_settings.json` beside the settings and never in the mod, so a new version keeps it.

## Mods online

Everybody in a race needs the host's gameplay mods, in the same version and with exactly the same files: a mod with one changed file counts as another one, also if its `version` is the same. A player who has them but has switched them off gets them
for that race. If one is missing he can't join, and is told its name and version. The host can change that (Settings, Online, "Allow downloads of
mods not present for joiners"): then the game asks whoever joins, and gets the missing ones from the host if he says yes. Visual mods
are never needed, and everybody keeps his own.

## A first script

    content.addBike("my_mod:chopper", { name_key = "my_mod.bike.chopper", like = "base:bike_dumoto_500", mass = 250 })

    events.onHit(function(attacker, victim)
        victim.addDamage(5)
        log(attacker.name(), "hit", victim.name())
    end)

    events.onRaceStart(function()
        sky.setWeather({ rain = 1 })
        race.addRider({ name = "Bo", bike = "my_mod:chopper" })
    end)

`main.lua` itself runs once, while the mod loads. That is the time to add content and to say which
events you want. The functions you give to `events` run during a race, on this PC if nobody else is in it, and online on the host only; the other
players are told the result. Each function works only at its time, and says so otherwise.

`main.lua` loads anew for each race that is ridden offline, but not when the player restarts one or a mod calls `race.change`. Online it loads once, when the host opens the game, and stays for all races until he closes it. So set what belongs to one race in `events.onRaceStart`. `ui.lua`
loads when the program starts, and again when other mods are in use, as after joining somebody, or when the player has changed an option of a mod (after the race, if he did it during one). Its variables begin anew then. The other files of your mod, such as
`require("ai/chase")`, load with whichever of the two asks for them.

## Every function

*Loading*: while `main.lua` runs. *Race*: inside an event; in `ui.lua`, whenever there is a race. What changes the race, or
draws random numbers, only works in `main.lua`. Riders, people, vehicles
and objects are only good in the race that you got them in, so don't keep them for the next one. A dot and a colon both work:
`rider.addDamage(20)` and `rider:addDamage(20)`.

Where a function takes a place, that is `{ x =, y =, z = }`, or a rider, a person, a vehicle or an object: then it is where that one is. The
distances of `race.vehiclesNear`, `race.peopleNear`, `race.objectsNear` and `race.thingsNear` are straight ones, height included, to the middle
of a vehicle or of a person's body, as `person.position()` gives it, and to the foot of an object or a thing: a long truck beside you may be 8 metres away.

In `ui.lua` there are only these events: `onRaceStart`, `onRaceEnd`, `onRide`, and `on` for those of other mods. `main.lua` has all others,
and not `onRaceEnd` and `onRide`.

| Function | When | What |
|---|---|---|
| `race.addRider({ name =, bike =, control =, profile =, x =, y =, z =, heading =, speed =, in_race = })` | Race | Adds a rider and returns them: at the back, or where you say, see [Riders beside the race](#riders-beside-the-race). `name` is needed unless there is a `profile`, and has 1 to 64 bytes. Without `bike` it gets the profile's, or else the first bike there is, without `control` it is `RiderControl.COMPUTER`. `profile` is one of `content.riders()`: its name, bike, clothes and way of riding, but for what you name yourself. |
| `race.riders()` | Race | A list of all riders |
| `race.track()` | Race | The track's ID |
| `race.isRunning()` | Always | `false` while loading, and in `ui.lua` whenever there is no race |
| `race.riderCount()` | Race | |
| `race.results()` | Race | A list of all riders: who has finished by time, then the others as they are on the road, and last who is out. In the modes with points (`PED_HUNT`, `TAG`, `DEATHMATCH`) by those; of several with as many, whoever had them first comes first. The computer's police are left out. In `COP` the players come first, by whom they caught, and then those they were after |
| `race.ownRiders()` | Only `ui.lua` | A list of the riders of the players at this PC |
| `race.phase()` | Race | `RacePhase.COUNTDOWN`, `RACING` or `OVER` |
| `race.time()` | Race | Seconds since the start |
| `race.clock()` | Race | Seconds, but it runs from the countdown on |
| `race.countdown()` | Race | 3, 2, 1, then 0 for a moment after the start, else `nil` |
| `race.mode()` | Race | `GameMode.THRASH`, `ONE_LAP`, `THREE_LAPS`, `SEVEN_LAPS`, `PED_HUNT`, `DEATHMATCH`, `TAG`, `COP` or `FREE_ROAM`, see [Free roam](#free-roam) |
| `race.isBigGame()` | Race | Whether this race belongs to the Big Game |
| `race.level()` | Race | `RaceLevel.LEVEL_1` to `LEVEL_5`, `SCOOTER`, `INSANITY` or `COP` |
| `race.laps()` | Race | How many the race has; 1 where the track isn't a circuit, and in `GameMode.DEATHMATCH` and `TAG`, which go round and round without a finish |
| `race.isCircuit()` | Race | Always `false` in `GameMode.FREE_ROAM` |
| `race.timeText(seconds)` | Always | `"1:23.45"` |
| `race.step()` | Race | Steps since the race began |
| `race.stepsPerSecond()` | Race | How many steps a second has: 17, 20, 25, 30, 40, 50 or 60, the same for the whole race. The host chooses it |
| `race.setTimeSpeed(speed)` | Race | Slow motion for everybody, from 0.05 to 4: with 0.25 four seconds go by for each second of the race. The race itself goes exactly as it would have, times in it too, and the effects sound deeper. It stays until you set it to 1 again, or the next race begins. Online each change costs a moment in which the players' PCs find the host's pace again, so go there in one go; alone it can also glide, a little in every step |
| `race.timeSpeed()` | Race | |
| `race.change(track)` | Race | Goes to another track, after this step |
| `race.exit()` | Race | Ends the race, after this step |
| `race.pickups()` | Race | What lies on the road to be picked up: a list of `{ kind, x, y, z }`, `kind` a `Pickup` such as `Pickup.REPAIR`, `DOUBLE_DAMAGE`, `QUAD_DAMAGE` or a weapon like `Pickup.CHAIN` |
| `race.addPickup(kind, x, y, z)` | Race | One more, in metres. The original has them a metre above the ground |
| `race.clearPickups()` | Race | Takes all of them away |
| `sound.play(id, { rider =, vehicle =, object =, at =, volume =, pitch =, range =, loop = })` | Race | Plays a sound for everybody and returns its number, see [Sounds, music and effects](#sounds-music-and-effects) |
| `sound.stop(number)` | Race | Also one that has ended: then nothing happens. So it is with the next two |
| `sound.setVolume(number, volume)` | Race | While it goes on. Only for those with `loop = true` |
| `sound.setPitch(number, semitones)` | Race | The same |
| `music.play(id)` | Race | This song over and over for everybody, until the race ends or `music.playUsual()` |
| `music.playUsual()` | Race | Back to all songs in turn |
| `music.song()` | Only `ui.lua` | The ID of the song that this player hears, or `nil` |
| `music.next()` | Only `ui.lua` | Goes on to the next one |
| `effects.play(id, { rider =, vehicle =, object =, at =, position =, size =, loop = })` | Race | Shows an effect to everybody and returns its number |
| `effects.stop(number)` | Race | What flies already still ends as it would have |
| `marks.add({ x =, y =, z =, heading =, size =, front = })` | Race | One tire mark on the ground, for everybody. See [Tire marks](#tire-marks) |
| `marks.start({ rider =, vehicle =, rear =, front = })` | Race | From now on these wheels leave marks wherever they touch the ground. Returns its number |
| `marks.stop(number)` | Race | They only leave them when they slide, as usual |
| `race.setEverybodysPower(kind)` | Race | A `PowerUp` for all riders, until it is changed |
| `race.everybodysPower()` | Race | `PowerUp.QUAD_DAMAGE` in `GameMode.TAG` |
| `rider.name()` | Race | |
| `rider.bike()` | Race | The bike's ID |
| `rider.control()` | Race | `RiderControl.PLAYER` or `COMPUTER`: who rides for them |
| `rider.setControl(control)` | Race | `RiderControl.COMPUTER`: the computer rides from now on, also for a player. `PLAYER` gives them back; a rider that has no player then only rolls on. Online, a player who comes back after a lost connection rides again by themselves |
| `rider.gang()` | Race | A `Gang`: `UNKNOWN`, `THRASHERS`, `THRASHERS_2`, `RUMBLERS`, `RUMBLERS_2`, `SOLO_THRASHER_BIKE`, `SOLO_RUMBLER_BIKE`, `COPS` or `NONE` |
| `rider.profile()` | Race | The ID in `content.riders()`, or `nil` for whoever has none, such as players |
| `rider.setProfile(id)` | Race | Gives them the styles and the gang of that rider. Name, bike and clothes stay |
| `rider.styles()` | Race | `{ drive, fight, pace }`: the IDs of their styles |
| `rider.setStyles({ drive =, fight =, pace = })` | Race | Changes those that you name. They only matter while the computer rides, see "The computer's riders" |
| `rider.health()` | Race | What is left of the bike, from 0 to 100. At 0 the next crash is the end of the race |
| `rider.maxHealth()` | Race | 100 |
| `rider.bodyHealth()` | Race | The rider's own health, in points |
| `rider.maxBodyHealth()` | Race | |
| `rider.setHealth(health)` | Race | From 0 to 100; more or less is cut off. A rider you have just added has his bike, and health, from the next step on |
| `rider.addDamage(amount)` | Race | Takes health away |
| `rider.setBodyHealth(health)` | Race | From 0 to `maxBodyHealth()`. At 0 he falls off |
| `rider.giveWeapon(weapon)` | Race | One more of `Weapon.SPIKED_CLUB`, `LEAD_PIPE`, `BASEBALL_BAT`, `BATON`, `HAMMER`, `POOL_CUE`, `PIPE_WRENCH`, `BANANA`, `CATTLE_PROD`, `TAZER`, `MACE_SPRAY`, `NUNCHAKU` or `CHAIN`, and he has it in his hand. `false` if he has four of them already. Bikes lose their weapons at the start of a race, so give them in `events.onRaceStart` or later |
| `rider.takeWeapon(weapon)` | Race | One less. `false` if he had none |
| `rider.selectWeapon(weapon)` | Race | Which one he strikes with; `Weapon.HANDS` for his fists. `false` if he doesn't have it |
| `rider.weapon()` | Race | The one that he strikes with |
| `rider.weapons()` | Race | How many he carries of each: `rider.weapons()[Weapon.CHAIN]`, `nil` for none |
| `race.removeRider(rider)` | Race | They are gone at once. Not for players, and for the police there is `race.removePolice` |
| `rider.isBesideRace()` | Race | Whether a mod has added them with `in_race = false` |
| `rider.setValues({ grip =, power =, top_speed =, gravity =, damage_taken =, damage_dealt = })` | Race | Changes how they ride and fight, see [Values of a rider](#values-of-a-rider). Only what you name |
| `rider.values()` | Race | A copy of all six |
| `rider.putBack()` | Race | They are put back on the road, as after a crash, as soon as there is room. Gives whether they will be: not before the start, nor if they are out or have finished |
| `rider.finish()` | Race | They have finished, with the next step and wherever they are. `false` if they aren't racing, and always in `GameMode.FREE_ROAM` |
| `rider.bust()` | Race | They fall and are out of the race, as when the police catch them. `false` if they aren't racing |
| `save.get(name)` | Race; in `ui.lua` Always | What your mod has saved under that name, or `nil`. See [Saving](#saving) |
| `save.set(name, value)` | Race; in `ui.lua` Always | Saves it. `nil` takes it away |
| `save.keys()` | Race; in `ui.lua` Always | A list of all names under which something is saved |
| `rider.givePowerUp(kind, seconds)` | Race | `PowerUp.DOUBLE_DAMAGE`, `QUAD_DAMAGE` or `NONE` |
| `rider.attach(id)` | Race | Puts an attachment on him or his bike, see "Hats, plates and other attachments". `true` if he has it now, `false` if he has 16 already |
| `rider.detach(id)` | Race | Takes it off. `false` if he didn't have it |
| `rider.attachments()` | Race | A list of the IDs that he has, his bike's included |
| `rider.setModel(id)` | Race | He looks like this from now on: a model of `content.addRiderModel`, see [A model for one rider](#a-model-for-one-rider). `nil` gives him his own again |
| `rider.model()` | Race | Its ID, or `nil` if he looks as usual |
| `rider.setVoice(id)` | Race | He cries with this voice of `content.addVoice` from now on, see [A voice for one rider](#a-voice-for-one-rider). `nil` gives him his own again |
| `rider.voice()` | Race | Its ID, or `nil` if he sounds as usual |
| `rider.playAnimation(id)` | Race | He makes a movement of a mod, see [New animations](#new-animations). `false` if he can't now, as he lies on the ground |
| `rider.playFrom(group)` | Race | He makes one of a group, by chance. `false` if none of them fits his bike and speed |
| `rider.stopAnimation()` | Race | He goes on as usual |
| `rider.animation()` | Race | The ID of the one that he makes, or `nil` |
| `rider.powerUp()` | Race | Two values: its kind, and how many seconds are left |
| `rider.isAttacking()` | Race | Also while he only holds his arm up |
| `rider.attack()` | Race | The blow that he is making, or `nil` when `isAttacking` is `false`: a table with `side`, `weapon`, `move` and `shows_weapon`. `side` is `"left"` or `"right"`, seen from him: the hand or foot that he uses. `weapon` is what with, `Weapon.HANDS` also for kicks, whatever `rider.weapon()` has selected. `move` is an `AttackMove`, and `shows_weapon` is `true` while the weapon is seen in his hand |
| `rider.isStunned()` | Race | By a tazer or a cattle prod: he can't steer |
| `rider.isBlinded()` | Race | By mace |
| `rider.isIt()` | Race | In `GameMode.TAG`: he has to catch the others |
| `rider.position()` | Race | Three values: x, y and z in metres; z is up |
| `rider.score()` | Race | |
| `rider.addScore(amount)` | Race | Less than 0 takes score away; it stops at 0 |
| `rider.peopleHit()` | Race | How many people on foot they have knocked down or run over in this race |
| `rider.place()` | Race | From 1, or `nil` as long as there is none, and always in `GameMode.FREE_ROAM` |
| `rider.lap()` | Race | The lap he is in, from 1. Always 1 in `GameMode.TAG` and `GameMode.DEATHMATCH`, which have no finish |
| `rider.laps()` | Race | The same as `race.laps()` |
| `rider.time()` | Race | Seconds since the start; they stop for him when he has finished or is out |
| `rider.isRacing()` | Race | `false` once he has finished or is out |
| `rider.isFinished()` | Race | |
| `rider.isWrecked()` | Race | Out of the race, as his bike is beyond repair |
| `rider.isBusted()` | Race | Out of the race: the police has him |
| `rider.isPolice()` | Race | Rides for the police, and so isn't in the race: one of the computer's, or in `COP` a player. The computer's are in `race.riders()` from the start, also while they are out of sight |
| `rider.isWoman()` | Race | |
| `rider.isOnBike()` | Race | `false` also while they sit in something else |
| `rider.setPosition(x, y, z)` | Race | Puts them there at once, with their bike if they are on it. See "Moving things yourself" |
| `rider.velocity()` | Race | Three values: how fast they go along x, y and z, in metres a second |
| `rider.setVelocity(x, y, z)` | Race | They go that way from now on, with their bike if they are on it, and then on as they can: they ride, slide, fly or fall |
| `rider.heading()` | Race | Where they look, in degrees from 0 to 360: 0 is along x, 90 along y |
| `rider.setHeading(degrees)` | Race | Turns them, with their bike if they are on it. They still go where they went, so give them another velocity too |
| `rider.spin()` | Race | Three values: how fast they turn about x, y and z, in degrees a second |
| `rider.setSpin(x, y, z)` | Race | |
| `rider.fall()` | Race | They come off their bike, as after a crash. Nothing if they are off it |
| `rider.speed()` | Race | In metres a second, as the speedometer has it |
| `rider.mph()` | Race | The same in miles an hour, not rounded |
| `rider.rpm()` | Race | The engine's, as the needle shows it. At full speed a little more than `maxRpm()` |
| `rider.maxRpm()` | Race | |
| `rider.gear()` | Race | |
| `rider.distance()` | Race | Metres along the track since the start, all laps together, but in `GameMode.DEATHMATCH` and `TAG` only those of this round. 0 once he is wrecked or busted; `nil` if unknown, and in `GameMode.FREE_ROAM` |
| `rider.distanceLeft()` | Race | Metres to the finish, or `nil` where there is none. For whoever is wrecked or busted it is the whole race |
| `rider.metresBehindLeader()` | Race | Behind the first player who is still in the race, or behind the first rider if no player is. Less than 0: ahead of that one. `nil` if unknown, as for a rider added in this step |
| `rider.nearest()` | Race | Two values: the rider nearest to him on the track, and how many metres that one is ahead (less than 0: behind). `nil` if there is none |
| `rider.sign()` | Race | Two values: which way to go, `Turn.STRAIGHT`, `LEFT`, `LEFT_SHARP`, `RIGHT`, `RIGHT_SHARP` or `BACK`, and `true` if that is only the way back to the track. `nil` if there is no sign now. For the computer's riders only the road's signs are right: if the second value is `true`, the first means nothing |
| `rider.isPressed("my_mod:horn")` | Race | Whether he holds this button of a mod, see "Controls". Never of a computer rider. For your own mod's `"horn"` is enough |
| `rider.wasPressed("my_mod:horn")` | Race | The same, but only in the step in which he began to press it |
| `rider.controls()` | Race | What a player holds in this step: `{ steer =, pitch =, throttle =, buttons = }`, as `rider.setControls` takes them, so `steer` is from -1 to 1 and not only pressed or not. `nil` for a computer rider |
| `rider.enter(thing, { camera_distance =, camera_height = })` | Race | They sit in that vehicle or object from now on. The first from 1 to 500, the second from 0 to 500. `false` if that isn't possible. See "Driving and flying" |
| `rider.leave({ x =, y =, z =, heading =, speed = })` | Race | They are on their bike again, with the next step. `false` if they sit in nothing |
| `rider.seat()` | Race | Three values: the vehicle or object that they sit in, `true` if it is a vehicle that they drive, and `true` if it is a vehicle at all. `nil` if they are on their bike, and once they were told to leave |
| `rider.leaveBike()` | Race | Two objects: their body, in which they sit from now on, and their bike, which rolls on without them. `nil` if that isn't possible: they sit in something, are out, or aren't riding yet. See "A rider without the bike" |
| `rider.skin()` | Race | The number of their clothes, from 1 to 68. See "Riders and people as objects" |
| `rider.waterDepth()` | Race | How many metres his bike has sunk in water: 0.4 more in each second, and 0 again outside of it. From 0.15 on the HUD says that he is in the water, and above 0.75 he is put back on the road |
| `rider.setLights(on, kind)` | Race | The lights of their bike. On from the start, but they only shine when it is dark. `false`, or the player's own button, switches them off. With a `kind`, such as `LightKind.TAIL`, only those, see [lights](#lights-and-the-folder-objects) |
| `rider.hasLights(kind)` | Race | Whether that kind is on; without `kind` whether any lamp is |
| `rider.lights()` | Race | Where the lights of their bike are now: a list, see [Where the lights are](#where-the-lights-are) |
| `rider.pieces()` | Race | The loose pieces of their bike, such as its wheels: a list, see [Bikes in pieces](#bikes-in-pieces) |
| `rider.setHiddenPieces({ 2, 3 })` | Race | These pieces of the bike aren't drawn any more, by their numbers in that list; all others are. `nil` shows the whole bike again |
| `rider.isInRace()` | Race | `false` once the rider has left. Then every other function of the rider is an error |
| `rider.setOrders({ offset =, dodges =, speed =, most_speed =, hold =, never = })` | Race | What one of the computer's riders does instead of what they decide themselves; see "Telling riders what to do". Changes only what you name; `false` takes one back |
| `rider.orders()` | Race | A copy of what is ordered now: `dodges`, `hold`, `never`, `pressed`, and if they are set `offset`, `speed`, `most_speed` and `controls` |
| `rider.clearOrders()` | Race | Takes back everything that mods have told them, also a target, a task and `setControls`. Who rides back then turns round, and police go on with their patrol or chase |
| `rider.press(button, seconds)` | Race | They hold a `RideButton` for that long; without `seconds` for one step |
| `rider.setControls({ steer =, pitch =, throttle =, buttons = })` | Race | You ride for one of the computer's riders; see "Riding for them". `nil` instead of the table: they go on by themselves |
| `rider.wants()` | Race | What they decided themselves in the last step: `offset`, `throttle`, `brakes`, `buttons` and `target`. `nil` if they decided nothing, as before the start or during a task |
| `rider.follow(target, { distance = 15 })` | Race | They ride behind a rider, a person or a vehicle. See "Tasks for the computer's riders", also for all others down to `rider.isBackward`. Only for riders whom the computer steers |
| `rider.chase(target)` | Race | They go after that one as fast as they can, and hit a rider |
| `rider.overtake(target, { distance = 10 })` | Race | They pass that one, until they are so many metres ahead |
| `rider.flee(target, { distance = 250 })` | Race | They ride away from that one, until they are so many metres apart |
| `rider.goTo(target)` | Race | They ride to a place, or to where somebody or an object is, and stay there |
| `rider.turnRound()` | Race | They turn on the road and do what they did in the other direction |
| `rider.stop()` | Race | They stop at the right side of the road and stay there |
| `rider.patrol({ speed = 25, backward = true })` | Race | They ride calmly along the road. Both options can be left out |
| `rider.endTask()` | Race | They go back to the race, in its direction |
| `rider.task()` | Race | Three values: `RideTask.FOLLOW`, `CHASE`, `OVERTAKE`, `FLEE`, `GO_TO`, `TURN_ROUND`, `STOP`, `PATROL` or `NONE`; to whom or where, or `nil`; and whether they have done it |
| `rider.isBackward()` | Race | Whether they ride against the race, or are about to turn round for that |
| `rider.setTarget(who)` | Race | Whom a computer rider goes for: a rider, a person, a vehicle or a place `{ x =, y =, z = }`. `false`: nobody, `nil`: their own choice again. See "Whom they go for" |
| `rider.target()` | Race | Two values: whom they are after now, and `true` if a mod wants it so. The first is `false` if it is nobody on the mod's wish, and `nil` if they want to hit nobody themselves |
| `rider.ownTarget()` | Race | The rider whom they want to hit themselves, whatever target a mod has set, or `nil` |
| `rider.nearestPerson({ ahead = 100 })` | Race | The next person on their feet on the road ahead or its shoulders, so many metres away at most. Ahead is where the race goes. Three values: the person, how many metres ahead, and how many to the right (less than 0: to the left). `nil` if there is nobody. For players too |
| `rider.nearestVehicle({ ahead = 100 })` | Race | The same for the next car or truck, also a free one that is on the road |
| `race.people()` | Race | A list of everybody on foot, also those who lie there |
| `race.peopleNear(place, metres)` | Race | A list of those who are so near to a place, the nearest first |
| `race.addPerson({ x =, y =, z =, heading =, look =, walks =, runs =, stays = })` | Race | Puts somebody on the ground there and returns them. See "People at the road" |
| `person.position()` | Race | `x, y, z` in metres |
| `person.setPosition(x, y, z)` | Race | Puts them there at once. In the air they fall |
| `person.velocity()` | Race | As for riders, like the next five |
| `person.setVelocity(x, y, z)` | Race | It throws them off their feet, and they don't get up again. It is nobody's fault: no event and no points |
| `person.heading()` | Race | |
| `person.setHeading(degrees)` | Race | |
| `person.spin()` | Race | |
| `person.setSpin(x, y, z)` | Race | It throws them off their feet too |
| `person.speed()` | Race | In metres a second |
| `person.state()` | Race | `PersonState.STANDING`, `WALKING` (also while they run), `AIR` (falling) or `DOWN` |
| `person.isUpright()` | Race | `false` once they are down: they don't get up again |
| `person.health()` | Race | 0 once they are down |
| `person.look()` | Race | How they look: 1 to 21 are the people of the game, 22 to 26 the police. See "People at the road" |
| `person.setLook(look)` | Race | |
| `person.distance()` | Race | Two values: metres along the track from its start, and metres to the right of the road's middle. `nil` further than 100 m from it. It looks through the whole track, so for riders `rider.nearestPerson` is faster |
| `person.walk({ heading =, runs = })` | Race | They go that way for some seconds, and then on as they like. Without `heading` the way they look |
| `person.stand(seconds)` | Race | They stay where they are, without `seconds` for the whole race |
| `person.knockDown({ x =, y =, z = })` | Race | They fall, and it is nobody's fault: no event and no points. The values are a push in metres a second, each from -100 to 100 and 0 if it is left out; without the table it is a small one ahead |
| `person.playAnimation(id)` | Race | They make a movement of a mod, see [New animations](#new-animations). `false` if they can't now, as they are down or falling |
| `person.stopAnimation()` | Race | They go on as usual |
| `person.animation()` | Race | The ID of the one that they make, or `nil` |
| `person.remove()` | Race | They are gone at once |
| `person.isInRace()` | Race | `false` once they have left. Then every other function of the person is an error |
| `race.addPolice({ distance =, near =, ahead =, waiting =, patrol =, speed =, backward =, profile =, bike = })` | Race | One more of the computer's police comes to the road. Gives the rider, or `nil` if nobody can come there, as behind the finish. See "Police" |
| `race.removePolice(rider)` | Race | They are gone at once. The computer can bring them again somewhere else |
| `race.policeRules()` | Race | `{ most_riders, per_km, ahead, back_after, chase_seconds, most_cars, car_share, car_chase_seconds, car_speed }` of this race |
| `race.setPoliceRules({ ... })` | Race | Changes them in the middle of the race; what you leave out stays. See "Police" |
| `race.vehicles()` | Race | A list of all cars and trucks, those of the traffic and free ones. Not those that a player only sees standing far away, with the setting "Always show cars" |
| `race.vehiclesNear(place, metres)` | Race | A list of those that are so near to a place, the nearest first |
| `race.vehicleModels()` | Race | A list of the models that `race.addVehicle` knows, such as `base:model_car_taxi`, and of what mods have added with `content.addVehicle` |
| `race.addVehicle({ model =, x =, y =, z =, heading =, distance =, oncoming = })` | Race | One more car or truck. Returns it, or `nil` if `distance` is behind the end of the track. See "Free cars" |
| `race.removeVehicle(vehicle)` | Race | It is gone at once |
| `content.addVehicle(id, { model =, like =, length =, width =, height =, mass =, front = })` | Loading | A new kind of vehicle that looks like any model, for `race.addVehicle`. See "Vehicles of any model" |
| `race.groundAt(x, y, z)` | Race | Gives two values: how high the ground is there, in metres, and what it is, such as `Surface.ROAD`. Without `z` it is the highest ground, such as the bridge; with `z` the highest that isn't more than a metre above that, such as the road below the bridge, or the lowest if all of it is higher. `nil` where no ground is. See "Asking about the world" |
| `race.trackPoint(distance, side)` | Race | Gives `x, y, z, heading`: the place so many metres along the track and so many to the right of the middle of the road, less than 0 to the left, and where the race goes there, in degrees. Without `side` it is the middle. `nil` behind the end of the track; on a circuit it goes on into the next lap. The distance counts from 0, less is an error. How wide the road is can't be asked: go to the side with `race.groundAt` until the surface is no road |
| `race.trackPlace(x, y)` | Race | The other way round. Gives `distance, side` of the place on the track that is nearest, also from far away |
| `race.isWayFree(from, to)` | Race | Whether nothing stands on the straight line between two places. If something does it gives `false, x, y, z`, the nearest place where it is. See "Asking about the world" |
| `race.setTrafficMindsRiders(on)` | Race | Whether all cars brake for riders and people in their way. The original's don't |
| `rider.startChase(other)` | Race | Only for the computer's police: from now on they are after that one and nobody else. Gives whether they do: not if they have crashed or aren't out, or if the other one is out of the race |
| `rider.startChase()` | Race | Without a rider: they join the race as the usual police do, after everybody. Who patrols against the race turns round first. Gives whether they do |
| `rider.endChase()` | Race | Only for the computer's police: they are after nobody any more. Whoever patrols goes back to it, the others stop at the roadside |
| `rider.isChasing()` | Race | Whether one of the computer's police is after somebody. Not about `rider.chase`: ask `rider.task()` for that |
| `rider.chaseTarget()` | Race | Whom one of the computer's police chases, or `nil`. The usual police are after everybody: then it is the first one in the race |
| `rider.policeDuty()` | Race | What one of the computer's police does: `PoliceDuty.WAITING`, `PATROL` or `CHASE`, or `NONE` for one who isn't out or has crashed, and for everybody else |
| `rider.setSiren(on)` | Race | Only for the police, players too: `true` or `false`, and with `nil` it is as usual again |
| `rider.hasSiren()` | Race | |
| `vehicle.position()` | Race | Three values, in metres |
| `vehicle.setPosition(x, y, z)` | Race | Puts it there at once. Like `setVelocity`, `setHeading`, `setRotation` and `setSpin`, this takes a car out of the traffic by itself, see "Free cars" |
| `vehicle.velocity()` | Race | As for riders, like the next five |
| `vehicle.setVelocity(x, y, z)` | Race | |
| `vehicle.heading()` | Race | |
| `vehicle.setHeading(degrees)` | Race | |
| `vehicle.rotation()` | Race | Three values, in degrees: its heading, how far its nose is up, and how far it leans to its right |
| `vehicle.setRotation(heading, pitch, roll)` | Race | Turns it like that at once. It still goes where it went, and turns on as its spin says |
| `vehicle.spin()` | Race | |
| `vehicle.setSpin(x, y, z)` | Race | |
| `vehicle.speed()` | Race | In metres a second |
| `vehicle.distance()` | Race | Where it is along the track, in metres |
| `vehicle.model()` | Race | Such as `base:model_car_taxi`, or `nil` |
| `vehicle.kind()` | Race | `VehicleKind.CAR`, `PICKUP_TRUCK`, `TRUCK`, `POLICE_CAR` or `AMBULANCE` |
| `vehicle.isPolice()` | Race | |
| `vehicle.isOncoming()` | Race | Whether it drives against the race. Of a free one: whether it looks that way |
| `vehicle.isInRace()` | Race | `false` once it has left, as those of the traffic do when they are far from all players. Then every other function of it is an error |
| `vehicle.takeOver()` | Race | Takes it out of the traffic: it is free, and drives on along the road. See "Free cars" |
| `vehicle.giveBack()` | Race | It goes back to its lane and is one of the traffic again |
| `vehicle.isFree()` | Race | Whether a script has taken it over. `false` for the traffic of a free roam |
| `vehicle.setOrders({ offset =, speed =, most_speed =, minds_others =, minds_riders = })` | Race | Where on the road it drives, how fast, and whether it brakes for other cars and for riders. For the traffic and for free cars, see "Free cars". Changes only what you name; `false` takes `offset`, `speed` and `most_speed` back, and is a choice like `true` for the other two |
| `vehicle.orders()` | Race | A copy of what is ordered now: `minds_others`, and if they are set `minds_riders`, `offset`, `speed`, `most_speed` and `controls` |
| `vehicle.clearOrders()` | Race | Takes back everything that mods have told it, also a task and `setControls`. A free one stays free and drives along the road |
| `vehicle.drive()` | Race | It drives along the roads. Like all tasks down to `vehicle.stop` and like `vehicle.setControls`, this takes a car out of the traffic by itself |
| `vehicle.follow(target, { distance = 15 })` | Race | It drives behind a rider, a person or another vehicle |
| `vehicle.chase(target)` | Race | It goes after that one as fast as it can, and rams them |
| `vehicle.flee(target, { distance = 250 })` | Race | It drives away from that one, until they are so many metres apart |
| `vehicle.goTo(target)` | Race | It drives to a place, or to where somebody or an object is, and stops there |
| `vehicle.turnRound()` | Race | It turns on the road, and then goes on with what it did |
| `vehicle.stop()` | Race | It stops at the side of the road and stays there |
| `vehicle.endTask()` | Race | It brakes and stands where it is. For one of the traffic nothing happens |
| `vehicle.task()` | Race | Three values: a `CarTask`, such as `CarTask.CHASE`; to whom or where, or `nil`; and whether it has done it. `CarTask.NONE` for the traffic |
| `vehicle.setControls({ steer =, throttle =, brake =, reverse =, handbrake = })` | Race | You drive it. `nil` instead of the table: it goes on with its task. See "Free cars" |
| `vehicle.setValues({ grip =, steering =, power =, braking =, top_speed = })` | Race | Changes how it drives while it is free or somebody drives it, see "Values of a car". Only what you name |
| `vehicle.values()` | Race | All five in a table |
| `vehicle.honk(seconds)` | Race | It honks, without `seconds` for half a second. 0 ends it |
| `vehicle.isHonking()` | Race | |
| `vehicle.setSiren(on)` | Race | Only for police cars and ambulances: `true` or `false`, and with `nil` it is as usual again |
| `vehicle.hasSiren()` | Race | Whether it is on now |
| `vehicle.setEngineSound(on)` | Race | `false`: its engine is silent, for one of your own with `sound.play`. Horn, siren and tires go on |
| `vehicle.setLights(on, kind)` | Race | The lights of this vehicle alone, whatever `race.setVehicleLights` says. `nil`: it follows that again. See [lights](#lights-and-the-folder-objects) |
| `vehicle.hasLights(kind)` | Race | Whether that kind is on; without `kind` whether any lamp is |
| `vehicle.lights()` | Race | Where its lights are now: a list, see [Where the lights are](#where-the-lights-are) |
| `vehicle.startChase(rider)` | Race | Only for police cars: the car is after that one now. Gives whether it is: not if the rider is out of the race, or if the police's `car_chase_seconds` is 0 |
| `vehicle.endChase()` | Race | Only for police cars: it only drives along, whoever passes |
| `vehicle.isChasing()` | Race | |
| `vehicle.chaseTarget()` | Race | The rider whom it chases, or `nil` |
| `events.onPoliceSight(function(event) end)` | Loading | `event.rider` has passed one of the computer's police, `event.police`, or a police car, `event.vehicle`, within 30 metres and with `event.speed`. Once each time; not if that one is after them already |
| `events.onChaseStart(function(event) end)` | Loading | The same values: `event.police` or `event.vehicle` begins to chase `event.rider` |
| `events.onChaseEnd(function(event) end)` | Loading | The same when it is over. `event.reason` is `ChaseEnd.GAVE_UP`, `CAUGHT`, `CRASHED`, `LOST` (the rider has finished or left, or is far behind the police car, or that car itself has left the race: ask `event.vehicle.isInRace()` before you use it) or `CALLED_OFF` (by a mod) |
| `race.setVehicleLights(on)` | Race | The lights of all cars and trucks, as with `rider.setLights` |
| `race.vehicleLights()` | Race | |
| `race.setStreetLights(on)` | Race | The street lamps, and all other lights beside the roads but for the signals |
| `race.streetLights()` | Race | |
| `race.setWindowLights(on)` | Race | The windows of the buildings: about four in ten are lit |
| `race.windowLights()` | Race | |
| `race.setSignal(kind, on, thing)` | Race | Switches one kind of signal: `LightKind.RED`, `AMBER`, `GREEN`, `CROSSING_LEFT`, `CROSSING_RIGHT`, `WARNING` or `ARROW`. Without `thing` on everything that has one, else only on that one. See "Signals" |
| `race.signal(kind, thing)` | Race | Whether it is on; without `thing` the switch for all |
| `race.setThingLights(thing, on, kind)` | Race | The lights of a single thing beside the roads, such as one street lamp. `thing` is one that `race.things` or `race.thingsNear` gave. `nil`: it follows the switches for all again. See [lights](#lights-and-the-folder-objects) |
| `race.thingLights(thing, kind)` | Race | Whether that kind is on there; without `kind` whether any lamp is |
| `race.lightsOfThing(thing)` | Race | Where the lights of a single thing beside the roads are: a list, see [Where the lights are](#where-the-lights-are) |
| `race.lightsNear(place, metres)` | Race | All lights and glows that are so near to a place, a rider, a person, a vehicle or an object, the nearest first. See [Where the lights are](#where-the-lights-are) |
| `race.things(model)` | Race | What stands beside the roads and has that model, such as `base:model_traffic_light_arm`: a list of `{ number, model, x, y, z, heading }`, in metres and degrees. It goes through the whole world, so call it once, in `events.onRaceStart`. Trees and buildings are not among them |
| `race.thingsNear(place, metres)` | Race | The same for all models, but only what is so near to a place, a rider, a person, a vehicle or an object, the nearest first. It goes through the whole world too |
| `race.treesNear(place, metres)` | Race | The trees, bushes and cactuses that are so near to a place, a rider, a person, a vehicle or an object, the nearest first: a list of `{ model, x, y, z, height }`, in metres. It goes through the whole world, so ask it now and then and not for each picture |
| `race.takeThing(thing)` | Race | One that `race.things` or `race.thingsNear` gave becomes an object of yours, which stands where it stood. Nobody runs into it in its old place any more. `nil` if it is taken already, or one of the race's own signs, which can't be taken |
| `race.addObject({ model =, x =, y =, z =, heading =, scale =, solid =, loose =, skin =, pieces = })` | Race | Puts a model of the game or of a mod into the world and returns the object. See "Moving things yourself" |
| `race.removeObject(object)` | Race | It is gone at once |
| `race.objects()` | Race | A list of all objects, of every mod |
| `race.objectsNear(place, metres)` | Race | A list of those that are so near to a place, the nearest first |
| `object.position()` | Race | Three values, in metres: where its foot is |
| `object.setPosition(x, y, z)` | Race | |
| `object.velocity()` | Race | As for riders, like the next five |
| `object.setVelocity(x, y, z)` | Race | |
| `object.heading()` | Race | |
| `object.setHeading(degrees)` | Race | |
| `object.rotation()` | Race | Three values, in degrees: its heading, how far its nose is up, and how far it leans to its right |
| `object.setRotation(heading, pitch, roll)` | Race | Turns it like that at once. It still goes where it went, and turns on as its spin says |
| `object.spin()` | Race | |
| `object.setSpin(x, y, z)` | Race | |
| `object.model()` | Race | Such as `base:model_car_taxi` |
| `object.isInRace()` | Race | `false` once it is removed. Then every other function of it is an error |
| `object.isSolid()` | Race | |
| `object.setSolid(on)` | Race | `false`: everybody goes through it, unless it is loose |
| `object.isLoose()` | Race | |
| `object.setLoose(on)` | Race | `true`: it falls, bounces and rolls, and whoever hits it pushes it away |
| `object.scale()` | Race | |
| `object.gravity()` | Race | |
| `object.setGravity(times)` | Race | For a loose one, from -10 to 10: 1 is as usual, 0 lets it hover |
| `object.setScale(scale)` | Race | From 0.01 to 100 times as large as its model, also for whoever runs into it |
| `object.skin()` | Race | The number of its clothes, or `nil` |
| `object.setSkin(number)` | Race | Other clothes for a rider or somebody on foot, see "Riders and people as objects". `nil`: none |
| `object.setAnimation(id, { start =, speed =, stays = })` | Race | The animation that it plays from now on, over and over. It leaves out the first `start` seconds, is `speed` times as fast (0 to 100: at 0 it keeps still) and with `stays = true` it stays at its end. `"my_mod:walk"` is the one called `walk` in the model's own file; begin each name with your mod's. `nil`: again what the model plays by itself, see "Parts that move" |
| `object.setLights(on, kind)` | Race | The lights of this object alone, whatever `race.setStreetLights` says. `nil`: it follows that again. See [lights](#lights-and-the-folder-objects) |
| `object.hasLights(kind)` | Race | Whether that kind is on; without `kind` whether any lamp is |
| `object.lights()` | Race | Where its lights are now: a list, see [Where the lights are](#where-the-lights-are) |
| `object.pieces()` | Race | The loose pieces of its model: a list, see [Bikes in pieces](#bikes-in-pieces) |
| `object.setHiddenPieces({ 2, 3 })` | Race | As for a rider's bike |
| `object.putBack()` | Race | For one from `race.takeThing`: it is gone, and the thing stands in its old place again. `false` if it never stood there |
| `race.addZone({ name =, x =, y =, z =, radius =, height = })` | Race | One more zone for this race, as in a [world.json](#zones). `x`, `y` and `z` are the middle of its floor. At most 500 of all scripts |
| `race.removeZone(name)` | Race | Takes away all zones of scripts with that name, and says whether there was one. Those of a world.json stay |
| `sky.changeSun({ height =, rises = })` | Race | Degrees above the horizon, -90 to 90. 45 is the original's day, 10 a red evening, and below -18 it is night with a moon. Shadows and colours follow at once, for players who have the sunlight on |
| `sky.sunHeight()` | Race | |
| `sky.setDayLength(minutes)` | Race | How long a day with its night takes, up to 1440. The sun then goes down to -45 and up to 45 again; `rises = true` in `sky.changeSun` makes it morning. 0: it stands still |
| `sky.dayLength()` | Race | |
| `sky.setWeatherLength(minutes)` | Race | After so many minutes another of `setup.weatherKinds()` comes, picked at random, and takes the place of what a script has set. Up to 1440; 0: the weather stays. Counted from the start of the race |
| `sky.weatherLength()` | Race | |
| `sky.setWeather({ rain =, snow =, fog =, fog_clouds =, clouds =, darkness =, wind =, lightning =, wet_road =, heat = })` | Race | Each from 0 to 1, in any mix; what you leave out stays. It changes within some seconds. Only seen: bikes ride the same. `heat` is for hot days: from about 50 m on the picture shimmers near the ground, and roads far away mirror the sky as if they were wet. No weather of the game itself has any |
| `sky.weather()` | Race | All parts, each from 0 to 1: `sky.weather().rain` |
| `content.addBike(id, { name_key =, like =, mass =, max_torque =, max_rpm =, max_braking_torque = })` | Loading | The ID begins with your mod's: `my_mod:chopper`. `name_key` is needed. A bike has over a hundred values that fit together, so a new one is a copy of the bike in `like` (without it, of the first one) in how it looks and rides, but for what you name: `mass` in kg, torques in Nm |
| `content.changeBike(id, { ... })` | Loading | Changes any mod's bike; what you leave out stays |
| `content.bike(id)` | Always* | A copy of its values: `content.bike("base:bike_dumoto_500").mass` |
| `content.bikes()` | Always* | A list of all IDs |
| `content.addTrack(id, { name_key =, like = })` | Loading | A track that goes the same way as the one in `like`, or as the first track without it. `name_key` is needed. For a way of your own draw a road with `"race": true`, see [Roads](#roads) |
| `content.changeTrack(id, { ... })` | Loading | |
| `content.track(id)` | Always* | `name_key`, and `length` in metres |
| `content.tracks()` | Always* | |
| `content.addRider(id, { name =, second_name =, like =, level =, gang =, bike =, weapon =, drive_style =, fight_style =, pace_style = })` | Loading | Somebody whom the computer can bring to a race; see "The computer's riders". `name` is needed; `second_name` is what they are called if the computer brings them into the same race a second time |
| `content.changeRider(id, { ... })` | Loading | |
| `content.rider(id)` | Always* | A copy of these values |
| `content.riders()` | Always* | A list of all IDs |
| `content.addDriveStyle(id, { like =, ... })` | Loading | How somebody steers and brakes |
| `content.changeDriveStyle(id, { ... })` | Loading | |
| `content.driveStyle(id)` | Always* | A copy of its values |
| `content.driveStyles()` | Always* | |
| `content.addFightStyle(id, { like =, ... })` | Loading | Whom somebody wants to hit, and how often |
| `content.changeFightStyle(id, { ... })` | Loading | |
| `content.fightStyle(id)` | Always* | A copy of its values |
| `content.fightStyles()` | Always* | |
| `content.addPaceStyle(id, { like =, ... })` | Loading | How fast somebody rides, and how they keep to the players |
| `content.changePaceStyle(id, { ... })` | Loading | |
| `content.paceStyle(id)` | Always* | A copy of its values |
| `content.paceStyles()` | Always* | |
| `content.addAttachment(id, { model =, on =, place =, position =, turn =, scale =, for_everybody =, skin =, animation = })` | Loading | Something to wear, or for a bike; see "Hats, plates and other attachments". `model`, `on` and `place` are needed |
| `content.attachment(id)` | Always* | A copy of `model`, `on`, `place`, `scale` and `for_everybody` |
| `content.attachments()` | Always* | A list of all IDs |
| `content.addRiderModel(id, { sport =, cruiser = })` | Loading | A model that `rider.setModel` can give to a rider, see [A model for one rider](#a-model-for-one-rider). `cruiser`: another one for cruisers. At most 64 |
| `content.riderModels()` | Always* | A list of all IDs |
| `content.addVoice(id, { light =, hard =, knocked_out = })` | Loading | A voice that `rider.setVoice` can give to a rider: a group of sounds for each, see [A voice for one rider](#a-voice-for-one-rider). At most 256 |
| `content.voices()` | Always* | A list of all IDs |
| `content.addAnimation(id, { animation =, cruiser = })` | Loading | A new movement for riders, from a `.glb` or a `.json` in `anims`, see [New animations](#new-animations). `cruiser`: another file for riders on cruisers |
| `content.animations()` | Always* | A list of the IDs of all that mods have added |
| `content.addToGroup(group, id, { weight =, seat =, min_speed =, max_speed = })` | Loading | Puts an animation into a group, of which one is picked by chance. The options can be left out |
| `content.setPlace(model, place, { from =, position =, turn = })` | Loading | Adds a place to one bike or rider, or moves one |
| `content.addLight(id, kind, { position = { x =, y =, z = }, glow =, turn =, halo =, color = { red =, green =, blue = }, direction = { x =, y =, z = }, reach =, angle =, seconds =, intensity = })` | Loading | A light on a bike, `base:bike_dumoto_500`, or on everything with a model, `base:model_car_taxi`. `kind`: `LightKind.HEAD`, `TAIL`, `STREET`, `LANTERN` or `GLOW`, which only glows and lights nothing, `BLINKER`, a police light that blinks by day too, `SPOT`, which shines the way that `direction` says, or one of the signals. `glow`: how large the glow is, 1 is usual, 0 none and 20 the most. `turn`: so many degrees further to the left it shines, 0 is usual. `halo`: how large the round shine is that makes it stand out from far away, 1 is usual, 0 none and 6 the most; without it a light whose `glow` is 0 has none, nor have the head and tail lamps of a bike. `color`: each from 0 to 1, such as `{ red = 1 }`; without it the light has the colour of its kind. For a `SPOT`: `direction`, straight down without it, `reach` from 1 to 100 metres and `angle` from 1 to 80 degrees, from the middle of its beam to the edge. For a `BLINKER`: `seconds` from 0.1 to 60, once on and off. `intensity`: how bright its light on the road and on things is, and its beam in the air: 1 is usual, 0 none and 20 the most. A `GLOW` lights nothing, so it changes nothing there. In metres from the model's middle, at most 50: `x` ahead, `y` to the left, `z` up. At most 32 for each thing. The first one takes the place of all that the thing has by itself. See "Lights and the folder objects" |
| `content.removeLights(id)` | Loading | It has none then |
| `content.ignoreLighting(id)` | Loading | A bike or a model, also one of your own, that always keeps its full colours: no sun, night, lamps or shadows change it. Things to pick up are so already |
| `events.onRaceStart(function() end)` | Loading | When a race begins. Also in `ui.lua` |
| `events.onRaceEnd(function() end)` | Loading, only `ui.lua` | When a race is over, just before it is left for the pages after it: the last chance to ask about it. Not if the player leaves before, and nothing else tells of that: keep up to date what you want to save |
| `events.onStep(function() end)` | Loading | In every step of the race, so keep it short |
| `events.onHit(function(attacker, victim) end)` | Loading | When `attacker` makes `victim` crash. A crash that is nobody else's fault doesn't come here: for that look in each step whether `rider.isOnBike()` has become `false` while `rider.seat()` is `nil`, or in `ui.lua` take `events.onRide` |
| `events.onBlow(function(blow) end)` | Loading | A punch, a kick or a weapon lands, see below |
| `events.onPickup(function(event) end)` | Loading | `event.rider` has picked up `event.pickup`, such as `Pickup.CHAIN`. If that is a weapon, `event.weapon` is the `Weapon`. `event.x`, `y` and `z` are where |
| `events.onPersonHit(function(event) end)` | Loading | `event.person` is run over or knocked down, once each. See "People at the road" |
| `events.onVehicleHit(function(event) end)` | Loading | `event.vehicle` is hit by a rider, their bike or another vehicle, once each time. See "Free cars" |
| `events.onObjectHit(function(event) end)` | Loading | `event.object` is hit by a rider, their bike or a vehicle, once each time. See "Moving things yourself" |
| `events.onFinish(function(rider) end)` | Loading | |
| `events.onZoneEnter(function(event) end, { all = true })` | Loading | `event.rider` rides into a zone of a world.json or of `race.addZone`. `event.zone` is its name, such as `"my_mod:cow_crossing"`. Only with `all` it also tells of others: then `event.rider` is `nil` for them, and it is `event.vehicle`, `event.person` or `event.object`. See [Zones](#zones) |
| `events.onZoneLeave(function(event) end, { all = true })` | Loading | The same when he leaves it. Whoever is so fast that he is in it and out again within one step does both |
| `events.onRide(function(event) end)` | Loading, only `ui.lua` | Whatever happens to the bikes and riders; see "HUD and menus" |
| `events.on("other_mod:arrived", function(data) end)` | Loading | When a mod sends this event, see "Mods that work together". Also in `ui.lua` |
| `events.send("my_mod:arrived", data)` | Race | Sends an event of your own to all mods that listen. `data` is one value, or nothing. Also in `ui.lua` |
| `mods.offer("name", function(...) end)` | Loading | Lets other mods call this function. Also in `ui.lua` |
| `mods.get("other_mod")` | Always | What that mod offers, or `nil` if it isn't there. Also in `ui.lua` |
| `shared.my_name = value` | Race | A value that every player's game knows, see below |
| `random.int(count)` | Race | A whole number from 1 to `count`: `riders[random.int(#riders)]` |
| `random.float(max)` | Race | From 0 to `max` |
| `log(...)` | Always | A line in the log. `print` is the same |
| `print(...)` | Always | |
| `langText(key, { name = value })` | Always, only `ui.lua` | The words for a key, in this player's language, with at most 8 values. See [Words](#words) |
| `require(file)` | Always | Runs another file of your mod once and returns what it returned: `require("ai/chase")` for `ai/chase.lua` |

*Always\**: in `ui.lua` only during a race. For menus there are `setup.bikes()` and `setup.tracks()`.

Choices such as the gang are always written with their name, `Gang.COPS`. A misspelt one is an
error, and so is a misspelt function or option.

## Blows

    events.onBlow(function(blow)
        if blow.weapon == Weapon.BANANA then
            blow.other.addScore(100)
        end
    end)

`blow.kind` is `RideEvent.BLOW` for one that hits the rider, `BIKE_KICKED` for a kick at the bike and `WHEEL_JAMMED` for a weapon
that gets into the front wheel. `blow.rider` was hit and `blow.other` did it. `blow.weapon` is what with, `Weapon.HANDS` also for
kicks, and `blow.move` how: `AttackMove.PUNCH`, `BACKHAND`, `KICK`, `PUNCH_TAP`, `BACKHAND_TAP`, `KICK_TAP`, `WEAPON`, `WEAPON_BACK`,
`WHEEL_JAM`, `NUNCHAKU`, `NUNCHAKU_BACK`, `CHAIN`, `CHAIN_BACK`, `CATTLE_PROD`, `CATTLE_PROD_BACK`, `TAZER`, `TAZER_BACK`, `MACE_SPRAY` or
`MACE_SPRAY_BACK`. The names that end in `_TAP` are for a button that was only tapped, those in `_BACK` for a blow across to the other side.
`blow.strength` is the health that it took, for `BIKE_KICKED` how hard the push was, and for `WHEEL_JAMMED` how fast the bike was, in metres a second. `blow.knocks_out` says whether he has none left. `blow.x`, `y`
and `z` are where it landed.

## The computer's riders

    content.addPaceStyle("my_mod:relentless", { like = "base:pace_level_5_1", ahead_speed = 1.5, rubber_band_scale = 0.5 })
    content.addRider("my_mod:bo", { name = "Bo", like = "base:rider_level_1_thrashers_1", pace_style = "my_mod:relentless" })

Before a race the computer picks its riders among all of `content.riders()` that have the race's `level` (in a race with `RaceLevel.COP` those of `LEVEL_5`, so nobody with `COP` is picked): some of the players'
gang, some of their rivals and some of a third. Within a gang the first in the list count as the best, so whom you add comes
last. Each has a `drive_style`, a `fight_style` and a `pace_style`. Distances are in metres, along the track.

| Drive style | |
|---|---|
| `steer_stiffness` | How hard they steer to where they want to be on the road |
| `max_error` | How far beside it they still steer for all of it |
| `dodge_stiffness`, `gap_stiffness` | So many times harder when something is in the way, and between two things |
| `edge_margin` | How far they stay away from the road's edges |
| `grip_bonus`, `slide_bonus` | Their tires' grip above a player's, rolling and sliding: 0.05 is 5 % |
| `corner_grip`, `brake_grip` | How much of the grip they count on in bends and for braking. More than there is ends beside the road |
| `front_slip_limit`, `rear_slip_limit` | How much a tire may slip before they let go of the brake or the throttle |

| Pace style | |
|---|---|
| `throttle` | 0 to 1: how much of the last quarter of the throttle they use |
| `ahead_speed`, `ahead_speed_gap`, `ahead_speed_range` | From `gap` ahead of the first player on they wait: their top speed goes down, over `range`, to that part of the player's speed, but never below 70 % of the level's top speed |
| `ahead_throttle`, `ahead_throttle_gap`, `ahead_throttle_range` | The same with their throttle, in top gear |
| `rubber_band_scale` | How far away the race helps or slows them the most. Smaller is stronger |
| `pack_length_min`, `pack_length_max` | They spread out over that length behind the first of them. -1: they don't |

| Fight style | |
|---|---|
| `target_time` | So often, in seconds, they look for somebody to go after |
| `decide_delay_min`, `decide_delay_max` | So many seconds they stay with it once they want to hit somebody or not |
| `attack_delay_min`, `attack_delay_max` | Seconds from one attack to the next |
| `react_delay` | So many seconds after somebody near them has knocked another one out they think about that one again, if they didn't want to hit them |
| `main_chance`, `near_chance` | 0 to 1: how likely they want to hit their main target, the first in the race, and whoever is nearest |
| `main_range`, `near_range` | Closer than this they ride up to that one. To the nearest one mostly only if it is a player |
| `main_side`, `near_side` | So far beside them |
| `close_range`, `close_in` | Closer than `close_range` they come nearer by `close_in` |
| `behind_chance`, `usual_chance` | The chances are multiplied by the first against all but the first player while that one is ahead of them, else by the second |
| `player_chance`, `computer_chance` | And by these against players and the computer's riders |
| `own_gang_chance`, `rival_gang_chance`, `second_gang_chance`, `second_rival_chance`, `solo_chance`, `solo_rival_chance`, `police_chance`, `no_gang_chance` | And by the one for the other's gang: their own, a rival, the second gang of their colours and its rival, those of their colours who ride alone and their rivals, the police, nobody's |
| `bumped_grudge`, `attacked_grudge`, `hit_grudge`, `knocked_out_grudge` | What the other did to them raises the chance: 1 doubles it. Counts until that one is put back on the road |
| `ever_bumped_grudge`, `ever_attacked_grudge`, `ever_hit_grudge`, `knockouts_grudge` | The same for the whole race; the last one for each time |
| `gang_attacked_grudge`, `gang_hit_grudge`, `gang_knocked_out_grudge`, `gang_ever_attacked_grudge`, `gang_ever_hit_grudge`, `gang_knockouts_grudge` | The same if the other did it to somebody of their own gang. The three for the whole race look at the wrong gang, as in the original |
| `special_progress`, `special_chance` | Past that part of the race, 0 to 1, they may go for the other's front wheel, with that chance |
| `win_taunt_chance` | 0 to 1: how likely they taunt after knocking somebody out |
| `taunt_delay`, `taunt_chance`, `taunt_gap` | So many seconds after a fight they may taunt as well, with that chance, but not with somebody they want to hit closer than `taunt_gap` |

A style or a rider that you add is a copy of the one in `like` (without it, of the first one) but for what you name.

## Telling riders what to do

A mod can change in the middle of a race what one of the computer's riders does, as little or as much as it wants:

- one of their decisions: where on the road, how fast, which buttons (`rider.setOrders` and `rider.press`), or whom they go for
  (`rider.setTarget`). All others stay theirs;
- a task instead of the race: chase somebody, flee, stop, ride back;
- everything: `rider.setControls`.

All of it holds until somebody changes it, so once is enough. The bikes keep to the same physics as always. Of several mods the last
one wins; `rider.orders()`, `rider.target()` and `rider.task()` tell what the others want. `rider.clearOrders()` takes everything back.

Nothing of it does anything before the start, while they lie on the road, and after the finish. For players a task is an error. Orders
and a target are kept, and count when the computer goes on for a player who has left.

    events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            if rider.speed() > 12 and random.int(250) == 1 then rider.press(RideButton.WHEELIE, 0.8) end
        end
    end)

`rider.setOrders` changes only what you name:

    rider.setOrders({ offset = 3, most_speed = 25, never = { RideButton.PUNCH, RideButton.BACKHAND, RideButton.KICK } })
    rider.setOrders({ most_speed = false })    -- takes this one back, the others stay

| Order | |
|---|---|
| `offset` | Where on the road: metres to the right of its middle, below 0 to the left. They still ride around whatever is in the way, and stay on the road |
| `dodges` | `false`: they ride around nothing, and with an `offset` also off the road. `true` is usual |
| `speed` | That many metres a second, at least 0.1, but slower in bends and whenever they get no further. They then don't wait for the players either |
| `most_speed` | Never faster than this |
| `hold` | A list of buttons that they hold besides their own |
| `never` | A list of buttons that they don't press, whatever they or a mod decide |

A `RideButton` is `BRAKE`, `WHEELIE`, `TAUNT`, `NEXT_WEAPON`, `PUNCH`, `BACKHAND`, `KICK` or `LIGHTS`. They are the ones that players have, so
the bike does what it would do for them: a wheelie needs more than 6 metres a second, and of those who hold it about one in
three falls, mostly after 1.5 to 3 seconds. While they hold the brake because of you they let go of the throttle;
`hold = { RideButton.BRAKE }` stops them. `rider.press(button, seconds)` holds one for a while, and `rider.press(button, 0)` ends that.

Around 1 metre a second the speed wavers by about half a metre a second, and at full speed they are carried a few metres to the side
in bends. With `most_speed` they keep to their `offset` much better.

`rider.wants()` tells what they decided themselves, before any orders, so that you can change it a little:

    local wants = rider.wants()
    if wants and wants.target and wants.target.control() == RiderControl.PLAYER then rider.setOrders({ offset = wants.offset + 1 }) end

`offset` counts from the middle of the road as well, `throttle` goes from 0 to 1, `buttons` is a list, `brakes` says whether the brake is
among them, and `target` is the same as `rider.ownTarget()`.

## Whom they go for

    -- In a Ped Hunt the computer's riders go for people instead of each other.
    events.onStep(function()
        if race.mode() ~= GameMode.PED_HUNT or race.step() % 5 ~= 0 then return end
        for _, rider in ipairs(race.riders()) do
            if rider.control() == RiderControl.COMPUTER then
                local person = rider.nearestPerson({ ahead = 200 })
                rider.setTarget(person or false)
            end
        end
    end)

With a target they still ride the race, but come up to it on their way, and strike:

- A rider: they ride beside that one as soon as the two are within 40 metres, and strike as hard and as often as their fight style has it.
  Chance, gangs and the police don't matter then. They don't wait for a target far behind, nor race to one far ahead: that is
  `rider.chase`, a task.
- A person: they steer to them as far as the road and its shoulders go, strike when the blow would land, or run them over. They crash
  more often that way, don't get to everybody, and the blow can hit a rider who is just as near. Start early: at full speed they need
  100 metres or more to cross the road.
- A vehicle: they pass close beside it, also a free one that drives somewhere else than the traffic. A place: they ride over it, or past it if it is beside the road.
- `false`: they hit nobody. A blow that is on its way still lands.

A target stands until you set another one, or until it is gone: a person who is down, or a rider who is out of the race. Then they
choose for themselves again, as after `rider.setTarget(nil)`. `rider.setTarget(rider.nearestPerson())` does that whenever there is nobody.
With an `offset` in their orders they ride there and not to the target, but they still strike.

`rider.nearestPerson` looks along the race, also for somebody who rides against it.

## Tasks for the computer's riders

    events.onHit(function(attacker, victim)
        if attacker.control() == RiderControl.COMPUTER then
            attacker.flee(victim, { distance = 300 })
        end
    end)

With a task they do something else than the race, on their own bike and as well as it can be ridden: they brake for bends, keep to the
right side of the road as they see it, and ride around others. A new task takes the place of the one before.

| Function | What they do | Done when | And then |
|---|---|---|---|
| `follow` | Stay `distance` metres behind the other one, 15 without it, and turn when that one turns | They are at that distance now | They stay there; it can become `false` again |
| `chase` | Ride to them by road, and straight across the land if they are beside it and nothing is in between. If they are behind, turn round, or wait if they come closer by themselves. Hit a rider, and run over a person | They are within 4 metres now | They stay with them; it can become `false` again |
| `overtake` | Pass them | They are `distance` metres ahead, 10 without it | They ride on with the race |
| `flee` | Ride away from them, back along the road if they are ahead | They are `distance` metres away, 250 without it | They ride on in the direction they have. Back against the race, until you tell them otherwise |
| `goTo` | Ride there by road, and the last 25 metres straight if nothing is in between, or the last 70 if the place is beside the road | They stand there, or as near as the road goes | They stay there |
| `turnRound` | Wait for a gap in the traffic and turn | | They do what they did before, in the other direction. So it is never seen as done |
| `stop` | Stop at the right side of the road, or beside it if there is room, but not on a junction | They stand | They stay there |
| `patrol` | Ride along in their lane at `speed` metres a second, else 40 % of the level's top speed | Never | |

- `follow`, `chase`, `overtake` and `flee` take a rider, a person, a vehicle or, as `goTo` does, a place `{ x =, y =, z = }`. An object counts as the
  place where it is at that moment, also for `rider.setTarget`: they don't go after it when it moves.
- `rider.endTask()` sends them back to the race, in its direction. Nothing else ends `goTo`, `stop`, `follow`, `chase` and `patrol`, but for
  a target who leaves the race. Except for `goTo`, a person who is knocked down or a rider who is out ends it as well.
- In `chase`, `follow` and `overtake` they give all that their bike has, and don't wait for the players as they do in the race. But it
  is no faster than that: whoever races on a bike as good may stay ahead.
- A chase hits the one who is chased, unless `rider.setTarget` says something else: with `false` they only ride there.
- In all tasks they strike at whomever they want to hit, if that one comes near. `rider.setTarget(false)` keeps them from it.
- Cars don't brake for somebody whom you send to the middle of the road. What cars can be told is in "Free cars".
- No bike turns in less than 16 metres. Where the road is too narrow they use the shoulder or look for a wider place for some seconds,
  and then try it anyway. That can end at a wall.
- Whoever crashes goes on with the task, where they crashed. At the start of a track that isn't a circuit the way back ends: they stop there.
- Metres that they ride back count: their place in the race gets worse. Rounds that they ride back and then again don't count twice.

## Riding for them

    events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            if rider.control() == RiderControl.COMPUTER then
                rider.setControls({ steer = 0.2, throttle = 1, buttons = rider.speed() > 30 and { RideButton.BRAKE } or {} })
            end
        end
    end)

`rider.setControls` takes the bike's controls away from the computer: `steer` from -1, left, to 1, `throttle` from 0 to 1, `buttons` a
list, and `pitch` from -1 to 1, which in the air lifts the bike's nose below 0 and lowers it above. What you don't name is 0. They stay so
until you change them, and with `rider.setControls(nil)` the riders go on by themselves, also with a task. The bike does what a player's
would do, but its tires keep the grip of a computer's rider, `grip_bonus` in their drive style. Nobody but you looks at the road then.
Whoever is away from it for more than 4 seconds is put back on it, but nobody whom a task has turned against the race.

### What counts when

| | In the race | During a task | With `setControls` |
|---|---|---|---|
| `offset` | Yes | Yes, but to the right as they see it when they ride against the race. Not for `stop`, and not near the place of a `goTo` | No |
| `dodges` | Yes | Yes | No |
| `speed` | Yes | Instead of the task's own speed, but never faster than the task allows. Not for `follow` and `stop` | No |
| `most_speed`, `hold`, `never`, `rider.press` | Yes | Yes | Yes |
| `rider.setTarget` | They ride to it and strike | They only strike when it comes near | No |
| `rider.wants()` | Yes | `nil` | `nil` |

- With `chase`, `follow` and `overtake` they ride as in the race for as long as the other one is a rider who races too, or is far
  ahead. So the first column counts then, but `speed` never takes them faster than the task allows.
- Who is lost beside the road in the race does nothing at all until they are back on their way, so what you press then has no effect.

## People at the road

    events.onRaceStart(function()
        local x, y, z = race.riders()[1].position()
        race.addPerson({ x = x + 3, y = y, z = z, look = 5, heading = 90, stays = true })
    end)

    events.onPersonHit(function(event)
        if event.rider and event.weapon then
            event.rider.addScore(1)
            log(event.rider.name(), "struck somebody with", event.weapon)
        end
    end)

`x` and `y` are needed in `race.addPerson`. They come to the ground there by themselves; `z` only decides which one, where a road
crosses another. `heading` is in degrees, 0 along `x` and 90 along `y`. With `walks` or `runs` they set out that way, with `stays` they
don't move, and with none of these they stand and walk about as the others do; only one of the three goes. Without `look` everybody gets another
one of the looks 1 to 21. 22 to 26 are the police's outfits, which nobody wears by themselves: 22 and 23 are men, 24 to 26 women. They only look like police. Those whom a mod adds stay for the whole race, but for the ones that fall off the world.

`event.kind` is `RideEvent.PERSON_RUN_OVER`, `PERSON_KNOCKED_DOWN` (a blow, with `event.weapon` and `event.move`) or
`PERSON_HIT_BY_VEHICLE`. `event.rider` did it, and is `nil` for a vehicle: then that is `event.vehicle`. `event.strength` is how hard, for a blow the health it took, and `event.x`, `y`
and `z` are where. Each person counts once.

## Police

Usually the police wait at the roadside until the first rider has passed, and then they are after everybody. Mods can also have them
patrol the road and chase a certain rider. This one has a patrol come towards the first player every minute. If somebody
passes too fast, they turn round, switch the siren on and chase them. After half a minute, if nothing has ended the chase before,
they give up and patrol again:

    events.onRaceStart(function() race.setPoliceRules({ chase_seconds = 30 }) end)
    events.onStep(function()
        if race.step() % (60 * race.stepsPerSecond()) == 0 and race.phase() == RacePhase.RACING then
            race.addPolice({ near = race.riders()[1], ahead = 500, patrol = true, speed = 20, backward = true })
        end
    end)
    events.onPoliceSight(function(event)
        if event.police and event.police.policeDuty() == PoliceDuty.PATROL and event.speed > 30 then
            event.police.startChase(event.rider)
        end
    end)

| `race.addPolice` | |
|---|---|
| `distance` | Where, in metres along the track |
| `near`, `ahead` | Instead of it: so many metres ahead of this rider. Without `near` it is the first player, and without `ahead` as far as the usual ones, `ahead` in `race.policeRules()` |
| `waiting = true` | They wait at the roadside, whoever passes, until a mod sends them after somebody. Without this and `patrol` they are as the usual ones |
| `patrol = true` | They come riding in their lane, and are after nobody |
| `speed` | On patrol: in metres a second, 1 to 100. 20 without it |
| `backward = true` | On patrol: against the race. Shortly before the finish, and at the beginning of a road that isn't a circuit, patrols turn round |
| `profile`, `bike` | The ID of a certain rider, `content.riders()`, or a certain bike. Only the bikes of the police sound a siren |

They come with the next step. A patrol comes at the first place from there on, up to 100 metres further, that no player can see and
where the road is free. If players see all of them it only has to be free, and else they wait until it is. Until then they
aren't out: `rider.policeDuty()` is `NONE`.

`rider.startChase` is the chase of the police, with a siren, a time and events. `rider.chase` is only the task, for everybody: then
`rider.isChasing()` stays as it was. `rider.startChase` for the one whom they chase already only begins their time anew. A chase ends after
`chase_seconds`, when the rider is caught or has finished, when the police crash, or by `rider.endChase()`. Patrols then go back to their
patrol, also after a crash. The others stop, and once they stand the computer can bring them again further ahead, as the usual ones.

The usual police have the siren on as soon as they come. Those who patrol, or wait because of a mod, only have it on in a chase.
`rider.setSiren` changes that.

The police can be told all that other riders can. When a patrol or a chase begins it sets their target: nobody, or the one whom they
chase. What you set after that counts, and after `rider.clearOrders()` or `rider.setTarget(nil)` theirs is back with the next step.
A task of yours goes before both until `rider.endTask()`, but it is gone as well when a chase begins with `rider.startChase`, or when the chase in which you gave it ends, also by a crash. Only `rider.turnRound()` does nothing for them: they know their
direction themselves. With `rider.chase` a patrol only follows, without a siren and without a blow, as its target is still nobody.
To send them after somebody take `rider.startChase`.

With `rider.startChase()`, without a rider, a patrol becomes one of the usual police: they strike at anybody who is near, stay in the race
until they crash, and never go back to their patrol. To turn round takes them some seconds, and the riders are fast. So say it while the first
ones are still some hundred metres away, or they are far behind before they can set off.

| `race.setPoliceRules` | |
|---|---|
| `most_riders` | How many of the computer's there are, 0 to 50. Those whom `race.addPolice` brings come on top, if all are out |
| `per_km` | How many come for each kilometre |
| `ahead` | So far ahead of the first player they come |
| `back_after` | Seconds after a crash until they can come again |
| `chase_seconds` | How long they chase; 0: until the race is over |
| `most_cars`, `car_share` | How many police cars drive at once, and how many come for each one of `per_km`: 0.25 is usual |
| `car_chase_seconds`, `car_speed` | How long a police car chases (0: never, unlike `chase_seconds`), and how fast it then goes on, in metres a second |

A police car chases the first rider in the race once they have caught up with it. With `vehicle.startChase` it goes after another
one, and with `vehicle.endChase` after nobody. It has its siren on from then on. It drives as the traffic does, along the road, and brakes where roads cross. If it is
oncoming, or that rider stays behind it for 5 seconds, it turns round: it is a free car then until the chase is over, and goes back to
the traffic by itself. One that was a free car before stays free and drives on along the road. `vehicle.chase` is only the task, for every vehicle: without a time and without the events of the police, see the next chapter.

## Free roam

`race.mode() == GameMode.FREE_ROAM` is no race: after the start everybody rides where they like, on all roads of the world, until they
leave. What a script finds then:

- `race.trackPlace()` and all else about the track tell of the track where the ride began. Nobody has to stay there.
- `rider.place()`, `rider.distance()` and what else needs the way along a track give `nil`, so ask for that before you calculate with it.
- Nobody finishes, is wrecked for good or gets a result, and `events.onRaceEnd` doesn't come.
- There are neither computer riders nor police, but `race.addRider` can add some. The computer's, and those of `race.addPolice`,
  keep to the track of the start and stay at its end.
- Cars and people come and go around each player. The cars are [free cars](#free-cars) that belong to the traffic: `vehicle.isFree()` is
  `false` until a script takes one over, and such a car stays however far away everybody is.
- Whoever crashes goes on in the nearest free lane.

## Free cars

The cars of the original drive in their lane and know nothing else. A mod can take each of them out of the traffic, or put one of its
own into the world. Such a free car has the weight, the tires and the engine of a car, is bound to no lane and no road, and
does what you tell it. In this one, whoever hits a car makes its driver angry. They honk, chase the rider for 20 seconds, and then go
back to the traffic:

    local angry = {}
    events.onRaceStart(function() angry = {} end)
    events.onVehicleHit(function(event)
        if event.rider and not angry[event.vehicle] then
            event.vehicle.honk(2)
            event.vehicle.chase(event.rider)
            angry[event.vehicle] = race.time() + 20
        end
    end)
    events.onStep(function()
        for vehicle, ends in pairs(angry) do
            if not vehicle.isInRace() then
                angry[vehicle] = nil
            elseif race.time() > ends then
                vehicle.giveBack()
                angry[vehicle] = nil
            end
        end
    end)

There are four steps from the original's traffic to a car of your own. All of it holds until somebody changes it:

- orders: it stays in the traffic, but one of its decisions is another, `vehicle.setOrders`;
- free: `vehicle.takeOver()`. Nothing else changes in that moment, and it drives on along the road;
- a task: it chases somebody, flees, drives to a place;
- everything: `vehicle.setControls`.

A free car stays in the race however far from the players it is, until `vehicle.giveBack()` or `race.removeVehicle`. Of the traffic,
those that are far from all players leave, also far ahead. There is no limit for how many are free, but each of them is more work for the computer than one of the traffic.

| `vehicle.setOrders` | |
|---|---|
| `offset` | Metres to the right of the middle of the road, as it sees it itself: less than 0 is the lane of those who come towards it. Not for `stop` and `giveBack`, and not on the last metres of `goTo` |
| `speed` | So fast, in metres a second, where the road allows it. Usually about 30, and as fast as it can in `chase` and `flee`. Not for `follow` and `stop` |
| `most_speed` | Never faster than that, in every task. The rest it decides itself |
| `minds_others = false` | It brakes for no other vehicle and drives round none |
| `minds_riders` | `true`: it brakes for riders and people who stand or are slow in its way, and waits; a free one may also drive round them. `false`: it doesn't. Usually the original's traffic doesn't: `race.setTrafficMindsRiders` changes that for all at once, but for those who chase or flee |

`offset`, `speed` and `most_speed` can be taken back with `false`. The two speeds go from 0.1 to 500, and 0 is an error: to let a car stand take
`vehicle.stop()` or `vehicle.endTask()`. For `minds_others` and `minds_riders` that is a choice like `true`;
only `vehicle.clearOrders()` makes `minds_riders` as usual again. None of them count under `setControls`.

| Task | What it does | Done when | And then |
|---|---|---|---|
| `drive` | Drives along the roads in its lane, takes any way where they cross, and turns round where one ends | Never | |
| `follow` | Stays `distance` metres behind that one, 15 without it, from middle to middle | It is at that distance now, give or take a few metres | It stays with them; it can become `false` again |
| `chase` | Drives to them, also off the road, and rams them. If they come from behind it waits for them | It touches them now, or nearly | It goes on; it can become `false` again. At a place it stands |
| `flee` | Drives away from them by road, 250 metres without `distance`. If they are ahead it turns round | They are that far apart | It goes on along the road at its usual speed, also if they come near again |
| `goTo` | Drives there by road, and the last metres off it if nothing is in between | It stands there, within 3 metres, or as near as the road goes | It stays there, also if whom it went to moves on |
| `turnRound` | Turns on the road, forwards and backwards if it has to | | It does what it did before, in the other direction. So it is never seen as done |
| `stop` | Stops at the right side of the road, or beside it if there is room, but not on a junction | It stands | It stays there |
| `giveBack` | Drives back to a lane of the race's road. If that takes longer than half a minute it is put there, as soon as no player is near | It is there | It is one of the traffic again, and no longer free |

`vehicle.task()` gives them as `CarTask.DRIVE`, `FOLLOW`, `CHASE`, `FLEE`, `GO_TO`, `TURN_ROUND`, `STOP`, `REJOIN` (after
`giveBack`) and `NONE`: then it brakes and stands, wherever it is. If the target leaves the race it goes on with `drive`. `follow`,
`chase` and `flee` also end like that if a rider is out or a person is knocked down. The same task may be given again in each step. Once
`flee` or `goTo` is done, that begins it anew.

| `vehicle.setControls` | |
|---|---|
| `steer` | From -1, left, to 1, right. At 1 the front wheels turn as far as the tires hold: the faster it drives, the wider the circle |
| `throttle`, `brake` | From 0 to 1 |
| `reverse = true` | The throttle drives it backwards |
| `handbrake = true` | On the rear wheels only: they slide |

What you don't name is 0 or `false`. They stay so until you change them, and go before every task: one that you give meanwhile begins
after `vehicle.setControls(nil)`. `vehicle.giveBack` and `vehicle.clearOrders` end them too. Nobody looks at the road then, and a hill can be too
steep for a little throttle.

### Values of a car

    rider.enter(car)
    car.setValues({ grip = 2, steering = 1.2 })

The car's own numbers are multiplied by these. 1 is as usual. They stay until you change them or the car leaves the race, whoever drives it:
the computer knows them too. In the traffic they change nothing.

| Value | From, to | What |
|---|---|---|
| `grip` | 0.1, 5 | How well the tires hold to the side. With twice the grip it turns in half the circle at the same speed |
| `steering` | 0.1, 2 | How far the front wheels turn when it is slow, so how small its smallest circle is |
| `power` | 0, 10 | How hard the engine pulls |
| `braking` | 0.1, 5 | How hard it brakes. The tires don't pull harder than that either, however much `power` there is |
| `top_speed` | 0.1, 2 | How fast it gets, also backwards |

### Cars of your own

    events.onRaceStart(function()
        local x, y, z = race.riders()[1].position()
        local taxi = race.addVehicle({ model = "base:model_car_taxi", x = x + 20, y = y, z = z, heading = 90 })
        taxi.setControls({ throttle = 1, steer = 0.5 })
    end)

| `race.addVehicle` | |
|---|---|
| `model` | One of `race.vehicleModels()`: the cars and trucks of the game, and what `content.addVehicle` has added |
| `x`, `y`, `z` | Where, in metres; `x` and `y` are needed, and `z` is 0 if it isn't there. It is free and stands there until you tell it something. Above the ground it falls down, below it it is lifted onto it, so take `z` from `race.groundAt` or from somebody who is there |
| `heading` | Where it looks, in degrees: 0 is along x, 90 along y |
| `distance` | Instead of a place: so many metres along the track, in its lane and as one of the traffic. It stays in the race, however far away the players are. On a circuit it goes on into the next lap. Tag and Deathmatch are ridden on circuits too, so it works there |
| `oncoming = true` | With `distance`: it comes towards the race |

### Vehicles of any model

`content.addVehicle` makes a vehicle out of any model of the game or of a mod, while `main.lua` loads. After that it is a car like all
others: each function for vehicles works with it, and all players see the same. The game's own traffic never picks one: to see some on the road,
put them there in `events.onRaceStart`, one every so many metres with `distance`.

    content.addVehicle("my_mod:vehicle_engine", { model = "base:model_train_engine" })
    content.addVehicle("my_mod:vehicle_boxcar", { model = "base:model_train_boxcar" })

    events.onRaceStart(function()
        local engine = race.addVehicle({ model = "my_mod:vehicle_engine", distance = 500 })
        local boxcar = race.addVehicle({ model = "my_mod:vehicle_boxcar", distance = 485 })
        engine.setOrders({ most_speed = 15 })
        engine.drive()
        boxcar.follow(engine, { distance = 15 })
    end)

| `content.addVehicle` | |
|---|---|
| `model` | The game's, such as `base:model_train_engine`, `_boxcar`, `_tanker`, `_flatbed` and `_caboose`, or a `.glb` file of yours, see "Your own models" |
| `like` | How it drives: one of the game's vehicles, or one added before. `log(table.concat(race.vehicleModels(), " "))` in an event lists them, such as `base:model_car_corvette`, `_car_police`, `_car_ranger` (a pickup), `base:model_ambulance` and `base:model_truck_logs`. Cars are quick, trucks slow, and one like a police car has a siren and counts as police. Without it, it is like the first car of the game |
| `length`, `width`, `height` | In metres, from 0.3 to 100: how large it is for whoever runs into it. Without them it is as large as its model |
| `mass` | In kilograms, from 50 to 200000. Without it, it is as heavy for its size as `like` |
| `front` | Where the front of the model is, in degrees: 0 along x, 90 along y. A `.glb` file looks at you in Blender's front view. Without it the game's models look along their longer side, 0 or 90; if one drives backwards, it needs 180 instead of 0, or 270 instead of 90. The train engine and the hot dog truck are right already |

- The middle of the model drives in the middle of the vehicle, wherever its origin is, and its lowest point is on the ground.
- It has the engine, the steering and the springs of a car, also if it has no wheels: no rails hold it. Wagons on `follow` keep a few metres
  apart and cut the corners a little. For a train that stays in line, steer each one with `vehicle.setControls`.
- A car of the traffic can't be pushed away: even an engine stops dead when it hits one. Call `vehicle.takeOver()` for the cars in its
  way first. A free car is pushed along.

### Asking about the world

`race.groundAt`, `race.trackPoint`, `race.trackPlace` and `race.isWayFree` change nothing, and `ui.lua` can ask as well.

    local x, y, z, heading = race.trackPoint(800, 12)          -- 12 metres to the right of the middle of the road
    local height, surface = race.groundAt(x, y, z)
    local is_free = race.isWayFree({ x = x, y = y, z = z + 40 }, race.riders()[1])

The ground is what bikes ride on: a thing, an object or a vehicle that stands there doesn't count, but the map's own bridges and roofs do.
`surface` is a `Surface`: `ROAD`, `DIRT_ROAD`, `SHOULDER_DIRT`, `SHOULDER_GRASS`, `SHOULDER_ROCK`, `DIRT`, `GRASS`, `ROCK`, `WATER`, `BUILDING`,
`FENCE_BRICK`, `FENCE_METAL`, `FENCE_WOOD`, `TREES` or `NONE`.

For `race.isWayFree` the ground, walls, buildings and all large things that never move are in the way, but no trees, posts, riders, people or
vehicles. For a rider, a person or a vehicle the line begins or ends a metre above their place, for `{ x =, y =, z = }` exactly there, and for an object exactly at its origin, which is mostly on the ground: better give a place a little above it. A line through half
of the world takes much longer than one to the next corner, so ask about long ones only now and then.

### Hits

`events.onVehicleHit` tells of each hit once, however long the two touch. Half a second apart, or much harder than before, it is
another one. Of two vehicles that crash there are two events, one for each of them.

| `event` | |
|---|---|
| `vehicle` | The one that is hit, in the traffic or free |
| `rider` | Whose bike or body it was, or `nil` |
| `other_vehicle` | The other vehicle, or `nil` |
| `kind` | `RideEvent.HIT_VEHICLE` for a bike, `RIDER_HIT_VEHICLE` for a rider's body, `VEHICLES_CRASH` for another vehicle, `BLOW_ON_THING` for a blow with the fist or a weapon |
| `strength` | How hard: about 220 for each metre a second that the bike loses, or in a crash of two vehicles for each metre a second with which they came at each other, the same in both events. A scratch has less than 100, and 5000 is a bad crash |
| `x`, `y`, `z` | Where |

### Horn, siren and other sounds

Every vehicle can honk, those of the traffic too. It is the horn that they have in the original as they pass a player, over and over as
long as you say. Sirens are only there for police cars and ambulances. Usually a police car has it on in a chase, that of the police or
the task, and one in eight ambulances always. A police car under `setControls` has it off. A sound or an effect of your own moves with a car too:
`sound.play("my_mod:sound_music", { vehicle = taxi, loop = true })`.

## Driving and flying

Any rider, a player or one of the computer's, can sit in any vehicle and in any object of `race.addObject`: a car, a truck, a helicopter
or a blimp out of your own model. Who gets in, when, and what comes of it is up to your script. In this one a button takes the nearest
car within 6 metres and leaves it again, and another one is the horn. Both are in the `inputs` of `mod.json`, see "Controls":

    events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            local car, drives = rider.seat()
            if drives and rider.isPressed("horn") then car.honk(0.2) end
            if rider.wasPressed("get_in") then
                if car then
                    rider.leave()
                else
                    local nearest = race.vehiclesNear(rider, 6)[1]
                    if nearest then rider.enter(nearest) end
                end
            end
        end
    end)

A vehicle drives by itself with what its driver holds: steering, throttle, `RideButton.BRAKE`, which also drives backwards once it stands,
and `RideButton.WHEELIE` for the handbrake. The first one who gets in is the driver, all others only sit in it. An object does nothing by itself:
your script reads `rider.controls()` and buttons of your own, and moves it. This is a whole helicopter, with "up", "down" and "fly", which gets in and
out, as three more `inputs`. Its model is the file `models/model_helicopter.glb` of the mod, see [Your own models](#your-own-models):

    local MODEL = "my_mod:model_helicopter"

    local helicopter
    events.onRaceStart(function()
        local x, y, z = race.riders()[1].position()
        helicopter = race.addObject({ model = MODEL, x = x, y = y + 8, z = z + 1, loose = true })
    end)
    events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            local held = rider.seat() == helicopter and rider.controls()
            if held then
                local step = 1 / race.stepsPerSecond()  -- seconds
                local throttle = held.throttle
                for _, button in ipairs(held.buttons) do
                    if button == RideButton.BRAKE then throttle = -0.5 end
                end
                local heading = helicopter.rotation() - held.steer * 60 * step
                local x, y, z = helicopter.velocity()
                local ahead = math.rad(heading)
                local lift = rider.isPressed("up") and 8 or rider.isPressed("down") and -5 or 0
                local change = math.min(2 * step, 1)
                x = x + (math.cos(ahead) * throttle * 45 - x) * change
                y = y + (math.sin(ahead) * throttle * 45 - y) * change
                z = z + (lift - z) * change
                helicopter.setGravity(0)
                helicopter.setVelocity(x, y, z)
                helicopter.setSpin(0, 0, 0)
                helicopter.setRotation(heading, -15 * throttle, 20 * held.steer)
            end
            if rider.wasPressed("fly") then
                if held then
                    rider.leave()
                    helicopter.setGravity(1)
                else
                    rider.enter(helicopter, { camera_distance = 14 })
                end
            end
        end
    end)

- `loose = true` makes it hit the ground, buildings, riders and cars. What a hit does to its speed is in `velocity()`, and
  `events.onObjectHit` tells who ran into it. Without `loose` it goes through everything. `object.setGravity(0)` lets it hover.
- `rider.enter` gives `false` if the rider is out of the race, busted or their bike is wrecked. A thing that is gone can be an error, as a vehicle that has left the race is: ask its `isInRace()` first. Before the start and
  behind the finish it works, but a car keeps its brake on. Who sits in another thing changes over.
- Getting in takes a car out of the traffic. When its driver leaves it stands where it is, free, until you tell it something:
  `vehicle.giveBack()` sends it on its way.
- A model has to be built facing forward, or it flies sideways, as the game's blimp does.
- `camera_distance` is how far away the usual camera is, `camera_height` how high above the thing's foot it looks, both in metres. Without
  them they fit its size: that of a vehicle, and of an object what others run into. The blimp of the game is far larger than that, so it
  wants 130 metres. For any other camera take `draw.setCamera`, and `hud.replace` for other dials.
- Online a player's own vehicle reacts at once, as their bike does. What your script moves reacts for a guest as soon as the host has
  answered: that is the time of their connection there and back.
- One of the computer's riders drives with what `rider.setControls` says. `vehicle.setControls` goes before any driver. After
  `vehicle.giveBack()` its driver only sits in it, so give that to a taxi.
- The bike isn't in the world meanwhile. It keeps its health, and the rider the weapons. Nobody can hit them, and they can't strike. The police
  can't catch them. A crash does them no harm either: if it should, call `rider.addDamage` or `rider.fall`.
- The race goes on for them: distance, place, laps, finish and zones are those of the thing, and `rider.speed()` and the speedometer show its
  speed. `rider.setPosition` and the other three that set a motion move it. However far or high they go, nobody puts them back on the road.
- `rider.leave()` puts them on their bike beside the thing, toward the middle of the road, as fast and as high as it is. You can name another place, a
  `heading` in degrees and a `speed` of up to 100 metres a second. They also leave if they fall, are busted or put back on the
  road, if the thing is removed, and if a player leaves the race: then the computer rides on by bike.
- To know who gets in and out, however that comes, compare `rider.seat()` with that of the step before.
- An engine sound: `sound.play("my_mod:sound_rotor", { object = helicopter, loop = true })` goes along, and whoever sits in it hears it from the front.
  A vehicle has its own, until `vehicle.setEngineSound(false)`.

## Moving things yourself

Riders, vehicles, people and objects all have the same functions for where they are and how they move: `position`, `velocity`, `heading`
and `spin`, and each with `set` before it. What you make of them is up to you. In this one a cow walks across the road in front of whoever rides
into a zone, and is gone 10 seconds later:

    local cows = {}
    events.onRaceStart(function() cows = {} end)
    events.onZoneEnter(function(event)
        if event.zone == "my_mod:cow_crossing" then
            local x, y = event.rider.position()
            local cow = race.addObject({ model = "base:model_cow_spotted", x = x + 20, y = y + 30, heading = 180 })
            cow.setVelocity(-2, 0, 0)
            cows[#cows + 1] = { object = cow, ends = race.time() + 10 }
        end
    end)
    events.onStep(function()
        if cows[1] and race.time() > cows[1].ends then
            race.removeObject(table.remove(cows, 1).object)
        end
    end)

A velocity is in metres a second, up to 300 along each of the three, and a spin in degrees a second, up to 720. A place is at most 8500 metres from the
world's middle, and 4000 up or down. After you have set something the game goes on from there with its own physics, in the next step. To hold somebody in the air or
on a way of your own, set the velocity in each step.

| Who | |
|---|---|
| Riders | On the bike it is the bike and its rider together, off it only their body. Whoever is in the air falls down again, and crashes if they land badly. As always, whoever has crashed for 5 seconds or flown for 10 is put back on the road |
| Vehicles | They are free cars from then on, until `vehicle.giveBack()`. A car is never faster than 120 metres a second and never turns faster than 400 degrees a second |
| People | On their feet they walk as they like, and a velocity or a spin throws them over. `person.walk` sends them somewhere |
| Objects | See below |

### Objects

| `race.addObject` | |
|---|---|
| `model` | Any model of the game, such as `base:model_cow_spotted`, also its riders, bikes and weapons, or one of a mod. How large it is for whoever runs into it, `world.json` says, see [objects](#worldjson) |
| `x`, `y`, `z` | Where its foot is, in metres. Without `z` it comes to the ground by itself, the lowest there is. `race.groundAt` tells how high the ground is |
| `heading` | Where it looks, in degrees |
| `scale` | 1 is as large as the model |
| `solid = false` | Everybody goes through it. Else bikes, riders and cars run into it as into anything beside the road, but people on their feet and cars of the traffic that aren't free don't |
| `skin` | The clothes of a rider or somebody on foot, see below |
| `pieces` | Only these loose pieces of the model, see [Bikes in pieces](#bikes-in-pieces) |
| `loose = true` | It falls, bounces, tumbles and comes to rest, and whoever hits it pushes it away: the larger it is, the heavier. The traffic does that too. Two loose ones go through each other |

One that isn't loose goes exactly where its velocity and its spin take it, through the ground and everything else. It turns about its
foot. However it leans, it is hit as if it stood upright. The computer's riders and drivers don't see objects and don't avoid them. An object stays until you remove it or the
race is over; there can be 2000 at once.

`race.takeThing` makes an object of something that stands beside the roads:

    local thing = race.thingsNear(rider, 30)[1]
    local object = thing and race.takeThing(thing)
    if object then
        object.setLoose(true)
        object.setVelocity(0, 0, 15)
    end

It is an object like the others then. If you remove it, it is gone for this race; `object.putBack()` puts it where it was.

| `event` of `events.onObjectHit` | |
|---|---|
| `object` | The one that is hit |
| `rider` | Whose bike, body or blow it was, or `nil` |
| `vehicle` | The vehicle, or `nil` |
| `strength` | How hard, as in `events.onVehicleHit` |
| `x`, `y`, `z` | Where |

Half a second apart it is another hit.

### Riders and people as objects

    local cop = race.addObject({ model = "base:model_rider_sport_man", x = x, y = y, skin = 29 })
    cop.setAnimation("base:anim_rider_sport_punch", { speed = 0.5 })

| Model | |
|---|---|
| `base:model_rider_sport_man`, `base:model_rider_sport_woman` | Who rides a sport bike |
| `base:model_rider_cruiser_man`, `base:model_rider_cruiser_woman` | Who rides a cruiser |
| `base:model_pedestrian` | Who walks beside the road |

`skin` is a number from 1 to 68. The police wear 29 and 30 (men) and 31 to 33 (women), and 48 to 68 are the people beside the road. Those
are made for `base:model_pedestrian` and all others for the riders' models: on the wrong one front and back are swapped. Without a skin the model is white. `rider.skin()` tells what a rider wears. An animation is one of the game, `base:anim_rider_sport_...`,
`base:anim_rider_cruiser_...` or `base:anim_pedestrian_...`, or one of `content.addAnimation`; without one they keep still.
Riders' models can also stand, walk and run with `base:anim_pedestrian_...`. The place of a rider is
the middle of the body, not the feet: without `z` the game stands them on the ground. Nobody controls such a figure but your script.

An attachment can be one too: `content.addAttachment` takes the same `skin`, and an `animation` that it plays over and over.

### A rider without the bike

    local body, bike = rider.leaveBike()
    if body then
        local x, y = body.velocity()
        body.setVelocity(x, y, 7)
        body.setAnimation("base:anim_rider_sport_fall")
    end

The body is the rider: it wears what they wear, and they sit in it as in "Driving and flying", so where it goes they go. Neither falls by
itself: move the body with its velocity, or make it loose. The bike is loose and rolls on until it lies somewhere. `rider.leave()` puts them on their
bike again, and both objects are gone with the next step. Whoever removes the body does the same.

### Bikes in pieces

A bike of the game isn't one solid model: its wheels, the fork, the tail pipes and more only lie against the rest. Each of them can be
hidden, and shown somewhere else as an object, with the bike's own paint. This throws the wheels off a bike:

    local function loseWheels(rider)
        local lost = {}
        for number, piece in ipairs(rider.pieces()) do
            if piece.wheel and not piece.hidden then
                local wheel = race.addObject({ model = piece.model, pieces = { number }, x = piece.x, y = piece.y, z = piece.z, loose = true })
                wheel.setRotation(piece.heading, piece.pitch, piece.roll)
                wheel.setVelocity(0, 0, 6)
                lost[#lost + 1] = number
            end
        end
        rider.setHiddenPieces(lost)
    end

| Of a piece | |
|---|---|
| `model` | The model that it is a part of, for `race.addObject` |
| `x`, `y`, `z` | Where its middle is now, in metres |
| `heading`, `pitch`, `roll` | How the bike or object is turned, for `object.setRotation` |
| `length`, `width`, `height` | How large it is, along the bike |
| `wheel` | Whether it is a wheel that turns |
| `hidden` | Whether it isn't shown |

The largest piece is the first one, usually the tank, seat and fairing in one shell. It is hollow: with much taken off one sees into it. How many there are differs from bike
to bike, from 6 to 24, and so do their numbers: go by `wheel`, the size and the place. A pair such as both sides of the fork can be one object, `pieces = { 6, 7 }`.

An object with `pieces` has its place in their middle and turns about it. Everybody runs into it as into a box of that size, and a
loose one falls and bounces as one, so a wheel tumbles: to let it roll, move it yourself. `rider.leaveBike()` gives a bike without what is hidden.

It only looks different: a bike without wheels rides as before. Nothing comes back by itself, not even when the rider is put back on
the road: `rider.setHiddenPieces(nil)` does that. Lamps shine on as if the bike were whole, and an object with `pieces` has none. Places of
wheels are those at rest, up to a few centimetres off while the springs work. The wheels of the DMG 750 are pieces, but don't have `wheel`, as they never turn in the
original. All models of the game can be cut like this, but those of mods can't: `pieces()` gives an empty list for them.

## Values of a rider

    events.onRaceStart(function()
        for _, rider in ipairs(race.riders()) do
            rider.setValues({ gravity = 0.4, damage_dealt = 4 })
        end
    end)

The game's own numbers are multiplied by these. 1 is as usual. They stay until you change them or the race ends.

| Value | From, to | What |
|---|---|---|
| `grip` | 0.05, 10 | How well the tires hold, also when they speed up: with much of it a bike rises onto its rear wheel and can fall over. The computer's riders know it and ride more slowly in bends |
| `power` | 0, 10 | How hard the engine pulls. In the low gears the tires don't hold more than the game's own engines give, so more helps there only with more `grip` |
| `top_speed` | 0.1, 3 | How fast the bike is in each gear |
| `gravity` | 0.05, 5 | How hard they fall, and how heavily the bike stands on the road: with little of it the tires hold less, and the bike speeds up and turns less well |
| `damage_taken` | 0, 1000 | How much health blows and crashes cost them. At 0 they are never knocked out or wrecked, but they still fall |
| `damage_dealt` | 0, 1000 | How much health their blows cost other riders, and their bike when it hits one from the air or on its rear wheel |

## Riders beside the race

    events.onStep(function()
        if race.step() == 20 * race.stepsPerSecond() then
            local ahead = (race.riders()[1].distance() or 0) + 300
            local x, y, z, heading = race.trackPoint(ahead, -3)
            if x then
                local biker = race.addRider({ name = "Bo", x = x, y = y, z = z, heading = heading + 180, speed = 20, in_race = false })
                biker.patrol({ speed = 25, backward = true })
            end
        end
    end)

`x` and `y` in `race.addRider` are where they join, with the next step. They come to the ground there by themselves; `z` only decides
which one, where a road crosses another. `heading` is in degrees, 0 along `x` and 90 along `y`, and `speed` in metres a second, at most 100.

With `in_race = false` they ride along, fight and can be told all that other riders can, but have no place, finish or points, aren't in
`race.results()`, and the race doesn't wait for them. `rider.finish()` and `rider.bust()` give `false` for them. The police take no notice of them either:
`startChase` after one gives `false`, and `events.onPoliceSight` doesn't come. Behind the finish they roll out and stop. Who has crashed is put back on the road, until
the bike is wrecked. Nobody takes them away: that is up to you, with `race.removeRider`.

## Saving

    events.onFinish(function(rider)
        local wins = save.get("wins") or {}
        if rider.place() == 1 then
            wins[rider.name()] = (wins[rider.name()] or 0) + 1
            save.set("wins", wins)
        end
    end)

What you save is still there when the program starts again. It can be a number, a text, `true` or `false`, or a table of these, with
names or as a list, and tables in it. Riders and the like can't be saved, but their names can. `save.get` gives a copy: after you
have changed it, save it again. Each mod has its own, 256 KB altogether. A name has up to 100 bytes, and at most 8 tables can be in one another.
`save.set` only keeps it in memory; the file is written every few seconds if something has changed, and at the end of a race and of the program.
So saving at once whatever changes costs next to nothing, also in a piece of the HUD.

In `main.lua` it only works in events, and is that of the PC on which the race runs: online the host's. `ui.lua` has the same one
on its own PC, so there it is the player's. The file is `saves/mod_my_mod.json` beside the program. If it is damaged, the mod
begins with nothing, and the old file stays there as `mod_my_mod.damaged.json`.

What belongs to one saved game of the Big Game goes into that, with `big_game.setValue` in `ui.lua`.

## Hats, plates and other attachments

    content.addAttachment("my_mod:hat", {
        model = "my_mod:model_hat",     -- the file models/model_hat.glb
        on = AttachTo.RIDER,
        place = "head",
        for_everybody = true,
    })

An attachment is a model that hangs on a rider or a bike and moves with it. It only changes how they look: it weighs
nothing and nobody can hit it. All players see the same ones, so the mod must be of the kind `gameplay`.

| Entry | What |
|---|---|
| `model` | A `.glb` file of your mod, or one of the game's own models, such as `base:model_weapon_baseball_bat` |
| `on` | `AttachTo.RIDER` or `AttachTo.BIKE`. When he falls off, his things go with him, and the bike's stay with the bike |
| `place` | Where, from the lists below |
| `position` | `{ x =, y =, z = }`: how far from that place, in metres, at most 10 |
| `turn` | `{ x =, y =, z = }`: degrees about each axis, first x, then y, then z |
| `scale` | 1 is as large as in the file; from 0.01 to 100 |
| `for_everybody` | `true`: everybody has it from the start, computer riders too. Otherwise use `rider.attach(id)` |

A rider keeps his attachments until the race ends, also when he falls. The next race begins with those `for_everybody`
again. One rider can have 16, his bike's included. So only 16 of all mods together can be `for_everybody`; one more is an error.

### Places

Riders, on every figure:

| Place | Where |
|---|---|
| `head` | On top of the head |
| `face` | In front of the eyes |
| `chest`, `back` | In the middle of each |
| `belt` | In front, at the waist |
| `left_hip`, `right_hip` | Beside the waist |
| `left_shoulder`, `right_shoulder` | On top |
| `left_hand`, `right_hand` | In the hand |
| `left_knee`, `right_knee` | In front of the knee |
| `left_foot`, `right_foot` | On the foot |

Bikes, all of them:

| Place | Where |
|---|---|
| `plate` | At the back, where a license plate goes |
| `front` | The foremost point of the body |
| `tank`, `seat` | On top of each |
| `left_side`, `right_side` | The middle of each side |
| `front_wheel`, `rear_wheel` | The wheel's middle. What is there turns with the wheel |

The game finds these places by looking at the model, so they fit each bike. Every place has directions of its own: x points
away from the rider or bike, y to the left of that, and z up along it. On the head, the shoulders, the tank, the seat and the wheels
x is ahead; on hands and feet it goes along the fingers and toes. So a plate at `plate` looks back by itself, and
`position = { x = 0.02 }` moves it 2 cm away from the bike.

If a place isn't right on one bike, correct it, or add one of your own. This is counted from the place `from`, along its
directions; without `from` the place itself moves:

    content.setPlace("base:model_bike_dumoto_500", "plate", { position = { z = 0.05 } })
    content.setPlace("base:model_rider_sport_man", "ear", { from = "head", position = { y = 0.08, z = -0.12 } })

A place of your own is only on the models that you add it to. On others, what belongs there isn't drawn. Call `content.setPlace` before the `content.addAttachment` that uses the new place. It only works with the game's own bikes and riders.

### Your own models

The file for `my_mod:model_hat` is `models/model_hat.glb`. Its name must begin with `model_`. From Blender:

1. Make it as large as it really is: 1 unit is 1 metre. Put the point that touches the place at the origin, such as the
   middle of the brim's opening for a hat.
2. Its front must look at you when you press Numpad 1 (front view). For a plate, that is the side with the letters.
   If a program of yours writes the file: in it +Z is ahead, +X to the left and +Y up, as glTF has it.
3. Give it materials with a base color or an image. The image must be a PNG, not a JPEG, of at
   most 1024 x 1024.
4. File > Export > glTF 2.0, format "glTF Binary (.glb)". In the settings leave the images on
   Automatic (which keeps a PNG a PNG) and Compression off, and switch Apply Modifiers on.

The game shows the base color, the image and its alpha. As with its own models, light and shadow on the sides have to be in
the image: only the ground below makes all of it brighter or darker. It leaves out vertex colors, metal, roughness and glow.
At most 65,536 triangles and as many corners, 1000 objects and 16 materials, 4 million pixels for all images together, and
nothing farther than 100 m from the origin. Triangles that are seen from both sides count twice, and Blender exports all so unless you switch on Backface Culling in the material. The models of all mods together can take 256 MB on the graphics card. Fewer are
better, as everybody may wear one: a hat does well with 100 triangles. A file with a mistake stops your
`main.lua` if that uses it, as for an attachment, a vehicle or an animation. In `world.json` and `replaces` it is only left out. The log names the file and what is wrong.

### Parts that move

A model can have parts that move, wherever it is used, but for one in the place of a rider, a person or a weapon with several parts: those only move as the original does. There are three ways:

- **An animation in the file.** Animate objects or an armature in Blender, and leave Animation switched on when you export. All
  animations in the file play at the same time, over and over, each at most 60 seconds long; if several move the same part, the first of them counts. `object.setAnimation` chooses a single one. With an armature each triangle goes with the one bone that has
  the most weight; there can be 128 bones. Only moving and turning count: keys for the scale and shape keys are left out.
- **A part whose name says it.** Make it an object of its own with its origin where it turns, such as the hub of a windmill's
  blades, and give it a name that begins with `animation_`, such as `animation_blades`. It turns by itself, 90 degrees a second
  around the way ahead. To change that, give the object custom properties in Blender (Object Properties > Custom Properties), and
  switch on Include > Custom Properties when you export: `speed` in degrees a second, less than 0 for the other way round, `axis`
  as `ahead`, `left` or `up` or as three numbers, and `wind` as 1 if it goes with the wind. They mean the same as in the table
  below. If the file has an animation for that object, it does only that.
- **A part that `turns` names.** The same object with any name, and an entry in your [world.json](#worldjson). It counts more than
  what the name says.

        "objects": [{ "model": "my_mod:model_windmill", "turns": [{ "part": "blades", "axis": [1, 0, 0], "speed": 60, "wind": true }] }]

| Entry of `turns` | What |
|---|---|
| `part` | The object's name in Blender |
| `axis` | What it turns around: x is ahead, y to the left, z up. `[1, 0, 0]` if it isn't there, right for a windmill that looks ahead |
| `speed` | Degrees a second, from -3600 to 3600, 90 if it isn't there. Less than 0 turns it the other way. A script can't change it: for a rotor that stops, make two animations and choose with `object.setAnimation` |
| `wind` | `true`: `speed` is that in a storm; the less wind, the slower, down to 30 % of it without any |

What one crashes into doesn't move with them.

### What one crashes into

Without a word about it one crashes into a box around the whole model, so also into the air below the blades of a windmill. To say
it better, put a box where things are solid, and give the object a name that ends with `_collision`, such as `windmill_collision`.
Nobody sees it in the game. It counts for whatever stands in the world: props and the objects of scripts.

- It is always one upright box in the model's own directions. Of a turned object or of another shape it is the box around that, and
  of several such objects the one around all of them.
- It can be beside the middle of the model or up in the air: one rides through below it.
- A loose object, which tumbles, has it around its origin.
- A `size` in the model's entry in [world.json](#worldjson) counts more.

### Lights, smoke and sparks in a model

Objects whose name ends with one of these aren't drawn. They say where something shines or comes out. It works for every model of a
mod, also for vehicles and for those in the place of the game's own, and the World Editor shows it too.

| Name ends with | What |
|---|---|
| `_glow` | A soft light that shines all around, as large as the object |
| `_spotlight` | A beam that shines the way its face looks |
| `_blink`, `_redblink`, `_whiteblink`, `_greenblink` | A light that goes on and off, by day too. If a model has blinkers of several colors, those of the first color and the others take turns |
| `_particleEmitter` | Something flies out of it, the way its face looks: smoke, if you say nothing else |

- **Colors.** `red`, `orange`, `amber`, `yellow`, `green`, `blue`, `purple`, `pink` and `white` can stand before each of the lights:
  `lamp_blueglow`, `roof_redspotlight`. Without one it is the color of the object's material, unless that is grey, black or white.
- **The way it looks.** Use a plane, and turn its front, its normal, to where the light or the smoke should go: in Blender, Overlays > Face
  Orientation shows the front in blue. A closed shape, such as a cube, has no such side: then it is the object's own Z axis. An empty is good for
  all of them too, and looks along its Z axis; the arrow of a "Single Arrow" empty shows it.
- **On a part that moves.** Make it a child of that part, and it goes round with it: the beam of a lighthouse is a `_spotlight` whose
  parent is `animation_lamp`.
- Capital letters don't matter, nor does the `.001` that Blender adds. At most 32 lights and 16 emitters in a model.

As for the turning parts, custom properties say more, and need Include > Custom Properties when you export:

| Property | For | What |
|---|---|---|
| `color` | Lights | Such as `#ff8000`, or a color chosen in Blender |
| `size` | Lights | How large the glow is: 1 is usual, 0 none, 20 the most |
| `halo` | Lights | How large the round shine is that one sees from far away: 1 is usual, 0 none, 6 the most |
| `reach` | `_spotlight` | How far it shines, from 1 to 100 metres. Usually 25 |
| `angle` | `_spotlight` | From the middle of the beam to its edge, from 1 to 80 degrees. Usually 25 |
| `intensity` | Lights but `_glow` | How bright the light on the road and on things is, and the beam in the air: 1 is usual, 0 none, 20 the most. A searchlight from high up needs about 5 |
| `seconds` | Blinkers | Once on and off, from 0.1 to 60. Usually 1 |
| `effect` | `_particleEmitter` | `smoke`, as from a chimney, one of the game's own such as `sparks`, `dust` or `water`, or an [effect](#effects) of a mod: `my_mod:effect_fire` |
| `per_second`, `life`, `speed`, `spread`, `area`, `size`, `end_size`, `color`, `end_color`, `opacity`, `end_opacity`, `gravity`, `drag`, `spin` | `_particleEmitter` | Changes the effect, as in the file of an [effect](#effects). Of the game's own effects only `per_second`, `life`, `speed`, `spread` and `size`, which is then how many times as large |

`_glow` and `_spotlight` shine when it is dark, as all lamps do. If the model's entry in [world.json](#worldjson) has `lights`, or a script uses
`content.addLight` for it, those take the place of the lights in the file.

### Replacing the game's own

`replaces` in the `mod.json` puts your models in the place of the game's, and needs no script:

    "replaces": {
        "base:model_car_taxi": "my_mod:model_taxi",
        "base:anim_rider_sport_wheelie": "my_mod:anim_wheelie"
    }

It works in gameplay and in visual mods. A visual one changes it only for its player, also online. They only look different: how a
bike rides and what one crashes into stay as they are. If two mods replace the same thing, the last one wins.

Make it like any other model: its front looks at you in Blender's front view, it stands on the ground, and its origin is below its
middle. The game puts it where the original stood. Its lights, turning parts and `ignore_lighting` come from its entry
in `world.json`; without `lights` it keeps those of the original. Only a gameplay mod can have a `world.json`: in a visual one the model keeps the original's lights, and parts move only with an animation in the file. Some things need objects with certain names:

| What | Objects |
|---|---|
| Bikes | `front_wheel` and `rear_wheel`, each with its origin at the axle, turn as they ride. The rear one goes where the original's is. Without them the wheels stand still |
| Riders and people | `torso`, `left_upper_arm`, `left_forearm`, `right_upper_arm`, `right_forearm`, `neck`, `head`, `left_thigh`, `left_lower_leg`, `right_thigh`, `right_lower_leg`, as objects or as bones. Whatever is on none of them goes with the torso. The model has to sit as the original does on its bike, with the origin in the same place, and people have to stand as theirs do: begin with the original. A material called `skin_head` or `skin_torso` shows the clothes of whoever it is |
| Weapons | `grip`, `part_2`, `part_3` and `part_4` for those that swing, such as the chain |

The menus have finer models of bikes and riders, such as `base:model_bike_dumoto_500_menu`. Your bike is in the menus too;
replace that one as well if you have a finer one yourself.

The file for `my_mod:anim_wheelie` is `anims/anim_wheelie.glb` or `anims/anim_wheelie.json`, made as in [New animations](#new-animations). All of its bones
count, and the game decides how fast it plays. The animations of weapons can't be replaced.

### A model for one rider

`replaces` changes all riders that have the same model. To change only some, let a gameplay mod add the model, and give it to whom you like:

    content.addRiderModel("my_mod:clown", { sport = "my_mod:model_clown", cruiser = "my_mod:model_clown_cruiser" })

    events.onRaceStart(function()
        race.riders()[1].setModel("my_mod:clown")
    end)

The files are made like those that replace a rider: the same names for the parts of the body, `sport` in the pose of
`base:model_rider_sport_man` and `cruiser` in that of `base:model_rider_cruiser_man`. Without `cruiser` the first one is on both. It
can change in the middle of a race too, and all players online see it. Only the look changes: he rides, fights and falls as before, his
animations are the same, and what he wears stays at the places of the usual rider. The menus show him as he was.

### New animations

A new movement for riders, such as a raised fist, is a file in the folder `anims` whose name begins with `anim_`. In it are
objects or bones with the names of a rider's from the table above, and one animation of at most 60 seconds. Those that keep
still in it go on with what the rider does anyway: animate only an arm, and he still leans into the turns. It begins and
ends softly by itself. The bones' rest pose has to be how a rider sits on his bike: only how they move from there counts. Without Blender any
program that writes glTF will do: nodes with those names, each a child of the one it hangs on (`torso`, on it the upper arms, thighs and `neck`,
then the forearms, lower legs and `head`), and turns for those that move. The same file can be in both of the groups below.

    content.addAnimation("my_mod:fist_pump", { animation = "my_mod:anim_fist_pump" })
    content.addToGroup("base:rider_finishes", "my_mod:fist_pump", { weight = 2 })

    events.onFinish(function(rider)
        rider.playAnimation("my_mod:fist_pump")
    end)

It is only seen, and changes nothing about how he rides. It ends when its time is over, when he falls, is stunned or blinded, or strikes.

People at the road can make them too, with `person.playAnimation("my_mod:wave")`: those made for people on foot, and riders' as well, but these know
nothing of standing upright. Whoever walks walks on: animate only the arms and the head, and the legs do as they did. Let them stand with `person.stand(seconds)` first if the whole
body takes part. It ends when they are knocked down. Groups, `playFrom` and the option `cruiser` are only for riders.

Of a group, one is picked by chance. The game has two, in which its own movements are too:

| Group | When |
|---|---|
| `base:rider_taunts` | He shakes his weapon at somebody. The original has 4 |
| `base:rider_finishes` | He finishes and cheers or is angry. The original has 2. He stays as he is at its end |

Any other name makes a group of your own, for `rider.playFrom("my_mod:joy")`; other mods can add to it. `rider.playFrom` picks only among what mods have added, also in the game's two groups; a group to which nobody has added anything is an error.

| Option of `content.addToGroup` | What |
|---|---|
| `weight` | How often it comes: 1 if it isn't there, as often as each of the original's. At most 1000 |
| `seat` | `SeatKind.SPORT` or `SeatKind.CRUISER`: only on such bikes |
| `min_speed`, `max_speed` | Only at such a speed, in metres a second |

### The Animation Maker

"Animation Maker" in the main menu (switch it on under Settings, Dev) makes such movements without Blender. Choose a part of the body with a click or in the list, turn it
with the rings (`R`, then `X`, `Y` or `Z` and a number, as in Blender), go on along the timeline and turn it again: each turn makes a key,
and between the keys it goes on smoothly. The torso takes the whole body with it and can be moved too (`G`). "Start from" begins with one of the
game's own animations, on top of which your turns come. "Ride along" shows it as a race does. "Save" writes `anims/anim_<name>.json` into the
mod that you choose, or into a new one, `my_animations`, and the lines for `content.addAnimation` and `content.addToGroup` into its `main.lua`. If that has lines of
yours, it stays as it is, and "Copy the mod's lines" gives them to you to paste. If it has an `anims/anim_<name>.glb`, that one would be
used instead, so the name has to be another one. Everything works with the mouse, the keys and a gamepad.

What a script lets people on foot make is a file like these, with `"for": "foot"`, and a line for `content.addAnimation`. The Animation Maker saves one that is made for them in another way: it takes the place of one of the game's: of the one that it starts from, or else
of how they walk. "Save" then adds it to `replaces` in the `mod.json`.

The file can be written by hand too:

    {
        "for": "sport",
        "seconds": 1.2,
        "end": "stops",
        "from": "base:anim_rider_sport_taunt",
        "mirrored": true,
        "keys": [
            { "at": 0, "bones": { "head": [0, 0, 0] } },
            { "at": 0.5, "move": [0, 0, 0.05], "bones": { "head": [0, 10, 30], "torso": [0, 0, 5] } }
        ]
    }

| Entry | What |
|---|---|
| `for` | Who it was made with: `sport`, `cruiser` or `foot`. The other kind of rider can play it too. `sport` if it isn't there |
| `seconds` | How long it takes, from 0.1 to 60. Needed |
| `end` | `stops`: he goes on as usual. `stays`: he stays as he is then. `repeats`: it begins again. Both last until a script stops it with `rider.stopAnimation()`, or he falls, is stunned or blinded, or strikes. In the game's group of taunts every one stops. `stops` if it isn't there |
| `from` | One of the game's animations of riders or people. Only its name is in the file: what it does comes from the player's own ROM. It is stretched to `seconds` |
| `mirrored` | `true`: left and right of that one are swapped |
| `keys` | At most 1000, each later than the one before. `at` is in seconds. `bones` has degrees around `x`, `y` and `z` for each bone that it turns, from how he sits or from what `from` does: `x` is ahead, `y` left and `z` up. A bone turns around its joint, and what hangs on it goes along. `move` shifts the whole body, in metres, at most 2 |

Bones without a key go on with what he does anyway, unless `from` moves them. Before a bone's first key and behind its last one it is as in that key; in one that repeats
it goes on from the last to the first. A file with a mistake isn't used, and the log says what is wrong.

### An example without a file

The game brings no attachments of its own: without a mod nobody wears anything. A bat on the back of whoever leads needs no
file, as the bat is one of the game's:

    local BAT = "my_mod:bat"
    content.addAttachment(BAT, {
        model = "base:model_weapon_baseball_bat",
        on = AttachTo.RIDER,
        place = "back",
        -- It is made to lie along x. Now it stands across the back, a little away from it.
        position = { x = 0.05, y = -0.13, z = -0.18 },
        turn = { y = -55, z = 90 },
    })

    events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            if rider.place() == 1 then
                rider.attach(BAT)
            else
                rider.detach(BAT)
            end
        end
    end)

## Sounds, music and effects

    events.onRaceStart(function()
        for _, rider in ipairs(race.riders()) do
            if rider.control() ~= RiderControl.PLAYER then sound.play("my_mod:sound_siren", { rider = rider, loop = true, volume = 0.6 }) end
        end
    end)
    events.onBlow(function(blow)
        sound.play("base:crash_sounds", { rider = blow.rider, pitch = -3 })
        effects.play("my_mod:effect_stars", { rider = blow.rider, position = { z = 0.8 } })
    end)

Surround sound needs nothing from you. Every sound has its place and moves with its rider, and the game finds the right speakers for
stereo, headphones, 5.1 and 7.1, and makes it quieter with the distance:

| Option | What |
|---|---|
| `rider` | It comes from there, wherever he rides. The player's own rider is always heard from the front |
| `vehicle` | The same for a car or truck |
| `object` | The same for one of the objects that mods put into the race |
| `at` | `{ x =, y =, z = }` in metres: it stays there. So also for the voice of a person: take `person.position()`. Only one of these four |
| none of them | It comes from the front and is as loud everywhere, such as a voice that announces something. Only then a stereo file is heard in stereo |
| `volume` | From 0 to 1, which is the usual one |
| `pitch` | Semitones up or down, from -48 to 48 |
| `range` | In metres, up to 10000: from there on nothing is heard. Usually 130 |
| `loop` | `true`: over and over until `sound.stop(number)`, the end of the race, or its rider, vehicle or object leaves |

In `main.lua` everybody in the race hears it, online too and equally loud, and it is in replays. In `ui.lua` only the player on this PC does, and it
works in the menus too; whatever has a `rider`, `vehicle`, `object` or `at` belongs to the race: while that is paused it waits, and is heard after it.

A file is `sounds/sound_siren.ogg` for `my_mod:sound_siren`, and `songs/song_night_ride.ogg` for `my_mod:song_night_ride`. Both can be
`.ogg` (Vorbis, not Opus) or `.wav`, with one channel or two. A sound lasts at most 5 minutes and a song 30. The game's own work
as well: `base:sound_cow_1`, `base:song_1`. All their names are in `src/assets/asset_names.inc`, in small letters.

`replaces` in the `mod.json` puts yours in the place of the game's, also in a visual mod:

    "replaces": { "base:sound_cow_1": "my_mod:sound_cow", "base:song_1": "my_mod:song_night_ride", "base:effect_sparks": "my_mod:effect_stars" }

What goes on in the game, such as an engine, goes on with your file too: its end should fit its beginning.

### Groups of sounds

For many things the game picks one of several sounds by chance. You can add yours to them, or make a group of your own:

    "sound_groups": {
        "base:crash_sounds": ["my_mod:sound_crunch", { "sound": "my_mod:sound_wilhelm", "weight": 0.1 }],
        "my_mod:horns": ["my_mod:sound_horn_1", "my_mod:sound_horn_2"]
    }

Each of the game's own has the weight 1; one with 2 is heard twice as often. All mods can add to the same group. `sound.play` takes a
group as well, and everybody hears the same one of it. The game's groups are `base:landing_sounds`, `base:crash_sounds`,
`base:blow_sounds`, `base:smack_sounds`, `base:spray_sounds`, `base:zap_sounds`, `base:swing_sounds`, `base:wrecked_sounds`,
`base:busted_sounds`, `base:busted_by_man_sounds`, `base:busted_by_woman_sounds`, `base:policeman_shouts` and `base:policewoman_shouts`, and
of the riders' voices `base:sport_man_light_cries`: with `sport` or `cruiser`, `man` or `woman`, and `light`, `hard` or `knocked_out`.

### A voice for one rider

What a rider cries when he is struck comes from the groups above, by his clothes. A gameplay mod can give a voice of its own to whom it likes:

    content.addVoice("my_mod:clown", { light = "my_mod:clown_giggles", hard = "my_mod:clown_cries", knocked_out = "my_mod:clown_cries" })

    events.onRaceStart(function()
        race.riders()[1].setVoice("my_mod:clown")
    end)

Each is a group of sounds, one from your `mod.json` or one of the game's. `light` is for a tapped punch, `hard` for all other blows and `knocked_out` for the
last one, and for a jammed wheel. What you leave out sounds as usual. The sounds can be long, whole sentences too: when the next one comes, it cuts off the one before.
All else that he should say, such as when he overtakes somebody, you play yourself, with `sound.play` and `rider`.

### Effects

An effect is many small pictures that fly around: smoke, fire, sparks. `effects.play` needs a `rider`, a `vehicle`, an `object` or a place `at`. With a rider
`position` moves it: `x` metres ahead of the middle of his bike, `y` to its left and `z` up. With a vehicle the same from its middle on the ground, with an object from its foot. `size = 2` makes the pictures twice as
large, and with `loop = true` it goes on until `effects.stop(number)`. `my_mod:effect_fire` is the file `effects/effect_fire.json`:

    {
        "picture": "my_mod:sprite_flame",
        "per_second": 40, "seconds": 2, "life": [0.4, 0.8],
        "speed": [1, 3], "direction": [0, 0, 1], "spread": 20,
        "size": 0.4, "end_size": 0.1, "color": "#ffd040", "end_color": "#ff2000", "end_opacity": 0,
        "ignore_lighting": true
    }

| Name | What |
|---|---|
| `picture` | A `.png` of at most 1024 pixels, here `sprites/sprite_flame.png`, or one of the game's. Without it a puff of smoke |
| `count` | So many at once when it begins, up to 1000 |
| `per_second`, `seconds` | So many more in each second, up to 1000, for so long, at most 600. With `loop = true` they go on; else none of them come without `seconds`. It needs `count`, `per_second` or both |
| `life` | How many seconds each one lasts, from 0.01 to 60. A number, or two to pick any between them. Usually 1 |
| `speed` | Metres a second when it begins; also a number or two. Usually 0: then it stays where it is, and `direction` and `spread` do nothing |
| `direction`, `spread` | `[ahead, left, up]`, or with `at` along the world's x, y and z; usually up, and how many degrees away from there: 0 is straight, 180 everywhere, as usual |
| `area` | They begin up to so many metres away from the place, to each side |
| `size`, `end_size` | How wide in metres, at the beginning and at the end of its life. Usually 0.5 |
| `color`, `end_color`, `opacity`, `end_opacity` | The picture's colours times this one; the opacity from 0 to 1 |
| `gravity` | How fast it falls: 9.8 is a stone's, less than 0 rises |
| `drag` | How much of its speed it loses in each second, 0 to 1 |
| `bounce` | How much of its speed it springs back from the ground with, 0 to 1. Without it, it goes through |
| `keeps_speed` | How much of its rider's speed it begins with, 0 to 1 |
| `spin` | Degrees a second that it turns, to either side; a number or two |
| `ignore_lighting` | `true`: as bright at night, such as fire |

An `end_` value that isn't there is the same as at the beginning, the opacity is 1, and all other numbers are 0.

The game's own are `base:effect_clods`, `base:effect_clod_puff`, `base:effect_dust`, `base:effect_smoke`, `base:effect_water`, `base:effect_bark`,
`base:effect_wood`, `base:effect_grass`, `base:effect_sparks`, `base:effect_mace` and `base:effect_zap`. An effect in the place of one of them
only gives it its picture, sizes and colours; how it flies stays.

### Tire marks

Wheels leave marks when they slide. A mod can ask for more of them, for whatever it likes: a burnout, a hard landing, a trail behind
somebody. Here the rear wheel leaves marks as long as the player holds a button of the mod's:

    local burnouts = {}
    events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            local name = rider.name()
            if rider.isPressed("burnout") and not burnouts[name] then
                burnouts[name] = marks.start({ rider = rider, front = false })
            elseif not rider.isPressed("burnout") and burnouts[name] then
                marks.stop(burnouts[name])
                burnouts[name] = nil
            end
        end
    end)

`marks.start` needs a `rider` or a `vehicle`. Both wheels, or all four, leave marks unless you say `rear = false` or `front = false`.
There are none in the air or in water. A car in the traffic leaves none: take it over first, see "Free cars". It ends by itself
when the rider or the vehicle leaves the race.

`marks.add` puts one mark somewhere, in metres. It lies flat on the ground below, also on a slope; `z` only decides which ground,
where a road crosses another. `heading` is the way it runs, in degrees as in `race.things`. It is as wide as that of a bike's rear wheel,
with `front = true` as that of its front wheel, and `size = 2` makes it twice as large. The game's own marks lie 0.72 metres apart, so
put them that close for an unbroken line.

Marks stay until the race ends, the newest 50,000 of each sort. They are only to be looked at: nobody rides differently on them. Whoever
joins a race later doesn't see those from before.

## Maps of your own

A gameplay mod can bring whole maps. Each is a world of its own: a race on it doesn't have the original's island, and the original's
stays as it is. Once a mod has one, "Map type" appears on the Thrash page. Online there are none yet.

The file for `my_mod:map_valley` is `maps/map_valley.json`:

    {
        "name": "Green Valley",
        "picture": "images/valley.png",
        "ground": ["models/valley_ground.glb"],
        "surfaces": { "Asphalt": "road", "Cliff": "wall", "Leaves": "none" },
        "races": [
            { "name": "Valley run", "points": [[0, 0, 5], [300, 40, 6], [600, 0, 4]], "width": 12, "loop": false }
        ],
        "props": [{ "model": "base:model_cow_spotted", "place": [40, 25, 5.2] }]
    }

| Entry | What |
|---|---|
| `name` | What the menu calls it, at most 40 letters |
| `picture` | A `.png` with the overview for the menu, at most 1024 x 1024. It can be left out |
| `ground` | 1 to 64 `.glb` files, which together are the ground. In metres, with the middle of the map at the origin |
| `solid` | The same for a second ground that nobody sees. If there is one, `ground` is only seen, and `solid` is what one rides on and crashes into: simpler and smoother, such as walls without windows. It can be left out |
| `surfaces` | What the materials are, by their names in Blender: `road`, `dirt_road`, `shoulder_dirt`, `shoulder_grass`, `shoulder_rock`, `dirt`, `grass`, `rock`, `water`, `building`, `trees`, `wall`, or `none` for what one goes through. A material that isn't here is what its name sounds like, else `grass` |
| `races` | Ways over roads that the ground already has, with the entries of `roads` in [world.json](#worldjson). A race has to be at least 300 m long. With `loop` it is for laps, tag and deathmatch, else for races to the finish |
| `roads`, `props`, `zones`, `objects` | As in [world.json](#worldjson). A road here is laid on the ground, and with `race` it is a race too |

Whatever is steeper than about 70 degrees is a wall, whatever its material. Colors on the corners of the ground are shown, unlike those of
other models. Riders and vehicles are lit by the color of the ground under them. Ground without colors is fully bright. Each ground file can have 2 million triangles and 1000 materials, and the map can reach 30 km from its middle.

## world.json

A gameplay mod can add things and roads to the world with a file `world.json` beside its `mod.json`. Every mod has its own: the
game loads those of all mods, in the order in which the mods load, and all of them together are the world. The easiest way to
make one is "World Editor" in the main menu (switch it on under Settings, Dev), which writes it. Choose the mod at the bottom of its panel, or the last one there
for a new mod; what other mods have placed is shown, but only its own mod can change it. Without such a mod the world is
exactly the original's.

    {
        "objects": [
            { "model": "my_mod:model_statue", "shape": "box", "size": [1.2, 1.2, 4], "lights": { "glow": [[0, 0, 4.2, 2, "#ff2020"]] } }
        ],
        "props": [
            { "model": "base:model_car_taxi", "place": [-7017, 1908.1, 75.9], "turn": [0, 0, 90], "scale": [2, 2, 2] },
            { "model": "my_mod:model_statue", "place": [-7030, 1910, 75.9] }
        ],
        "roads": [
            {
                "name": "Shortcut",
                "points": [[180, -900, 12], [200, -600, 10, 8], [150, -300, 11]],
                "race": true, "loop": false, "width": 12.5, "look": "two_lanes",
                "start_hook": { "straight": 30 }
            }
        ]
    }

Places are in metres. An entry with a mistake is left out and the log says why; the others stay. One whose model is gone is left
out too. The editor keeps both in the file.

| Entry of `props` | What |
|---|---|
| `model` | One of the game's own things, such as `base:model_car_taxi`, or a model of a mod |
| `place` | x, y and z of its foot |
| `turn` | In degrees: to the side, up or down, and to the left. `[0, 0, 0]` if it isn't there |
| `scale` | Along its own x, y and z, from 0.1 to 10. What one crashes into and its lights grow with it. A round post is as thick both ways: the first number counts |

At most 5000 props, 100 roads, 100 races and 500 objects in each file.

`objects` says what the mod's own models are like. The file for `my_mod:model_statue` is `models/model_statue.glb`, made as
under [Your own models](#your-own-models), with its origin where it stands on the ground. It needs no entry here: then one
crashes into the box that the file has for that, see [What one crashes into](#what-one-crashes-into), or else into one around it.

| Entry of `objects` | What |
|---|---|
| `shape` | `box` (the default), `post`, which is round and upright, or `none`, so that one goes through it |
| `size` | Along its x (ahead), y (to the left) and z (up), in metres, around its origin. Each from 0.01 to 200. Without it that of the model's `_collision` box, or else of the whole model. A post is as thick as the larger of the first two |
| `lights` | As in the files in the folder [objects](#lights-and-the-folder-objects). They take the place of [those in the model](#lights-smoke-and-sparks-in-a-model) |
| `ignore_lighting` | `true`: always in its full colors, day and night |
| `turns` | Parts that turn, at most 32, see [Parts that move](#parts-that-move) |

A thing that leans is still hit as if it stood upright. To place models of another mod, name that mod in `needs`.

### Zones

`zones` are places where something can happen. Nobody sees one in a race and nobody hits it: it only tells your `main.lua` who
rides into it and out again.

    "zones": [{ "name": "my_mod:cow_crossing", "shape": "cylinder", "place": [180, -900, 12], "radius": 10, "height": 6 }]

    events.onZoneEnter(function(event)
        if event.zone == "my_mod:cow_crossing" then
            event.rider.addScore(50)
        end
    end)

| Entry of `zones` | What |
|---|---|
| `name` | What scripts know it by. Several can have the same: then all of them do the same, each by itself |
| `shape` | `cylinder`, an upright one. There is no other yet |
| `place` | The middle of its floor |
| `radius`, `height` | From 0.5 to 1000 metres. 10 and 6 without them |

A rider is where `rider.position()` says, so also when he runs beside his bike. Whoever starts inside a zone enters it with the
first step. Whoever is put somewhere else, more than 20 metres away, doesn't ride through what lies between, and whoever is
taken out of the race isn't said to leave. All mods are told about all zones. With `{ all = true }` behind the function,
vehicles, people and objects count too, as `event.vehicle`, `event.person` and `event.object`; that is more work for the computer. At most 500 zones
in each file.

### Races

`races` are races over any roads, the game's own and those of the file. The points are where they go through, and the way
between two of them is the shortest along the roads. In the editor "New race" on the page "Races" opens a window for one: click
points along the roads, and the way and its length are there at once.

    "races": [{
        "name": "Night Shift", "points": [[180, -900, 12], [820, -310, 15], [1650, 40, 11]], "level": 2, "big_game": true,
        "riders": 10, "aggression": 2, "police": 3, "weather": { "rain": 0.5, "clouds": 1 }, "sun_height": -24
    }]

| Entry of `races` | What |
|---|---|
| `name` | What players see. At most 40 letters |
| `points` | From the start to the finish, at most 100. The race has to be at least 300 m long |
| `circuit` | `true`: it goes on from the last point to the first, for laps, tag and deathmatch |
| `big_game` | `true`: it is also behind the other races of its level in the Big Game. It pays like the last of them, and nobody needs it for the next level. Not for a circuit |
| `level` | In which level's list it is, 1 without it. 6 or more: in the list "Custom" |
| `bike_level` | From 1 to 5: whose bikes and riders it has, if not those of `level` |
| `riders`, `skill` | How many riders the computer brings, 0 to 200, and how good they are, 0 to 1 |
| `aggression` | How often these hit and kick: 1 is as in the original, 0 never, at most 10 |
| `police` | How many can be on the road at once, 0 to 50 |
| `people_per_km`, `vehicles_per_km` | 0 to 100 |
| `weather` | As in `setup.setWeather` |
| `sun_height` | The time of day, -90 to 90 as in `sky.changeSun` |

Only `name` and `points` are needed. What isn't there is as the player has chosen it. The track is `my_mod:race_1` if it is the
first in `races`, and so on. A race to which no way leads any more, for example because its road is gone, is left out, and the log
says so.

### Roads

| Entry of `roads` | What |
|---|---|
| `name` | What players see if it is a race. At most 40 letters |
| `points` | The road goes through all of them in a smooth curve. A fourth number, from 0 to 200, lifts it so many metres above the ground: for ramps and bridges. At most 500 |
| `loop` | `true`: it goes on from the last point to the first |
| `race` | `true`: it is a race too, from the first point to the last, or in laps if it is a loop. It needs 300 m. Its track is `my_mod:road_1` if it is the first in `roads`, `my_mod:road_2` if it is the second, and so on, counting those that are no race too |
| `lamps` | Street lamps that stand along it by themselves: `{ "every": 80, "sides": "in_turns", "model": "base:model_street_lamp_arm_1" }`. `every` is in metres, from 10 to 3000, 50 without it; `sides` is `both`, `in_turns`, `left` or `right`; `model` is any model that can stand in the world. None stands on another road, in front of a junction or in the air |
| `width` | From 3 to 40 metres |
| `look` | Which of the game's own roads it looks like, see below |
| `start_hook`, `end_hook` | The first or the last point is on the edge of another road, and there is a junction, see below |
| `color`, `line_color` | Such as `"#4a4a50"`. Only for `painted` |
| `middle` | `none`, `dashed`, `solid` or `double`. Only for `painted` |
| `edge_lines` | `true` or `false`. Only for `painted` |

Only `name` and `points` are needed. Without the others the road is 12 metres wide and looks like the game's two lanes with a
dashed middle line and edge lines. It is neither a loop nor a race.

`look` names pictures that the player's own game has; no picture is in the file:

| `look` | What | As wide in the game |
|---|---|---|
| `two_lanes`, `two_lanes_dashed` | Country roads with white edge lines, the middle line double or dashed | 12.5, 12 |
| `three_lanes`, `turn_lane` | One lane more, on one side or in the middle | 21 |
| `four_lanes` | A highway with edge lines | 23.5 |
| `street`, `street_dashed`, `four_lane_street`, `five_lane_street`, `six_lane_street` | In the city, most without edge lines | 10.5, 12, 24, 24, 35.5 |
| `dirt` | A dirt road. One rides on it as on the game's | 10.5 |
| `plain`, `plain_edge_lines` | Asphalt without lanes | 12 |
| `painted` | Drawn with `color`, `line_color`, `middle` and `edge_lines` | any |

The picture is stretched to the road's `width`. Without `look` the game chooses: a road with a `color` or `line_color` of its own is
`painted`, and any other one gets the look that comes nearest to its `width`, `middle` and `edge_lines`.

A hook is `{}` for one of the game's roads, or `{ "road": "Shortcut" }` for another road of the same file, by its `name`. The point
is moved onto that road's edge when the game starts, if the edge is at most 10 metres away, or 100 metres for a road with a name.
The road leaves at a right angle and goes straight on for `straight` metres, from 0 to 200, 20 if it isn't there; then it bends
to the next point. At the end of a road that stops it goes on in the same direction. The corners are rounded, the old edge line
ends there, and one rides across without a step. If there is no road near, if the hillside beside it is too steep, or in a tunnel,
the log says so and the end stays as it would be without the hook. A loop has no hooks, and two roads can't both be hooked onto
each other.

In the editor an end snaps to a road that is near the mouse, and a green mark shows where; hold Alt to place it freely, or switch
"Snap" off. "Hook the ends" does it for a road that is there already. Beside another junction it keeps far enough away from
that one, and when a whole road is moved, the ends that are hooked onto it go with it.

The original's ground stays as it is: the road lies over it, its sides have the picture of the ground beside them and go down
into it, and riders are on the road wherever there is one. Walls and things that stand in its way stay there. Online everybody needs the same worlds and models, which they
get from the host with the mods.

## Lights and the folder objects

Every bike, vehicle, street lamp and other thing beside the road has a JSON file in the folder `objects`, beside the program,
such as `bike_dumoto_500.json`, `car_taxi.json` and `street_lamp.json`. The game writes them from the player's ROM at its first
start; delete one and it comes back. `lights` has the places of its lights and `bones` those of the model's parts, in metres.
Bikes also have all of their tuning, vehicles their size and a `scale` of their speed. `ignore_lighting`: true
keeps the thing in its full colours day and night. A change counts from the next start on.
Online everybody needs the same files, except for lights and bones, which are only looks.

A light is `[x, y, z]`, or `[x, y, z, 2]` with a glow twice as large as usual, or `[x, y, z, 2, 90]` if it is also turned 90 degrees to the left,
or `[x, y, z, 2, 90, 3]` if its halo is three times as large as usual too. See "Halos".
A colour of its own comes last, as in `[x, y, z, "#ff2020"]` or `[x, y, z, 2, "#30ff60"]`.
`lights` has a list for each kind: `head`, `tail`, `street`, `lantern`, `glow`, `signal_red`, `signal_amber`, `signal_green`, `crossing_left`,
`crossing_right`, `warning`, `arrow` and `blinker`. One thing can have 32 lights, and the glow is from 0 to 20.
The pictures on the walls of buildings have files too, such as `texture_b_apartment_2s_05.json`: `windows` has the left, top, right and
bottom of each window in the picture's pixels, and `glow` says how far the light goes around them. All walls with that picture
have these windows.

### Halos

From 20 metres on a lit lamp gets a soft round halo in its colour, which is full at 50 metres. It never gets smaller than a few
pixels, so that the lamp can be seen from far away; fog and whatever stands before the lamp hide it. By day it is faint.
Street lamps and signals have large ones, blinkers and the head and tail lamps of vehicles small ones.
Each light has its own: 0 is none, 1 the usual one for its kind, and up to 6 a larger one. A file that says nothing about it means
the usual one, or none for a light whose glow is 0 and for the head and tail lamps of bikes.
"Halo far away" in the Object Editor changes it. Lit windows glow beyond their walls by themselves, fully from 70 metres on. Players can switch all halos
off with "Light halos" in the graphics settings; then a mod's are gone as well.

A `blinker` is one of the lights on top of a police car. It shines day and night, whatever `race.setVehicleLights` says. The game
finds those of the original in the animated pictures of the police and the ambulance, and also in those of a mod's own models:
a spot that goes on and off gets one, in its colour and its rhythm. It glows from near and from far, and at night it lights the road and what is around it.
One that you place somewhere else is on for half a second and off for half a second, and those with another colour than the
first one shine in between. `content.addLight` takes the place of all lights that the thing had, so add the blinkers again
if a police car should keep them:

    content.addLight("base:model_car_police", LightKind.BLINKER, { position = { x = -0.14, y = 0.47, z = 1.9 }, glow = 1.25, color = { red = 1, green = 0.15, blue = 0.15 } })
    content.addLight("base:model_car_police", LightKind.BLINKER, { position = { x = -0.15, y = -0.7, z = 1.83 }, glow = 1.25, color = { red = 0.3, green = 0.3, blue = 1 } })

Things throw shadows in the light of lamps, as they do in the sun's: riders, vehicles, people, trees, signs and the objects of mods. No
script is needed, and the player's switch "Blocky shadows" is for them too. A lamp makes none of the thing that it is on, nor of anything
else whose middle it is that close to, so a head lamp isn't hidden by its own bike. The 16 lamps that light the most within 100 metres of
the camera have shadows. A `SPOT` lights the ground wherever it meets it, so it may also be on something that flies.

The easiest way to place lights is "Object Editor" in the main menu (switch it on under Settings, Dev): choose a thing, choose "Head lamp" and click on "Place this light", then on the thing. "Mark a window" marks one with two clicks, on a building or on anything else. "Color" gives the next light a colour of its own, such as a red "Only a glow" for the top of a tower.

Lamps, lit windows and the lights of bikes and vehicles need no mod: they shine by themselves as soon as it is dark enough, at night
as well as in a dark storm, and the brighter it gets the weaker they are, until by day there is nothing to see. So their switches are on
from the start, and `race.streetLights()` or `rider.hasLights()` give `true` by day too. Signals are off until a mod switches them on.
A mod has the last word. To have a power cut at night:

    events.onRaceStart(function()
        race.setStreetLights(false)
        race.setWindowLights(false)
    end)

Every player has a button for the lights of his own bike, `H` or pressing the left stick
unless he has chosen another one. A mod that calls `rider.setLights` in every step would undo that at once. The computer's riders never switch theirs by themselves.
Whoever joins the race later has them on, unless the mod switches theirs too.

To try them without a mod, switch on "All lights (F4)" under Settings, Dev, and press F4 in a race: it switches all of them on or off, but for the signals and for whatever has been switched by itself.

Single ones can be switched too, and then the switches for all don't count for them:

    local lamp
    events.onRaceStart(function() lamp = race.things("base:model_street_lamp")[1] end)
    events.onStep(function()
        local is_on = race.step() % 6 < 3
        local car = race.vehicles()[1]
        if car then car.setLights(is_on) end
        if lamp then race.setThingLights(lamp, not is_on) end
    end)

| | |
|---|---|
| `rider.setLights(on, kind)` | Their bike |
| `vehicle.setLights(on, kind)` | A car, truck, police car or free car |
| `object.setLights(on, kind)` | An object of `race.addObject` or `race.takeThing`. One that was taken keeps the lights it had, also when it is put back |
| `race.setThingLights(thing, on, kind)` | Anything beside the roads |

`on` is `true`, `false`, or `nil`: as the switches for all say again, which are `race.setVehicleLights`, `race.setStreetLights` and
`race.setSignal`. Bikes have no switch for all, so for their lamps `nil` is as from the start: on when it is dark.
Without `kind` it is for all lamps: `LightKind.HEAD`, `TAIL`, `STREET`, `LANTERN`, `GLOW` and `SPOT`. With one it is for this kind only, and that
can be a signal too, such as `LightKind.RED`. A kind that the thing has no lights of does nothing. For things beside the roads
`race.setSignal` with a `thing` does the same, and without one it counts for all of these things again; vehicles, objects and bikes keep what they were told by themselves.
The blinkers of the police and ambulances are on by themselves: `car.setLights(false, LightKind.BLINKER)` switches those of one car off,
the lamps on its roof as well as their glow, and `nil` on again. The same goes for a mod's own models whose animated pictures have such lamps.
The windows of buildings can only be switched all at once.

This is fast enough to flash. Each change is one step long at least, and online everybody sees each of them for as many steps as on the
host's PC, some moments later; only now and then a bad connection cuts one short. What is switched to what it is already costs nothing online. `race.things` goes through the whole
world, so call it once as above, not in every step. What single ones were told, and the signals, end with the race; the three
switches for all vehicles, street lamps and windows stay as they are.

### Where the lights are

`main.lua` and `ui.lua` can both ask where lights and glows are, such as for moths around a lamp or a rider who looks into a beam:

    for _, light in ipairs(race.lightsNear(rider, 40)) do
        if light.on and light.kind == LightKind.LANTERN then
            draw.sprite("my_mod:images/moth", light.x, light.y, light.z, { width = 0.1 })
        end
    end

| | |
|---|---|
| `x`, `y`, `z` | The middle of the light, in metres in the world. It moves, turns and grows with what it is on |
| `kind` | A `LightKind`. `GLOW` is only a glow in the air, such as an object named `_glow` in a model |
| `on` | Whether its switches are on, as `hasLights` says. Lamps shine only when it is dark; signals and blinkers by day too |
| `direction` | `{ x, y, z }`, the way it shines, with length 1. `nil` for `GLOW` and `BLINKER`, which shine to all sides |
| `color` | `{ red, green, blue }`, each from 0 to 1 |
| `glow`, `halo`, `intensity` | As in `content.addLight`: 1 is usual for its kind. The `intensity` of a `GLOW` is 0, as it lights nothing |
| `reach`, `angle` | Only of a `SPOT` |
| `distance` | Only from `race.lightsNear`: metres from the place |
| `rider`, `vehicle`, `object`, `thing` | Only from `race.lightsNear`: one of them, what the light is on |

`rider.lights()`, `vehicle.lights()`, `object.lights()` and `race.lightsOfThing(thing)` give the same for one of them, and an empty list if it has none.
Lights on a part that moves by itself are given where the part is at rest. The lights of attachments, the lit windows of buildings and
the parked cars that only stand there to be seen are not among them. A `blinker` that is dark at this moment is `on` all the same.
`race.lightsNear` looks through the whole world: ask it a few times a second at most, not for each picture, and ask a single thing or rider in between.

## Signals

Traffic lights, railroad crossings, the barricades with a lamp and the road arrows on trailers have their lamps in place, but the
game never switches one on, and has no timing for them. A mod does both:

    events.onStep(function()
        local is_left = race.clock() % 1.2 < 0.6
        race.setSignal(LightKind.CROSSING_LEFT, is_left)
        race.setSignal(LightKind.CROSSING_RIGHT, not is_left)
    end)

`race.things` finds single ones, so that each traffic light can have its own colour:

    events.onRaceStart(function()
        for _, light in ipairs(race.things("base:model_traffic_light_arm")) do
            race.setSignal(LightKind.RED, light.heading > 180, light)
            race.setSignal(LightKind.GREEN, light.heading <= 180, light)
        end
    end)

Without a mod the F3 panel, on its page "Road", switches them by hand, once "Debug panel (F3)" is on under Settings, Dev.

Signals shine by day too. They all go out when the next race begins. With `content.addLight` or in the Object Editor any thing can
have them, vehicles and bikes too. `vehicle.setLights`, `object.setLights` and `rider.setLights` switch the signals of a single one,
see [lights](#lights-and-the-folder-objects); else they follow the switches for all.

## Shared values

    shared.score_multiplier = 2

This is a value called `my_mod:score_multiplier`, and every player's game gets it. It is `true`,
`false`, a number, or a text of at most 16384 bytes; `nil` removes it. You can read another mod's
with `shared["other_mod:laps"]`, but only that mod can set it. One that was never set is `nil`.
Shared values stay when the next race begins, so set yours in `events.onRaceStart`.

A name has at most 32 small letters, digits and `_`, and a value can't be a table. For one value for each player, put them into one text, such as a line for
each with the name and the number, and take it apart in `ui.lua` with `string.gmatch`. Two players can have the same name: then add
`rider.place()` or their number in `race.riders()`.

## Options

Something that players can set for your mod, such as how many laps a chase takes, or whether a horn is loud. You only list them in
`mod.json`, and the launcher shows it on your mod's page (Settings, Mods, your mod), under Options:

    "options": [
        { "id": "laps", "kind": "number", "label_key": "my_mod.laps", "help_key": "my_mod.laps.help", "default": 3, "min": 1, "max": 9, "step": 1 },
        { "id": "is_loud", "kind": "switch", "label_key": "my_mod.is_loud", "default": true },
        { "id": "color", "kind": "choice", "label_key": "my_mod.color", "default": "red", "only_for_player": true,
          "choices": [{ "value": "red", "label_key": "my_mod.red" }, { "value": "blue", "label_key": "my_mod.blue" }] },
        { "id": "team", "kind": "text", "label_key": "my_mod.team", "default": "Rats" }
    ]

The words for the keys are in your `lang/en.json`. In a script the values are in `options`, by their `id`:

    if options.is_loud then log("loud, for", options.laps, "laps") end

| Entry | What |
|---|---|
| `id` | Small letters, digits and `_` |
| `kind` | `switch` (`true` or `false`), `choice` (the `value` of one of its `choices`), `number` or `text` (at most 200 bytes) |
| `label_key`, `help_key` | The words for it, and a text that explains it. The second one is optional |
| `default` | What it is until the player sets something else |
| `min`, `max`, `step` | Of a `number`: the least and the most, both needed, and how far one press goes, counted from `min`: 1 without it. `default` has to be from `min` to `max` |
| `choices` | Of a `choice`: each with its `value` and `label_key` |
| `only_for_player` | `true`: it only changes what this player sees or hears. Only `ui.lua` can read it. In a visual mod all options are like that |

Without `only_for_player` an option may change the race. So online the host's values count for everybody, also for who comes later, and
a race always keeps those that it began with. Another mod's option is `options["other_mod:laps"]`, or `nil` if that mod isn't there.
What a player has set stays when you bring out a new version. If the value isn't possible any more, he has your `default` again.

## Controls

A mod can have buttons of its own, as many as it needs. List them in `mod.json`:

    "inputs": [
        { "id": "horn", "label_key": "my_mod.horn", "key": "G", "gamepad": "dpup" },
        { "id": "wave", "label_key": "my_mod.wave" }
    ]

Then they are on your mod's page (Settings, Mods, your mod), under Controls, where every player at this PC chooses his own, and is
told if something else has the same one. `key` and `gamepad` are only what you suggest, and can be left out. `key` is a name as on
the keyboard, such as `H`, `Left Shift` or `F5`, and only the first player begins with it. `gamepad` is one of `a`, `b`, `x`, `y`,
`leftshoulder`, `rightshoulder`, `leftstick`, `rightstick` (pressing them), `dpup`, `dpdown`, `dpleft`, `dpright`, or a trigger or
stick with its direction: `lefttrigger+`, `righttrigger+`, `leftx-` (left), `leftx+` (right), `lefty-` (up), `lefty+` (down), and `rightx` and
`righty` the same way. The mouse can't be named, nor chosen by the player. `F1`, `F3`, `F4` and `back` on a gamepad belong to the program. `F11` switches between full screen and window, so don't suggest it either. A name that there isn't, or one of the program's, is no error: the button then begins with nothing. So look at your mod's page once.

These are taken already, unless the player has changed them:

| | Keys | Gamepad |
|---|---|---|
| Throttle, brake | `W`, `S`, `B` | `righttrigger+`, `lefttrigger+`, `b` |
| Steer, nose up and down | `A`, `D`, `R`, `F` | The left stick |
| Wheelie | `Space` | `a` |
| Punch, backhand, kick, next weapon | `V`, `C`, `X`, `E` | The right stick |
| Taunt | `Q` | `leftshoulder` |
| Lights of the own bike | `H` | `leftstick` |
| Pause, chat | `P`, `Escape`, `T` | `start` |

One who plays alone has the second player's keys as well: the arrows, `Return`, `I` to `L`, `O`, `U`, Page Up and Page Down, and those on the right of
the space bar. If the right stick moves the camera, `x`, `y`, `a` and `b` fight, `rightshoulder` is the wheelie, and `rightstick` looks ahead. So
free are the keys `G`, `M`, `N`, `Y`, `Z` and `0` to `9`, and on the gamepad `dpup`, `dpdown`, `dpleft` and `dpright`. For
somebody who sits in something all of the fighting buttons are free too.

A script can't ask which key a player has chosen. In a hint write what your button is called on that page, not its key.

In `main.lua` ask for them in every step:

    events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            if rider.wasPressed("horn") then shared.honks = (shared.honks or 0) + 1 end
            if rider.isPressed("wave") then rider.addScore(1) end
        end
    end)

It works the same for all players, also online: their presses are sent along with their steering, and none is lost. A computer
rider never presses anything, nor does a player whose menu is open. In `ui.lua` it works too, such as
`race.ownRiders()[1].isPressed("horn")` to light up a button. But pictures don't come as often as steps, so what must not miss a press
belongs into `main.lua`.

## Mods that work together

A mod can let others use what it does. Here a taxi mod offers a function, and tells everybody when a taxi arrives:

    local waiting, arrives
    events.onRaceStart(function() waiting = nil end)
    mods.offer("call", function(rider)
        waiting, arrives = rider, race.step() + 30 * race.stepsPerSecond()
        return 30  -- seconds
    end)
    events.onStep(function()
        if waiting and race.step() >= arrives then
            events.send("taxi:arrived", { rider = waiting, price = 12 })
            waiting = nil
        end
    end)

Another mod calls it and listens:

    local taxi = mods.get("taxi")
    events.onRaceStart(function()
        if taxi then shared.seconds = taxi.call(race.riders()[1]) end
    end)
    events.on("taxi:arrived", function(news)
        news.rider.addScore(-news.price)
    end)

If your mod can't do without the other one, put it into `needs` in `mod.json`. If it also goes without, put it into `works_with`: then
the other one loads first if it is there. `mods.get` gives `nil` if it isn't, and `events.on` for a mod that isn't there is no mistake: the event
never comes. So two mods can also listen to each other without either in the other's `works_with`: which loads first only matters for a
`mods.get` outside of an event.

- Every mod keeps its own things. What goes to another one is a copy: numbers, texts, `true` and `false`, riders, people, vehicles, objects, and
  tables of those. Functions can't go along.
- An event comes to all who listen at once, before `events.send` is over, in the order in which the mods load.
- Only you can send events with your mod's name in front.
- An offered function runs at once, in the moment of whoever calls it: while that mod loads it can't ask about the race. One that isn't offered
  is `nil`.
- Tell others at the top of your `main.lua` what you offer and send. If all call the same things alike they fit together more easily: `rider` for
  whom it is about, `x`, `y`, `z` for where, `seconds` for how long.
- If an offered function fails, the log names the mod that it belongs to, and whoever called it gets `nil` and goes on.
- Mods that call each other in a circle are stopped at 16 calls deep.
- `main.lua` and `ui.lua` don't hear each other: for that there are shared values.

## Words

`lang/en.json` has the English words, `lang/de.json` the German ones and so on:

    { "my_mod.bike.chopper": "Chopper" }

In a script use the key and not the words, as each player may have another language. That is also why
`langText` doesn't belong in `main.lua`: its events run on the host, for everyone, and there it is an error. Also while the file loads: then the mod works for one who plays alone, but nobody can host with it. In `ui.lua` it works everywhere. Ask for the words where
you draw them and not while the file loads, as the player can choose another language at any time.

A word can have places for values: `"my_mod.cheers": "{name} got {count} cheers"` is filled in by `langText("my_mod.cheers", { name =
rider.name(), count = 3 })`.

## When something is wrong

Look into the newest file in the folder `logs`, beside the program, which keeps those of the last 50 starts. It has the file, the line and the
calls that led there, at the moment it happens:

    my_mod/main.lua:4: race has no 'addRidder'

A mistake while `main.lua` loads stops the race from starting; one while `ui.lua` loads only leaves out what that `ui.lua` adds. One in an event only ends that call; the race
and the other mods go on. If it happens in every step, only the 1st, 2nd, 4th, 8th... are logged.
After a change start the program again. If the program itself crashes, it leaves a report in the folder `crashes`.

## HUD and menus

What a player sees over the race is made with Lua too. That is in a second file, `ui.lua`, beside `main.lua` or instead of
it. Both kinds of mod can have one. It runs on each player's own PC, apart from the race's scripts: it can look at the race
but never change it. So everybody may have the HUD they like, also online. There the host's gameplay mods bring their `ui.lua`
along as well.

The base game does it the same way: `mods/base/ui.lua` has its HUD. You can replace, move or remove each piece.
There are two kinds, `mods/base/hud/n64.lua` and `plain.lua`; the player chooses one in the settings, also during a race. The same
piece has the same name in both: `base:speedometer`, `health`, `weapon`, `sign` (the way to go), `time`, `place`, `lap`, `score`, `status`
(out of the race, in the water ...), `it` (in Tag), `finish_distance`, `gap` (to the nearest rider), `messages` and `countdown`. The N64 has no `time`, and
the plain kind has only `speedometer`, `health`, `weapon`, `time`, `place`, `lap`, `status`, `it` and `countdown`. For the whole window, and the
same in both kinds, are `base:results`, everybody's place after the race, and `base:chat`.

In the N64's kind health, weapon and place are at the top left, the lap or the points at the top right, the sign in the middle at the top,
messages at the left at 50 and 82, the gap at the bottom left and the speedometer at the bottom right. The plain kind has place and lap at the
top left, the time at the top right, health and weapon at the bottom left and the speed at the bottom right. In both the right side from about 45
to 155 is free, and in the middle what is between 70 and 205: below that the N64's kind has the distance to the finish and "it".

    -- ui.lua of the mod my_mod
    hud.add("my_mod:gap", function(view)
        local other, metres = view.rider.nearest()
        if other then
            draw.text(other.name() .. string.format(" %.0f m", metres), view.width / 2, 190, { size = 8, align = Align.CENTER })
        end
    end)
    hud.move("base:place", 0, 20)

### The view

A piece's function runs for every picture, once for each player's part of the window, and gets its `view`:

| `view` | |
|---|---|
| `view.width`, `view.height` | The part's size. It is always 240 high, and as wide as its shape makes it: 320 for 4:3. The top left corner is 0, 0 |
| `view.rider` | Whose part it is |
| `view.race` | The same as `race` |
| `view.players` | How many parts the window has |
| `view.column`, `view.row` | Which of them this is: 1 or 2 |
| `view.pixel` | How large one of the N64's pixels is here: 1, or 2 in a part half as high as the window |
| `view.seconds` | A clock for whatever moves or blinks. It stands still while the race does |

Pieces are not drawn while a menu covers their window. Nothing is ever drawn outside of the player's own part.

### Drawing

| Function | When | What |
|---|---|---|
| `hud.add(id, function(view) end, { order =, whole_window = })` | Loading, menu | The ID begins with your mod's. What has a higher `order` is drawn later, over the others; it is 0 without one. With `whole_window = true` it is drawn once for the whole window; `view.rider` is then `nil` if several players share it |
| `hud.replace(id, function(view) end, { ... })` | Loading, menu | Any mod's piece. Name that mod in `needs`, so that it loads first |
| `hud.move(id, right, down)` | Loading, menu | |
| `hud.remove(id)` | Loading, menu | |
| `hud.names()` | Always | A list of all IDs, as they are drawn |
| `draw.text(text, x, y, { size =, color =, align =, font =, shadow = })` | Drawing | `x`, `y` is the top left corner of its capital letters, and `size` how high those are (10 without it); of the N64's fonts both count the empty row of pixels above the letters. With `Align.RIGHT` or `Align.CENTER`, `x` is its right end or its middle. `Font.SHARP` is the launcher's lettering, `Font.GAME` that of the main game's menus (during a race the same as `ORIGINAL` if the player wants the original's graphics); `Font.ORIGINAL_SMALL`, `ORIGINAL_MEDIUM` and `ORIGINAL_LARGE` are the N64's, and `Font.ORIGINAL` is the one of them that fits the size best. `shadow = true` puts a black copy one N64 pixel further down and right, under the N64's letters |
| `draw.textWidth(text, { ... })` | Always | With the same options |
| `draw.fontSize(font)` | Always | How high the letters of an N64 font are without being made larger, with the empty row above them. 0 for `Font.SHARP` |
| `draw.box(x, y, width, height, color)` | Drawing | |
| `draw.picture(id, x, y, { width =, height =, turn =, color =, left =, top =, right =, bottom =, mirror =, rider = })` | Drawing | A sprite or texture of the game: `base:sprite_countdown_3`, or during a race `sprites/sprite_star.png` of your mod: `my_mod:sprite_star`. Without `width` or `height` that one is the picture's own, as in `draw.pictureSize`, so give both or it is stretched. `turn` in degrees, clockwise, around its middle. `left` to `bottom`, from 0 to 1, choose a part of it. `color` is multiplied with the picture's own. In the menus before a race a bike's or a road's ID works too: `base:bike_dumoto_500` gives the bike, turning, with one of the `setup.riderCount()` riders on it if `rider` says which, and `base:track_milk_run` the island with the way on it |
| `draw.hasPicture(id)` | Always | Whether there is such a picture now. Some come only with the new graphics, such as `base:sprite_speedometer_dial` |
| `draw.pictureSize(id)` | Always | Two values, width and height, in the N64's pixels |
| `draw.hasPictures()` | Always | The pictures come from the ROM. Until the main menu has been open once this is `false`, and `draw.picture` is an error |
| `draw.triangles(corners, { color =, picture = })` | Drawing | `corners` is a list, three for each triangle: `{ x, y, color =, u =, v = }`. `u` and `v` are the place in the picture, from 0 to 1 |
| `draw.clip(x, y, width, height, function() end)` | Drawing | What the function draws is cut off outside of this box |
| `color(red, green, blue, alpha)` | Always | Each from 0 to 1; `alpha` is how solid it is. There are also `Color.WHITE`, `BLACK`, `CREAM`, `RED`, `DIM`, `EDGE` and `PANEL`, as the menus have them |
| `settings.hud()` | Always | What the player chose in the settings: `HudStyle.N64` or `HudStyle.PLAIN` |
| `settings.showsPolicePlace()` | Always | Whether the HUD gives a player who is the police a place among the racers, as the original does |
| `settings.hasNewGraphics()` | Always | Whether the player wants Open Road 64's new pictures instead of the original's. `draw.picture` follows that by itself |

*Drawing*: only in a piece of the HUD, or in the `draw` of a menu.

### Drawing in the world

A function of `world.addDrawing` runs for every picture and every player's view, and draws at places in the race, in metres. What it
draws is there for this one picture. A ring of flames around the leader, and a red line up from them:

    world.addDrawing("my_mod:ring", function(view)
        for _, rider in ipairs(race.riders()) do
            local x, y, z = draw.placeOf(rider)
            if x and rider.place() == 1 then
                for i = 1, 40 do
                    local angle = i / 40 * 2 * math.pi + view.seconds
                    draw.sprite("my_mod:sprite_flame", x + 3 * math.cos(angle), y + 3 * math.sin(angle), z + 1, { width = 0.5 })
                end
                draw.line(x, y, z + 2, x, y, z + 40, { width = 0.2, color = Color.RED })
            end
        end
    end)

`view` is as in the HUD. x goes east, y north and z up. Whatever stands in front hides it, the fog covers it, and at night it is
darker, unless you say otherwise. Everything goes through the player's own graphics settings, the N64 look too.

| Function | When | What |
|---|---|---|
| `world.addDrawing(id, function(view) end, { order = })` | Loading, menu | The ID begins with your mod's. A higher `order` runs later. It runs behind a menu too, and in replays |
| `world.removeDrawing(id)` | Loading, menu | |
| `draw.sprite(id, x, y, z, { width =, height =, turn =, color =, ignore_lighting =, fog = })` | World | A picture that always faces the camera, with its middle there: one of the game's, or `sprites/sprite_flame.png` of your mod. `width` is 1 without it, and `height` follows from the picture. `turn` in degrees, clockwise. `ignore_lighting = true`: as bright at night. `fog = false`: the fog doesn't cover it |
| `draw.model(id, x, y, z, { heading =, pitch =, roll =, scale =, color =, ignore_lighting = })` | World | Any model: `base:model_car_taxi`, or `models/model_ghost.glb` of your mod. The angles are in degrees: `heading` to the left from the east, `pitch` up, `roll` to the right. `color` is multiplied with its own, and an `alpha` below 1 makes it see-through. `scale` from 0.01 to 100 |
| `draw.line(x1, y1, z1, x2, y2, z2, { width =, color =, ignore_lighting =, fog = })` | World | `width` in metres, 0.05 without it |
| `draw.triangles(corners, { color =, picture =, ignore_lighting =, fog = })` | World | As in the HUD, but with three numbers for each corner: `{ x, y, z, color =, u =, v = }`. Seen from both sides |
| `draw.camera()` | World | Six values: where the view's camera is, and a point that it looks at |
| `draw.setCamera(x, y, z, to_x, to_y, to_z)` | World | Puts the camera there for this one picture, looking at the second place. Call it in every picture for as long as you want it; after that the player has their own again |
| `draw.placeOf(thing)` | World | Where a rider (the middle of the bike), person, vehicle or object is in this picture: three values, or `nil` if they aren't in it. `position()` is where they were in the race's last step, `race.stepsPerSecond()` times a second, so what you draw there would jerk |
| `particles.add({ x =, y =, z =, velocity = { x =, y =, z = }, picture =, life =, size =, end_size =, color =, end_color =, gravity =, drag =, bounce =, turn =, spin =, ignore_lighting = })` | Race | One picture that flies on by itself, until its `life` in seconds is over (1 without it). `size` is its width in metres, 0.5 without it. Without a `picture` it is the game's puff of smoke. `gravity` in metres a second, each second; `drag`, `bounce` and the rest as in the file of an effect. `spin` in degrees a second |

*World*: only in a function of `world.addDrawing`. In one view each function may draw 20000 things, a triangle counting as one, and
20000 particles fly at the same time. All of this is only for the player on this PC. For something that everybody sees, use `effects.play` in
`main.lua`.

### Menus

    menu.add("my_mod:horn", { title_key = "my_mod.horn", rows = function()
        return {
            { kind = Row.CHOICE, label_key = "my_mod.horn.sound", value = SOUNDS[sound], on_change = function(direction)
                sound = (sound - 1 + direction) % #SOUNDS + 1
            end },
            { kind = Row.ACTION, label_key = "my_mod.horn.done", on_use = menu.close },
        }
    end })
    menu.addRow("base:pause", function()
        return { kind = Row.ACTION, label_key = "my_mod.horn", on_use = function() menu.open("my_mod:horn") end }
    end, { after = "options" })

A menu works with mouse, keyboard and gamepad without your doing anything, and scrolls if it has more rows than fit. `rows` is
asked again for every picture, so the rows always show what is so now.

| Function | When | What |
|---|---|---|
| `menu.add(id, { rows =, title_key =, title =, status =, look =, width =, value_left =, top =, help_key =, wait =, on_back =, on_wheel =, on_click =, first_key =, on_letters =, on_erase =, on_start =, lasts =, on_end =, draw = })` | Loading, menu | See below |
| `menu.replace(id, { ... })` | Loading, menu | Any mod's menu |
| `menu.addRow(id, function() return { ... } end, { before =, after = })` | Loading, menu | Adds a row to any mod's menu, beside the row with that `key`, or at the end. If the function returns `nil` there is no row |
| `menu.removeRow(id, key)` | Loading, menu | |
| `menu.open(id)` | Menu | Opens it over the one that is open |
| `menu.close()` | Menu | Goes back to the one below |
| `menu.isOpen(id)` | Always | |
| `menu.select(key)` | Menu | |
| `menu.selected()` | Always | The `key` of the selected row |
| `menu.showMessage(text)` | Menu | Tells the player something, until he does the next thing |

*Menu*: in whatever runs because the player does something: `on_use`, `on_change`, `on_text`, `on_back`, `on_wheel`, `on_click`, `on_end`,
`on_up_down`, `on_letters`, `on_erase`, `on_start` and `on_shoulder`.
Only there can a script also change anything outside of itself, such as `game.leave()`.

| Menu option | |
|---|---|
| `rows` | A function that returns a list of rows. `false` in the list is no row: `can_restart and { ... }` |
| `title_key` or `title`, `status` | `status` is a line below the title. Each is a text or a function that returns one |
| `look` | `Look.PANEL`, a box in the middle, `Look.BOTTOM`, which leaves the view free, `Look.PAGE`, the whole window, or `Look.GAME`, a page of the main game: see below |
| `help_key` or `help` | Shown below the menu while the selected row has no help of its own |
| `width`, `value_left`, `top` | How wide it is, where the values begin, and where a `Look.PANEL` begins instead of being in the middle |
| `wait` | So many seconds nothing can be used after it has opened |
| `lasts`, `on_end()` | After so many seconds `on_end` is called. Only outside of a race. The time begins anew while the settings are open over it |
| `on_back` | Instead of closing, when the player goes back |
| `on_wheel(direction)`, `on_click(x, y)` | The mouse wheel, instead of scrolling, and Up and Down in a menu without rows; a click beside all rows, with its place in the whole window as `draw(view)` counts it. Where no row can be selected Enter and A call `on_click(0, 0)` too |
| `first_key` | The key of the row that is selected when it opens, instead of the first |
| `on_letters(text)`, `on_erase()` | What is typed, whichever row is selected, and the Backspace key. For a page on which a gamepad chooses letters, such as `base:big_game_name` |
| `on_start()` | Start on a gamepad, which otherwise is the same as A |
| `on_shoulder(direction)` | LB and RB on a gamepad, and Q and E, Page Up and Page Down: -1 or 1, whichever row is selected |
| `draw(view)` | Draws below the rows. `view` is the whole window, and `view.seconds` how long the menu has been open |

A page with `Look.GAME` has the original's picture behind it, its heading in the box that belongs to the picture, green `[ ]` beside
the value of the selected row and hints for the buttons, which can be clicked. Its places count from the left end of the
original's screen, which is 320 wide and in the middle of the window. In `draw(view)` that is `view.width / 2 - 160`.

| Option of a `Look.GAME` menu | |
|---|---|
| `background` | A picture's ID: `base:sprite_main_menu`, `sprite_options_backdrop`, `sprite_multiplayer_backdrop`, `sprite_thrash_backdrop` or `sprite_big_game_backdrop`; the painted words are taken out. Any other picture works too. Without one the race stays visible behind the menu. A function can give it |
| `left`, `top`, `bottom`, `width` | Where the rows are. Those that don't fit above `bottom` scroll |
| `size`, `row_height` | How high the capital letters are, and the rows |
| `has_hints` | `false`: there are none, and a click has to do |
| `confirm_key`, `back_key`, `has_confirm` | What the hints say instead of "OK" and "Back". `has_confirm` and `has_back` are `false` if there is to be none of them |

| Row option | |
|---|---|
| `kind` | `Row.ACTION`, `CHOICE`, `SLIDER`, `TEXT`, `HEADING`, `INFO` or `SPACE` |
| `key` | Its name for other mods, the same in every language. Without one it is the `label_key` |
| `label_key` or `label`, `value_key` or `value`, `right` | From left to right |
| `note_key` or `note` | Small, at the right end |
| `help_key` or `help` | Shown below the menu while the row is selected |
| `is_enabled` | `false`: shown, but it can't be used |
| `color` | |
| `on_use()` | Of an `ACTION`: Enter, a click or A. Of a `CHOICE` only Enter and A, which otherwise are the next choice. Of a `TEXT` only Enter on the keyboard; A, or a click at its right end, pastes what was copied. The other kinds never call it |
| `on_change(direction)` | Of a `CHOICE`: -1 or 1. Of a `SLIDER`: the new number |
| `min`, `max`, `step`, `shown` | Of a `SLIDER`, whose `value` is a number. It needs `value`, `min` and `max`; without `step` it is a tenth of the way between them. `shown` is what is written beside it |
| `has_left`, `has_right` | Of a `CHOICE` in a `Look.GAME` menu: `false` at the end of a list. There is no bracket on that side, and the keys stop. A click on the last choice still calls `on_change(1)`, so that the mouse gets back to the first |
| `size`, `indent`, `gap` | In a `Look.GAME` menu: the letters' height, and room before and above the row |
| `x`, `y` | In a `Look.GAME` menu: it stands there instead of below the others, and keys go to the nearest row in their direction |
| `width`, `height`, `has_brackets` | With `x`, `y` and `width` it is a button of that size; without `height` that follows from the letters. A selected one has a bracket at each end, others only with `has_brackets`. A `CHOICE` always has them, and shows its value without its label. On a `CHOICE` a click on the left quarter is `on_change(-1)` and on the right one `on_change(1)` |
| `on_up_down(direction)` | Of a `CHOICE`: Up is -1 and Down is 1, instead of going to another row. A click in the middle of such a button is 1 |
| `text`, `max_length`, `on_text(text)` | Of a `TEXT`: what is typed so far, how many letters it can have (64 without it, at most 4096), and what gets every change |

The base game's menus are `base:main`, the main menu; `base:options`; `base:multiplayer`; `base:thrash`, the page with the level and the
track, and `base:bikes`, which it opens; `base:race`, all settings of a race on one page; `base:pause`, which
opens `base:pause_options`, `base:camera` and, in the Big Game, `base:pause_quit`. `base:loading` covers the loading of a race. Every
race that is over ends in the same way: it goes on behind `base:race_end`, with the piece of the HUD `base:results` over it, and then come
the pages `base:statistics`, the rap sheet, and for a player alone `base:race_finished` (not in `GameMode.COP`), or in the Big Game `base:big_game_result`. The program begins with `base:intro` and `base:title`; `base:demo` is what is
drawn over the race behind the title, and `base:credits` and `base:big_game_won` are the pages with those names. A player
alone who is out only gets `base:wrecked` or `base:busted`, or in the Big Game `base:big_game_result`. A row of your own on the main menu: `menu.addRow("base:main", ...)`.
Online the host has `base:hosting`, where he waits for the others, `base:remove`, and `base:online_race`, which leads to `base:thrash`.
The others have `base:join`, with the games found, and `base:watch`, where they see what the host chooses. `base:pick` is for the
bikes of all: the program opens and closes it. Whoever is ready waits for the others in `base:waiting`. `base:talk` has the players and the chat, `base:phrases` lines for whoever has no
keyboard, and `base:say` the line in which one types after pressing T: the race and the player go on behind that one.
The Big Game has `base:big_game`, where one begins or loads it, `base:big_game_name`, `base:big_game_races`, the page between two races,
`base:big_game_shop`, `base:big_game_save` and `base:big_game_quit`. `base:replays` lists the replays, `base:replay` is one of them, and
`base:weather` the weather of the next race. They are in `mods/base/menus`, where you also find their rows' keys. If `base:pause` can't be shown,
the player gets a small one of the program's own.

### What menus can do

| Function | When | What |
|---|---|---|
| `game.resume()` | Menu, in a race | Closes all menus |
| `game.restart()`, `game.leave()` | Menu, in a race | The race begins anew; back to the page before it |
| `game.quit()` | Menu | Ends the program. In a race of the Big Game it costs what leaving costs |
| `game.credits()` | Always, but not while `ui.lua` loads | The original's, from the ROM: a list of `{ left, right, is_large, is_heading, gap }` |
| `sound.play(name)` | Always, but not while `ui.lua` loads | Your own sounds as in [Sounds, music and effects](#sounds-music-and-effects), or one of the sounds of the pages after a race: `"notice"`, `"race_won"`, `"race_qualified"`, `"race_lost"`, `"game_over"`, `"busted_by_man"`, `"busted_by_woman"`, `"wrecked"`, and of the statistics `"batteries"`, `"accidents"`, `"hit_and_runs"`, `"resisted"`, `"assaulted"`, `"most_wanted"`, `"punching_bag"`, `"weapons"`, `"cage_rattler"`, `"lightning_rod"`. Those have no number to stop them by |
| `game.openSettings()` | Menu | Also without a race |
| `game.openObjectEditor()` | Menu | The Object Editor. Only without a race |
| `game.openWorldEditor()` | Menu | The World Editor, which writes a mod's [world.json](#worldjson). Only without a race |
| `game.openAnimationMaker()` | Menu | The Animation Maker, which writes the files in a mod's `anims`, see [The Animation Maker](#the-animation-maker). Only without a race |
| `game.showsEditor("world")` | Always | Whether the player wants a row for that editor, `"world"`, `"object"` or `"animation"`: Settings, Dev. The functions above work all the same |
| `game.hasDebugPanel()` | Always, in a race | The same for the debug panel |
| `game.openDebug()` | Menu, in a race | The debug panel of a race, which F3 opens too. The race stands still until the player lets it go on |
| `game.watchCrashes()` | Menu, in a race | In `base:race_end`: the best crashes of the race that is over, and then back to its end |
| `game.isBigGame()` | Race | Whether this race belongs to the Big Game. Only in menus and the HUD, as all of `game`: in `main.lua` it is `race.isBigGame()` |
| `game.player()` | Race | Which player at this PC opened the menu, from 1 |
| `game.canStop()`, `game.canRestart()` | Race | Online the race goes on behind the menu, and only the host can restart it. In the Big Game nobody can once the race has started |
| `camera.tilt(direction)`, `camera.zoom(direction)` | Menu, in a race | The camera of the player who opened the menu. 1 is up and farther away, -1 down and closer |
| `camera.reset()` | Menu, in a race | |

The following ones are what the pages before a race choose. The players at this PC count from 1. None of them works while `ui.lua` loads: ask
inside a function of a menu or a piece of the HUD. `big_game.races`, `shop`, `offer`, `value`, `setValue` and `setMoney` are an error unless
somebody plays the Big Game: ask `big_game.player()` first.

| Function | When | What |
|---|---|---|
| `big_game.settings()` | Always | The Big Game's `can_play`, `save_places` and `longest_name`. Its levels, races and prices are in `mods/base/big_game`, see the readme there |
| `big_game.saves()` | Always | A list, one for each place: `is_empty`, `is_damaged`, and of a saved game `name`, `level` and `money` |
| `big_game.player()` | Always | Who plays the Big Game: `name`, `level`, `race` (its number), `money`, `bike`, `rider`, `gang` (`"thrashers"`, `"rumblers"` or `nil`), `is_level_done`. `nil` if nobody does |
| `big_game.races()` | Always | Those of the player's level: `name`, `track`, `first_prize`, `is_qualified` |
| `big_game.shop()` | Always | The bikes for sale: `id`, `price`, `rider`, `can_pay` |
| `big_game.offer()` | Always | What a gang offers him: `kind` (`"join"`, `"rejoin"` or `"switch"`), `gang` (`"thrashers"` or `"rumblers"`), `dues`, `can_pay` |
| `big_game.result()` | Always | How his last race ended: `kind` (`"finished"`, `"busted"`, `"wrecked"` or `"left"`), `place`, `is_qualified`, `prize`, `bonus`, `bill`, `consolation_prize`, `needs_bike`, `is_level_up`, `is_game_won`, `is_game_over`. `nil` before the first, after a game was begun or loaded, and from the start of a race until it has been left, so also in `events.onRaceEnd` |
| `big_game.newGame()` | Menu | Starts one from the beginning |
| `big_game.load(place)`, `big_game.save(place)` | Menu | Whether that worked |
| `big_game.leave()` | Menu | Ends it. What isn't saved is gone |
| `big_game.setName(name)`, `big_game.setRace(number)` | Menu | The player's name, with at most `big_game.settings().longest_name` letters, and the race that `big_game.start` begins |
| `big_game.buy(bike, rider)` | Menu | Whether he could pay it. `rider` from 1 |
| `big_game.join()`, `big_game.goSolo()` | Menu | His answer to `big_game.offer`. `join` says whether he could pay |
| `big_game.levelUp()` | Menu | Goes on to the next level. `false` if this one isn't done |
| `big_game.setMoney(amount)` | Always | What the player has now, from 0 to 1000000000000. In `events.onRaceEnd` it comes before the prize and the bill |
| `big_game.value("my_mod:wins")` | Always | What your mod keeps in the game being played, or `nil` |
| `big_game.setValue("my_mod:wins", value)` | Always | Keeps a number, a text of at most 1000 bytes, `true` or `false` in it; `nil` takes it away. It is saved, loaded and forgotten with that game. At most 100 for each mod |
| `big_game.start()` | Menu | Begins the race. The page `base:big_game_result` opens after it, unless he has quit before the start. Quitting later counts as `"wrecked"` and costs the repair |
| `replay.last()` | Always | The race that was ridden last: `track`, `mode`, `seconds`, `has_crashes`, `is_saved`. `nil` if there was none since the program began |
| `replay.saved()` | Always | A list of the saved ones, the newest first: `name`, `is_readable`, `track`, `mode`, `seconds`, `riders`, `has_crashes`. All but the first two are missing if it is damaged or from another version of the game |
| `replay.watch(name)`, `replay.watchCrashes(name)` | Menu | The whole race, or its best crashes; without a name those of the last one. Give back what is wrong, or `nil` |
| `replay.save()`, `replay.remove(name)` | Menu | Keeps the last race as a file in the folder `replays`, or deletes one there. They give back what is wrong, or `nil` |
| `setup.startDemo()` | Menu | A race that only computer riders ride, as behind the title. `base:title` opens when it is over, the main menu if the player ends it |
| `setup.tracks()` | Always | A list of `{ id, name_key, is_circuit, metres, map, list_level }`. `langText(name_key)` is its name. `list_level` is for a [race of a world.json](#races): the `RaceLevel` in whose list it is, or `"custom"`; else it is empty |
| `setup.maps()` | Always | The maps of mods, a list of `{ id, name, has_picture }`. A track's `map` in `setup.tracks()` is the `id` of its map, or empty on the original's |
| `setup.tracksOf(level)` | Always | The IDs of the tracks of that `RaceLevel`'s races, in their order. Tracks of mods come last on every level from 1 to 5, but a race of a world.json only on its own. The arenas aren't in it |
| `setup.bikes()` | Always | A list of `{ id, name_key, is_cruiser, level, acceleration, handling, durability }`: in `GameMode.COP` only the police's, else all others. `level` is the one whose shop has it; the last three are the shop's ratings, 0 to 100 |
| `setup.physicsChoices()` | Always | A list of `{ steps_per_second, has_n64_jumps }` |
| `setup.race()` | Always | `{ track, mode, level, is_level_automatic, steps_per_second, has_n64_jumps, handling, computer_riders, computer_skill, computer_aggression, vehicles_per_km, people_per_km, police_riders, police_per_km, sun_height, day_minutes, weather, weather_minutes, is_people_automatic, is_traffic_automatic, is_police_automatic, is_time_random, is_weather_random }` of the next race. With `is_time_random` or `is_weather_random` the time or the weather is only drawn when the race starts |
| `setup.setTrack(id)` | Menu | If the mode doesn't fit the track, it becomes `GameMode.THREE_LAPS` on a circuit and `GameMode.THRASH` on a road. A [race of a world.json](#races) brings its own riders, level, weather and so on, and with the next track they are as before |
| `setup.setMode(mode)` | Menu | A `GameMode`. Laps, Tag and Deathmatch need a circuit, and a road only has `THRASH`, `PED_HUNT` and `COP`; `FREE_ROAM` goes with any track. With `COP` all players get the police's sports bike, and their own again with another mode |
| `setup.setLevel(level)` | Menu | A `RaceLevel`, or `nil` for the one that fits the fastest bike. `COP` only with `GameMode.COP` |
| `setup.setPhysics(steps_per_second, has_n64_jumps)` | Menu | One of `setup.physicsChoices()` |
| `setup.setHandling(handling)` | Menu | `Handling.ORIGINAL` or `Handling.QUICK` |
| `setup.setComputerRiders(count)` | Menu | How many riders the computer brings, 0 to 200 |
| `setup.setComputerSkill(percent)` | Menu | How good most of them are: 0, the original's "easiest", to 100, its "toughest" |
| `setup.setComputerAggression(factor)` | Menu | How often they hit and kick, 0 to 10: 1 is as in the original |
| `setup.aggressions()`, `setup.weatherKinds()`, `setup.dayTimes()` | Always | What the game's own menus offer, lists of `{ key, factor }`, `{ key, parts }` and `{ key, sun_height }`. `langText(key)` is the name, and `parts` is for `setup.setWeather` |
| `setup.setVehicles(per_km)` | Menu | 0 to 1000, or `nil` for as many as the original has in such a race |
| `setup.setSunHeight(degrees)` | Menu | The time of day at the start, -90 to 90, as in `sky.changeSun`. `nil`: one of `setup.dayTimes()`, another in every race |
| `setup.setDayLength(minutes)` | Menu | As `sky.setDayLength`. Until it is called a free roam has a day of 10 minutes, and in any other race the time stands still |
| `setup.setWeatherLength(minutes)` | Menu | As `sky.setWeatherLength`. Until it is called the weather changes every 5 minutes in a free roam, and never in any other race |
| `setup.setWeather({ rain =, snow =, fog =, fog_clouds =, clouds =, darkness =, wind =, lightning =, wet_road =, heat = })` | Menu | Each from 0 to 1; what you leave out is 0. `nil` instead of the table: one of `setup.weatherKinds()`, another in every race |
| `setup.setPeople(per_km)` | Menu | The same for the people at the road. The original doesn't let heavy traffic and lots of people go together; only the game's own Thrash options hold to that |
| `setup.setPolice(riders, per_km)` | Menu | How many of the computer's police can be out at once, 0 to 50, and how often one comes, for each kilometre. `nil` leaves it to the mode. The original has 0, 1, 2 or 3 with 0, 0.2, 0.25 or 1, and no lots of opponents together with the most police; only the game's own Thrash options hold to that. In Tag and Deathmatch, where the original has none, they get no points and are never "it"; if they bust who is "it", the next one in the race is |
| `setup.giveBikes(level)` | Menu | Everybody at this PC gets a bike of that `RaceLevel`'s shop: his own if it is there, else the first of the same kind |
| `setup.playerCount()`, `setup.mostPlayers()` | Always | |
| `setup.setPlayerCount(count)` | Menu | Not while online |
| `setup.hasOwnWindows()` | Always | Instead of a split screen |
| `setup.setOwnWindows(true)` | Menu | |
| `setup.player(number)` | Always | `{ name, bike, rider, weapon, device, rides_with }`. `weapon` is one of the `id`s of `setup.weapons()`, `device` is the name of what he chose, `rides_with` of what he gets, empty if there is nothing |
| `setup.riderCount()` | Always | How many riders there are to choose from: first the men, then as many women |
| `setup.setName(number, name)`, `setup.setBike(number, id)`, `setup.setRider(number, rider)` | Menu | A name can have 24 letters, more is an error: give a `Row.TEXT` for it `max_length = 24` |
| `setup.weapons()` | Always | A list of `{ id, name_key }`: what a player can begin with. The first one has an empty `id` and is what the level and the mode give everybody |
| `setup.setWeapon(number, id)` | Menu | Not used in the Big Game |
| `setup.changeDevice(number, direction)` | Menu | The next or the previous one |
| `setup.isLoading()`, `setup.isBigGame()` | Always | For `base:loading`: whether the race isn't ready yet, and whether it belongs to the Big Game |
| `setup.start()` | Menu | Off to the race. Online only for the host, and at once, whoever is ready |
| `settings.fillsWindow()` | Always | `false`: the race is shown in 4:3. `true`: wider, as wide as the window or in a shape that the player has chosen |
| `settings.setFillsWindow(true)`, `settings.setNewGraphics(true)` | Menu | |
| `settings.raceMusicVolume()`, `settings.menuMusicVolume()` | Always | How loud the music is in a race and elsewhere, 0 to 10 |
| `settings.setRaceMusicVolume(7)`, `settings.setMenuMusicVolume(10)` | Menu | |
| `online.isOnline()`, `online.isHost()`, `online.isConnected()` | Always | |
| `online.status()` | Always | A line on what is going on |
| `online.host()`, `online.join(address)` | Menu | Give back what is wrong, or `nil`. Without an address it is `online.address()` |
| `online.games()` | Always | The games found nearby: `{ address, name, players, track, is_race_on, is_other_version }`. They are only looked for while `base:join` is open |
| `online.letPick()` | Menu | Only for the host: it is this race, and everybody picks a bike. `base:pick` opens for all, and the race begins once all are ready |
| `online.stopPicking()` | Menu | Only for the host: back to choosing the race |
| `online.isPicking()` | Always | |
| `online.searchAgain()` | Menu | Forgets those games and looks for them anew |
| `online.leave()` | Menu | Not during a race: there it is `game.leave()` |
| `online.race()` | Always | What the host has chosen, like `setup.race()` but without the fields `is_..._automatic` and `is_..._random`; `nil` if not connected |
| `online.missingMods()` | Always | Which of the host's mods this PC doesn't have: a list of texts with their names and versions. Empty if it has all of them |
| `online.missingSize()` | Always | How much there would be to download, such as `1.4 MB` |
| `online.getMods()` | Menu | Gets them from the host |
| `online.isRaceOn()` | Always | Also for whoever has left it early |
| `online.players()` | Always | A list of everybody who is there: `{ number, pc, name, bike, bike_key, rider, is_ready, is_host, is_own, is_away, ping }`. `rider` counts as in `setup.player()`. Those with the same `pc` share a connection |
| `online.setReady(is_ready)` | Menu | For all players at this PC. It shows once the host has heard of it |
| `online.chat(after)` | Always | A list of `{ number, player, name, text }`, the oldest first. With a number, only the lines after that one |
| `online.say(text, number)` | Menu | Whether it was sent: not if there is nothing to read in it, or if there were too many in a short time. `number` is which player at this PC says it, 1 without one |
| `online.kick(number)` | Menu | Only for the host. All players at that PC go, and nobody can join from there again until he stops hosting |
| `online.address()`, `online.port()`, `online.isOpenToNetwork()` | Always | Where to join, and how to host. The game remembers them |
| `online.setAddress(text)`, `online.setPort(number)`, `online.setOpenToNetwork(true)` | Menu | An address can have 24 letters, more is an error |

### What happens in the race

`events.onRide` hears of everything that happens to bikes and riders: for messages and the like. What touches or scrapes, such as `HIT_WALL`, `BIKES_TOUCH`, `HIT_PERSON`, `HIT_GROUND` and `SCRAPE`, comes again in every step in which it does, so don't count those; `event.strength` says how hard.

    events.onRide(function(event)
        if event.kind == RideEvent.CRASH and event.other then
            log(event.other.name(), "made", event.rider.name(), "crash")
        end
    end)

`event.kind` is one of `RideEvent.CRASH` (`event.strength` is how fast the bike was, in metres a second), `KNOCKED_OUT` (how hard the blow or the bike hit him), `RIDER_THROWN_OFF`, `WHEELIE` (one begins), `ROTATION`, `ENDO`, `BARREL_ROLL` (the
`event.strength` of these three is the angle in degrees), `SLIDE_START`, `SLIDE_SAVED`, `TAKE_OFF`, `LAND` (seconds in the air), `HIT_GROUND`,
`HIT_WALL`, `HIT_OBJECT`, `HIT_RIDER`, `BIKES_TOUCH`, `RIDERS_TOUCH`, `RIDER_HIT_WALL`, `RIDER_HIT_OBJECT`, `RIDER_IMPACT` (how hard),
`HIT_VEHICLE`, `RIDER_HIT_VEHICLE`, `ROADKILL`, `HIT_PERSON` (how hard), `PERSON_RUN_OVER`, `PERSON_STRUCK` (a blow
lands on somebody on foot, how hard, with `event.weapon`), `PERSON_KNOCKED_DOWN` (the one that fells them), `PERSON_HIT_BY_VEHICLE` (no `event.rider`),
`HOP`, `SHORTCUT` (the part of the race that he has skipped), `PUT_BACK`, `FINISH`, `DRAMATIC_FINISH`, `WRECKED`, and for sparks and
dust `HIT_DEBRIS`, `SCRAPE`, `WHEELS_LAND`, `TIRE_SMOKE`, `WHEEL_SPRAY`, `RIDER_SPRAY`, `WALL_SPARKS`. `event.rider` is who it happened to,
`event.other` who else was in it, or `nil`. `event.x`, `y` and `z` are where.

The fights have `ATTACK_SWING` (`event.rider` strikes), `BLOW`, `BIKE_KICKED` and `WHEEL_JAMMED` (see "Blows"), `BLOW_ON_THING` (his own
blow hits a wall, a tree or a vehicle), `STUNNED` and `BLINDED` (for `strength` seconds), `WEAPON_STOLEN` (by `event.other`), `WEAPON_SELECTED`,
`PICKED_UP` (`event.pickup`), `BUSTED` and `TAGGED` (by `event.other`). Those with a weapon have it in `event.weapon`, and blows `event.move` and
`event.knocks_out` too. Where a car or truck is in it, it is `event.vehicle`, and `event.is_vehicle` is `true`. A person on foot is
`event.person`, and an object of a mod `event.object`.

The computer's police have `COP_COMES` (one is brought to the roadside, or to the road on patrol), `COP_NEAR` (within 3 metres of `event.other`,
whom they are after, in every step), `COP_SHOUT`, `SIREN_ON` and `SIREN_OFF` (of the bike of `event.rider`).

Free cars (see `vehicle.takeOver`) have `VEHICLE_HIT_THING` (a wall, a tree or whatever stands around), `VEHICLES_CRASH` (two cars hit
each other: `event.vehicle` and `event.other_vehicle`), `VEHICLE_LANDS` (hard, after a jump) and `TIRES_SLIDE` (in each step in which they do).
Nobody is in `event.rider`, and `event.strength` is in metres a second: how much speed it took, or how fast the tires slide.

### When something is wrong

A mod whose `ui.lua` fails while it loads is left out, with all that it changed; the others go on. A piece that fails isn't
drawn in that picture, not even half, and the log says why. One that takes more than a million Lua instructions or a quarter
of a second three times is off until the mods load again.

### New graphics

`art/new_graphics.json` beside the program lists Open Road 64's own pictures. The player switches between them and the
original's in the settings (Graphics), and it goes for menus and races alike.

The HUD's pictures are in `art/hud` and need no entry: `turn_left.png` there is shown instead of `base:sprite_turn_left`, at
the same size, however many pixels it has. A name has only lower-case letters, digits and `_`. These change at once when the
player switches, also during a race. `speedometer_dial.png` and `speedometer_needle.png` replace what the original draws
without a picture: both square, the middle of the dial in their middle, the needle straight down.

In `new_graphics.json`, `"pictures"` has one file for each picture of the
original that is replaced; it is shown at the original's size, however many pixels it has. `"backdrops"` has the pages of the
main game, made of layers. What isn't in there, or whose file is missing, stays the original's.

`"sky"` has the pictures for Clouds: New, which is a setting of its own and changes at once. Each goes all around the camera, the
horizon at its bottom and its left edge fitting its right one, with a width that is a multiple of 16. `"background"` is behind
everything. Each layer of `"clouds"` comes while the weather's `clouds` go from `"from"` to `"until"`: first the thick parts of
its clouds, which then grow; one without them is always there. `"drift"` is how fast the wind moves it, 1 is usual and 0 not at
all. At most 8 layers.

## Limits

Scripts come from strangers, so they can't reach files, the system, the clock or the internet. Of
Lua 5.4 there is `string`, `table`, `math`, `utf8` and the usual basic functions, without
`coroutine`, `xpcall`, `load`, `math.random` (use `random`) and `__gc`. These tables can't be changed.

- `main.lua` and `ui.lua` may each take 50 million Lua instructions and 5 seconds to load.
- An event of `main.lua`, and what a menu does on a press, may take some 5 million Lua instructions, and never more than about a second. An event of `ui.lua`, a piece of the HUD and whatever else is asked for each picture have 1 million and a quarter of a second. After three
  events that ran too long or out of memory, a mod's events are off until the mods load again.
- 64 MB of memory for each mod, 1 MB for a single text, 10,000 files.
- In a race 5000 sounds, effects and marks of scripts that still go on, 2000 objects, and 500 zones of scripts; in one picture of the HUD 100,000
  things.
- `pairs` goes through a table in no fixed order if its keys are tables, such as riders. Use lists and
  `ipairs` for whatever changes the race, so that the same race goes the same way twice.
- Your variables are your own: two mods can use the same names. Only `shared` is seen by others.
