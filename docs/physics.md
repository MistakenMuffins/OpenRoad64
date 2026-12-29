# The ride

The physics is a translation of the original's, function by function, and the tests prove that both give
the same bits. Nothing is improved on the way: its goofy crashes come from its bugs as much as from its
ideas. What a player could notice as a bug has a switch instead (see below).

## What is where

| The original (`src/` of the decomp) | Ours (`src/game/`) |
|---|---|
| `core/vec.c`, `core/quat.c` | `core/vec`, `core/quat` |
| `core/atan.c`, the console library's `__sinf`, `__cosf`, `atan2f` ... | `core/angles` |
| `core/util.c` | `core/numbers.hpp`, `core/random.hpp` |
| `physics/body.c` | `physics/body` |
| `world/ground.c`, `world/ground_update.c` | `physics/ground` |
| `physics/bike.c`: axes, `RR_bikeFindGround`, `RR_bikeReset`, `RR_bikeInit`, `RR_bikePlace` | `physics/bike` |
| `physics/contact.c` | `physics/forces` |
| `physics/bike.c`: the engine, the brake, `RR_bikeWheelGrip`, `RR_bikeWheelRollForces`, `RR_bikeWheelSlideEnd` ... | `physics/wheel_forces` |
| `physics/bike.c`: hitting the ground, crashes; `RR_racerCrashCount` | `physics/bike_contacts` |
| `physics/bike.c`: turning, the wheels' spin, states, `RR_bikeUpdate` | `physics/bike_step` |
| `physics/bike.c`: controls, `RR_bikeAutoShift` | `physics/bike_controls` |
| `physics/collide.c` | `physics/collide` |
| `physics/collide_game.c`: who meets whom, and what a blow or a ram does | `physics/collisions`, `physics/hits` |
| `physics/attack.c`: the moves of an attack | `physics/attack` |
| `physics/rider.c`: carrying, choosing, losing and taking weapons, what a pickup does | `physics/weapons` |
| `ai/fight.c`: grudges (`RR_grudge...`) | `race/grudges` |
| `ai/fight.c`: the rest, how computer riders fight | `riders/cpu_attack` |
| Points for blows and knock-outs, by mode | `race/score` |
| `world/spawn.c`, `race/race_setup.c`: what lies on the road | `race/pickups` |
| `world/particle.c`, the sparks and spray of weapons | `src/race_view/particles` |
| `ai/draft.c` without the rubber band | `physics/draft` |
| `physics/rider.c` without the weapons and what he picks up | `physics/rider_step` |
| `core/bezier2.c` | `race/bezier2` |
| `ai/path.c`; from `ai/route.c` the node list and the places along it | `race/track_path` |
| `ai/track_roads.c`; from `ai/route.c` the way through the junctions, the turns and the signs | `race/roads`, `race/track_turns` |
| `ai/route.c`: `RR_racerInfo...`, the way back; `ai/cpu.c`: `RR_racerFollowPath`, `RR_racerTrackUpdate` | `race/racer_info` |
| `ai/route.c`: `RR_racerPutBack...`; the end of `physics/bike.c`; `RR_racerRubberBand` for players | `race/put_back` |
| `race/race_frame.c`: `RR_raceUpdate` | `race/race_step` |
| `race/race_setup.c`, `race/race_over.c` | `race/race` |
| `race/race_setup.c`: `RR_copSpawn`, `RR_racerPlaceRoadside`; `audio/sfx.c`: when somebody shouts and whose siren is on | `race/police` |
| `world/traffic.c`, the vehicles in `world/spawn.c`, `world/road_object.c` and `physics/collide_game.c` | `traffic/traffic`, `traffic/spawn`, `physics/collisions` |
| `world/traffic.c`: the props, who are the people at the road, also in `world/spawn.c` and `race/race_setup.c` | `people/people`, `people/spawn` |
| What fallen riders and people share: `RR_riderFindGround`, `RR_propFindGround` ... | `physics/lying` |
| `g_race`, `RacerInfo`, `PathPos`, `g_race_order` | `World::race`, `Rider::info`, `Rider::path` in `race/standing.hpp` |
| `Bike`, `BikeWheel`, `Body`, `Rider` | `Bike`, `BikeWheel`, `Body`, `RiderBody` in `physics/` |
| `g_bike_param_table` and the tables by speed class | `RideTuning`, `BikeTuning` in `physics/tuning.hpp`, filled from the ROM by `assets/ride_tuning` |
| `g_frame_dt`, `g_frame_dt_sq`, `g_frame_rate` | `StepLength` |
| `g_speed_class`, `g_race_setup.mode` | `World::rules` |

