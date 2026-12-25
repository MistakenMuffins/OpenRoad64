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
| `physics/collide.c` without vehicles, props and pickups | `physics/collide` |
| `physics/collide_game.c` without those and without blows | `physics/collisions` |
| `ai/draft.c` without the rubber band | `physics/draft` |
| `physics/rider.c` without the weapons and what he picks up | `physics/rider_step` |
| `core/bezier2.c` | `race/bezier2` |
| `ai/path.c`; from `ai/route.c` the node list and the places along it | `race/track_path` |
| `ai/track_roads.c`; from `ai/route.c` the way through the junctions, the turns and the signs | `race/roads`, `race/track_turns` |
| `ai/route.c`: `RR_racerInfo...`, the way back; `ai/cpu.c`: `RR_racerFollowPath`, `RR_racerTrackUpdate` | `race/racer_info` |
| `ai/route.c`: `RR_racerPutBack...`; the end of `physics/bike.c`; `RR_racerRubberBand` for players | `race/put_back` |
| `race/race_frame.c`: `RR_raceUpdate` without traffic, people and pickups | `race/race_step` |
| `race/race_setup.c`, `race/race_over.c` without traffic, police, people and pickups | `race/race` |
| `g_race`, `RacerInfo`, `PathPos`, `g_race_order` | `World::race`, `Rider::info`, `Rider::path` in `race/standing.hpp` |
| `Bike`, `BikeWheel`, `Body`, `Rider` | `Bike`, `BikeWheel`, `Body`, `RiderBody` in `physics/` |
| `g_bike_param_table` and the tables by speed class | `RideTuning`, `BikeTuning` in `physics/tuning.hpp`, filled from the ROM by `assets/ride_tuning` |
| `g_frame_dt`, `g_frame_dt_sq`, `g_frame_rate` | `StepLength` |
| `g_speed_class`, `g_race_setup.mode` | `World::rules` |

Not here yet: attacks, traffic and props.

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

- `RR_cpuAttack` (`cpu_attack.cpp`) and the vehicles in `RR_cpuAvoidTraffic` (`lane.cpp`) are still empty, each in one place.
- Some of it counts steps, as in the original: a rider looks every 64 steps whether they are stuck, every 28 for the way
  when they have lost it, and every 16 for the road's edges. With more steps a second they notice that sooner.
- Everything beside the road counts as an obstacle. The original has room for 191 and forgets some at random on five tracks
  that have more; ours keeps them all.
- Where something blocks the whole road, the original takes a gap from before its list, which is whatever lies in the
  memory. Ours stays where they wanted to ride.

Riders may be added to `World::riders` or removed between any two steps: `beginRaceStep` puts the new ones
on the grid, or beside the last one if the race is on. Nobody has to be told.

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
- `.draws_later = "RR_..."` names what we leave out for now and what draws random numbers. After calls that
  got there only the random seed isn't compared; the report counts them.
- A new member of `Bike` or `RiderBody` needs a line in `layout.inc` (its place in the original's struct;
  the build checks it against the decomp's headers) and one in `game_memory.cpp`.
- `race.hpp` runs a race by hand: `save()` and `load()` go back to a moment as often as you like, and
  `drive` holds the controller. `races_test.cpp` shows it, and prints how often each state of a bike occurs.
- `whole_ride_test` compares whole races instead of calls: every frame's step, and ten races that ours rides
  by itself from the grid to the finish, the computer's riders too. Once without their attacks, and once with
  whom they attack taken from the original.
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
- **As many riders as you like, who come and go.** The grid goes on backwards behind the original's 14
  places. The original has nobody who joins or leaves, so those rules are ours.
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