What the Big Game adds, such as the fine for who was busted, is in `src/big_game`.

## The rules

- One function of ours for each of the original's, with its name, so both can be read side by side. The
  order of all sums and products stays: another order gives other bits.
- A copy of `World` is a whole race. So there are no global variables, and nothing in it is a pointer:
  things name each other by ID (`RiderId`).
- Functions get a `Ride` first if they need more than the bike: the world, the ground, the step's length
  and the list of events.
- What only shows or sounds becomes a `RideEvent`. An event never changes the race.
- Random numbers that change the race come from `World::random`, in the original's order. Online each rider has a
  row of his own (`RaceRules::has_own_randoms`, see `online.md`).
- Sines and angles only from `core/angles`, never from `<cmath>`: each PC's own library rounds in its own
  way, and players online would drift apart. The square root is exact everywhere.
- Whoever runs the physics holds a `ConsoleFloats` meanwhile (tiny numbers become 0, as on the console).
- A float that becomes a whole number goes through `wholePart`.

## A race

`race/race_step.hpp` says how the ROM's assets become a race: `raceContent` for all bikes and tracks (once),
`startRace` with the riders, and then `stepRace` with everybody's `RiderInput` for each step. The parts of a
step are public too, for the tests.

`raceContent` makes each track's path (`buildTrackPath`); it never changes, so all copies of `World` share it
(`TrackKind::path`).

The computer's riders are in `riders/`. `addComputerRiders` picks them before the first step, by the race's rules and the
players' gangs; who they are and how they ride is in `Content::riders`, from the ROM. In each step `RR_cpuDrive` does for them
what the input does for a player: `planRide` finds where on the road and how fast (`lane.hpp`, `pace.hpp`), `RR_cpuAttack`
chooses whom they are after, and `carryOut` leans the bike and works the buttons. Whoever is `RiderControl::COMPUTER` is
ridden like that, from any step on: `takeOver` and `giveBack` do what the original only does on the grid.

- `RR_cpuAttack` goes by two others, the first in the race and the nearest rider. `CpuState::decisions` has for each that they
  have met whether they want to hit them; `lane.hpp` rides up to those, and `race/grudges` makes them think again.
- Some of it counts steps, as in the original: a rider looks every 64 steps whether they are stuck, every 28 for the way
  when they have lost it, and every 16 for the road's edges and whether to taunt. With more steps a second they notice that
  sooner.
- They only ride round what is in `RaceState::obstacles`: things on the road or the inner band of its shoulders, never the
  signs of the race, and only in the first round of a circuit. There is room for 191, and on the five tracks with more some
  are forgotten at random in each race (`chooseObstacles`). So riders now and then run into things. That is as in the
  original and has no switch.
- Where the whole road is blocked, the original takes a gap from before its list. What lies there in its memory is always the
  strip that the last thing in the way takes up, so they ride right at that. Ours do the same.

Riders may be added to `World::riders` or removed between any two steps: `beginRaceStep` puts the new ones
on the grid, or beside the last one if the race is on. Nobody has to be told.

## Vehicles

A vehicle follows the road by itself and never minds a bike; nothing that hits it moves it. Where and how many:

- The race spreads them evenly over the track. Each comes when the leading player gets 350 metres near, drives along with the race
  or, half of them, against it, and leaves with the part of the map around the players. The original took one out a step later if
  it could still be seen; ours are gone at once, as each PC sees something else.
- `RaceRules::vehicles_per_km`: one player had 0, 1.5, 5 or 9 to choose from. Two on a split screen had 2 or none, three and four
  1 or none, and circuits never had any: the console couldn't draw more. We take the same numbers unless one chooses another.
- At most 20 at once, as in the original, but for each player.
- `Vehicle::number` counts up and is never given again. Computer riders are meant to crash: each doesn't avoid one vehicle in 22 to
  40, by that number (`DriveStyle::ignored_traffic`). So it must be given out as in the original.
- How fast a vehicle changes its lane and turns goes by steps, as in the original.
- `RaceRules::has_planned_vehicles`, in all our races but not in the comparisons with the original: which vehicles come is certain from the
  countdown on. They have random numbers of their own (`RaceState::vehicle_random`) instead of the race's, come exactly at their place, and
  already stand on the ground. `plannedVehicles()` tells them all, for the setting "Always show cars" (`src/race_view/standing_vehicles.hpp`):
  the picture then also has those that still come and those that have left. They stand still, nobody can hit them, and the race goes the
  same way with the setting or without.

## Free roam

`GameMode::FREE_ROAM` is no race (`ModeRules::roams`, `src/game/race/roam.hpp`): after the start everybody rides where they like, on any
road of the world, until they leave. The original has nothing like it, and in no other mode a line of it runs.

- Cars are free ones (below) that drive along the roads (`Vehicle::is_roaming`), as the original's traffic only knows a race's path. They
  and the people come 350 to 550 metres from the player whom they are for, never nearer to another one, and leave 700 metres from
  everybody. `vehicles_per_km` and `people_per_km` count for each kilometre of road within 550 metres, up to 20 of each for a player
  and about 300 for all together.
- Nobody is wrecked, busted or put back for being far away. Whoever crashes, sinks or falls out of the world goes on in the nearest free
  lane, the way they rode.
- There are no computer riders and no police: they only know the way along a track.
- All pickups of the world lie there. One that was taken comes back when nobody is near.
- Whoever joins later comes near another player. The bike of a player who isn't heard from stands still.

## Free cars

A mod can take a vehicle over from the traffic. Then it has real physics (`src/game/cars`, all our own); without a mod no line of that
runs, but in a free roam. `CarControls` go in, whoever presses them, and `moveCar` moves it a step:

- It moves in parts of about 1/120 of a second, so that 17, 25 and 60 steps a second give nearly the same.
- `car_wheels`: four springs carry it, and each axle pushes against sliding as far as its load and the ground let it. Leaning in bends,
  the nose going down when it brakes, slides, jumps and rolling over all come from that.
- `car_solids`: walls, buildings, trees, placed objects and other vehicles. It is pushed out of them the shortest way. The traffic isn't
  moved by it; two free cars push each other by their masses.
- The race's gravity is 20 metres a second squared, so the engine and the brakes are helped on hills.
- Dirt, grass and water hold a car back, but never by more than half of what its engine can do, or a truck would stay there for ever.
- Bikes, riders and people bounce off a free car exactly as off the traffic. Only the car feels it too, by the masses.
- `car_upright`: on its side, its roof, on top of something, stuck in it or below the ground for 2.5 seconds, or falling without end,
  it is turned back onto its wheels, or put beside the place if that doesn't help.
- A car that stands still rests: that costs next to nothing.
- `car_tuning` has the numbers of each kind, and tells drivers how tightly it can turn and how soon it can brake. `car_physics_test`
  measures whether that is true.

## People

The original calls them props. They stand, walk along the road and now and then run; nobody gets out of the way. Whoever is hit
hard enough falls and stays lying there. A `Person` is on foot and has nothing to do with a bike: what falling and lying is for
them and for a rider is in `physics/lying`.

- They come as the vehicles do: spread evenly over the track (`RaceState::people_plan`), each about 350 metres before the
  leading player, at the right or the left side of the road or in its middle. At most 20 at once, for each player; the original
  had 20 in all. `RaceRules::people_per_km` was 0, 1, 2.5 or 3 for one player. With several there were none, but for the ped hunt.
- `decide` says what they want, `RR_propUpdate` moves them, and `race_view/shown_things` is for drawing.
- `addPerson` puts one anywhere, also before the start, and `removePerson` takes them away. Somebody who came by a call
  (`Person::is_kept`) stays however far away the players are and doesn't count for the limit.
- A ped hunt (`GameMode::PED_HUNT`) is three entries in `MODE_RULES`: a point for each person knocked over, four of them at the
  start and four at the finish. The original had 6 for each kilometre there, no traffic, and at most two players; we take the
  same numbers, but any number may play.
- ORIGINAL BUG: those at the finish come with the first rider. If the players are far behind, they are taken out again at once
  and nobody is there later. `FINISH_PEOPLE_COME_EARLY` switches that.
- Each hit is an event with the person (`RideEvent::person`), how hard and by what: `HIT_PERSON` (a bike, in every step that it
  touches them), `PERSON_RUN_OVER` (once), `PERSON_STRUCK` (every blow that lands, with the weapon and the move),
  `PERSON_KNOCKED_DOWN` (the blow that fells them, after its `PERSON_STRUCK`) and `PERSON_HIT_BY_VEHICLE` (no rider, but the vehicle).

What the comparisons with the original leave out: a person who has just come has some old numbers of whoever was in their place
before, which nobody reads; and how deep somebody is in the ground is cut off at 0.15 metres in the original's own number, in
ours only where it counts.

## A blow

`RiderAttack` in `rider_body.hpp` is all that a rider does with his fists, feet and weapons. A button starts a move
(`attack.hpp`); the pose moves the fist or the weapon, which is a body of its own (`attack.body`); while the move can hit,
`collisions` tests that body against the other riders and bikes, and `hits` does what follows.

- Two who hit each other in the same step both do, even if the first blow knocks the other one out: the original tests one
  blow after the other and the first doesn't end the second. `fight_test` holds that. The one exception is the original's
  too: an empty hand that punches a weapon takes it, and that uses up both blows.
- The `BLOW` event comes before what it leads to (`STUNNED`, `KNOCKED_OUT`, `TAGGED` ...).
- Everything a player sees and hears of it is an event: `ATTACK_SWING` when he strikes, `BLOW`, `BIKE_KICKED` and
  `WHEEL_JAMMED` where the original plays its sounds, with who, whom, the weapon, how hard and where. `is_silent` marks one
  that the original doesn't sound for.

## The original's bugs

`original_bugs.inc` lists every bug that a player could notice, one line each. On always means: exactly
the original. `IN_RACE` ones change the race; the host chooses, and they are in `World::bugs`. `LOOK_ONLY`
ones are each player's own setting. The names in the settings (`rear_ground_test`) and in the language
files (`bugs.rear_ground_test`, `bugs.rear_ground_test.help`) follow from the line.

    if (ride.has(OriginalBug::REAR_GROUND_TEST)) {
        // ORIGINAL BUG, kept: what goes wrong
    } else {
        // what was meant
    }

A bug that nobody can notice gets a comment and no switch.

The map's roads have no height of their own, and the original puts everybody on the lowest ground. On the big bridge that is the
water, so its map forbids putting anybody there (`RoadNode::NO_PLACING`), and whoever crashes there waits very long.
`TrackPath::road_levels` and `is_bridge` are worked out from the ground when a race's content is made; without `LONG_WAIT_ON_BRIDGE` a
rider is put back on the bridge with their help.

How the computer's riders ride and fight has no switches, however odd it looks: that they misjudge, swerve and crash is
part of the game. Their code says in plain comments what it does, and `computer_riders_test` checks that they decide the same
with all bugs off.

## Tests against the original

`tests/original` runs the player's own ROM in an interpreter, with the decomp telling where everything is:
real races with 13 bikes, on eight tracks, in which the player falls, swims, jumps and hops over walls. It
needs `-DOR64_TEST_ROM=<rom>` and the built decomp (`-DRR64_DECOMP_DIR=<folder>`); without them these tests
are skipped. Nothing of the ROM is ever written to disk.

A test names a function and says how to call ours. Each time the original's race calls that function, the
race is read into a `World`, ours runs on it, the original runs, and then every member of every bike and
rider must have the same bits:

    #include "calls.hpp"
    #include "game/physics/contact.hpp"

    int main() {
        return runCallTest("contact_calls_test", {
            {.function = "RR_bikeForcesRiding",
             .ours = [](Call& call) { RR_bikeForcesRiding(call.ride(), call.bike(0)); },
             .variations = 3,
             .vary = [](Call& call, Random& random) { vary(random, call.bike(0).body.vel_next, 5); }},
        });
    }

Add its name to the list in `tests/original/CMakeLists.txt`. The number in `call.bike(0)` is that of the
original's argument. `call.result(...)` compares what is returned, `.vary` changes the race before a call
is tried again, `call.skip("why")` leaves out what we can't do yet, and the report counts it. A difference
is reported with its race, its time, the member and both numbers:

    RR_bikeFindGround    130679 calls,   392037 variations: 1 differences
        race "wild cruiser" after 0.00 s, call 1: 1 members differ
          racer 0 bike obj[4].z: original 656.467102, ours 0

- To test a switch, add `.without = OriginalBug::...` and in `.may_differ` the members that may change
  then: `bugs_off_test.cpp`.
- A call is only varied when no other function in the same list has made it: 0 variations in the report
  means that. Give inner functions a `runCallTest` of their own, as `bike_step_calls_test.cpp` does.
- A new member of `Bike` or `RiderBody` needs a line in `layout.inc` (its place in the original's struct;
  the build checks it against the decomp's headers) and one in `game_memory.cpp`.
- `race.hpp` runs a race by hand: `save()` and `load()` go back to a moment as often as you like, and
  `drive` holds the controller. `races_test.cpp` shows it, and prints how often each state of a bike occurs.
- `whole_ride_test` compares whole races instead of calls: every frame's step, and whole races that ours rides
  by itself from the grid to the finish, the computer's riders and brawls too.
- `maths_test all` compares the sine and cosine of every float there is; without `all` a sample.

## What differs on purpose

- **Ground everywhere.** The original has only the cells near the players in memory, and beyond them there
  is no ground. We have the whole map. The tests take away the cells that the original hasn't loaded.
- **Sparks take no random numbers from the race.** In the original they do, but only near a camera, so the
  race depended on who was looking. The tests keep the original's cameras away from them. The same goes
  for the sounds that are picked at random, and for the splash of a wheel.
- **No limit on collisions.** The original has room for 36 and 133 squares of its two grids and looks through
  all of them for each square; we look the neighbours up. The order of the pairs is the original's:
  `many_riders_test` compares it with 1000 riders.
- **As many riders as you like, who come and go.** The grid goes on backwards along the road behind the original's 14
  places. The original only knows riders up to two curves behind the start, so for those further back
  that road is a way of its own (`approach.hpp`), with more than 15 riders only, and until they have reached the path. Who is put back after a crash gets
  faster with every place that he is behind; with more riders the last one is as fast as the original's last. The original has nobody who joins or leaves, so those rules are ours.
- **`RR_randI` never gives its upper limit.** The original's did once in 33 million, and whoever used it
  then read past the end of a list.
- **All steps of a race are equally long.** The original's are as long as its last frames took. Much in it
  is per step and not per second, so the rate decides how it rides: with 60 a second bikes hardly leave the
  ground, in the original's own code too. `RaceRules::steps_per_second` is the host's choice for the whole
  race, 25 unless he changes it. `ride_rates` (in `tests/race_view`) measures what differs.
- **Drawn and steered at the screen's rate, all the same.** Each step is done as soon as its time begins, and again
  from the same start whenever a player does something else before it is over (`RaceScreen`, `RaceDriver::redo`). The
  last time counts, so every step ends bit for bit as if it had been done once: `ride_test ... feel` compares them,
  crashes included. The pictures go over to a new end within one step (`CatchUp` in `race_view/rider_sight.hpp`).
- **Held wheelies throw the rider off, as on the N64**, though a race has only 25 steps: `RaceRules::wheelie_steps`. In
  the original that depends on the steps a second (`ride_rates ROM wheelies`). The launcher's races have it on, a
  `World` of its own doesn't, so the comparisons with the original aren't touched.
- **Two choices that aren't the original's maths**, both off at first: `RaceRules::handling`
  (`physics/handling.hpp`: throttle, steering and heading follow as fast as with 60 steps) and
  `RaceRules::has_n64_jumps` (`physics/n64_jumps.hpp`: 60 steps, but bikes leave the ground as with 25).
