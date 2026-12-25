# Online

`src/net` lets any number of riders share a race. `src/online_game` opens and joins games for the
program, `src/race_screen/net_race` rides in them. Nothing listens or connects before the player
chooses Host or Join on the race page.

## The idea

A step of the race gives the same bits on every PC if it begins with the same `World` and everybody's
input is the same. So no places and speeds are sent. The host decides what everybody did in each step,
and tells it: 4 bytes for a rider, and only for those whose input has changed. Each PC works out the rest.

What isn't input is sent as well: what scripts, the console, or people who come and go have changed in
the `World`. The host compares its parts before and after them (`world_parts`), so a script may change
what it likes without a thought for the network.

Because of this, a race costs hardly more to send with 50 riders than with 2, and what people see is
exact: every contact, jump and crash is worked out with the full physics.

## What the host decides

The track, the mode and laps, the level, steps a second (17 to 60), handling, N64 jumps, how held
wheelies end, the original's bugs, catching up, the random numbers' seed, the mods, and when the race
starts, starts again and ends. All this goes to the clients with the race (`RaceSetup`, `RaceRules`).
Bikes and tracks come from each player's own ROM and mods; a checksum shows whether they are the same, and
who has others is refused.

A client only decides what its own riders do, and their names, bikes and looks. The host checks every
packet: a client can send nonsense, but it can't change the race.

## The host

`Host` runs the race and never waits for anybody. If a rider's input is missing when its step comes, he
does what he did last. `HostThread` keeps it going on a thread of its own, whatever the windows are
doing. The players at the host's PC connect to it like all others, only inside the program, so there is
one path for everybody.

Steps go out in packets that may get lost: each step at least three times, and later again until the
client has it. Whoever lacks too much, or has just joined, gets the whole `World`. Once a second a
checksum of the `World` goes along. A client that has another one asks for the whole `World`; if that
happens again and again, it is told that its game differs.

## A client

`ClientRace` has two Worlds:

- the confirmed one, which has done exactly what the host told;
- the shown one, which is ahead. It is a copy of the confirmed one, with the steps up to now done with
  the player's own input, and with what the others did last.

The clock runs so far ahead of the host that input arrives just in time. So the own bike answers in the
next step, however far away the host is. When news comes and everybody did what was assumed, nothing has
to be done again. Otherwise the shown World is made anew from the confirmed one.

The others are shown at the same moment as the own bike, not in the past. That is why riders can push
each other: both sit where the physics has them. The price is that somebody who suddenly steers was
guessed wrongly for the time his input is under way.

**Corrections.** If a guess was wrong, the riders' places in the race are put right at once, and the
picture glides there: `RiderCorrection` holds the difference, half of which is gone after a tenth of a
second. Being put back on the road, or a difference too large to glide, is a cut.

**Events.** What a player's own rider does is reported when it is predicted, what the others do when it
is confirmed. So is what can't be taken back: the finish, and a wrecked bike. Nothing is reported twice.

**Random numbers.** Online each rider has his own row (`RaceRules::has_own_randoms`). With one row for
all, as in the original, one wrong guess would change everybody's numbers. Races on one PC keep the
original's order.

## One PC without a network

Those races use `LocalRace`, not a host with a client inside the program. It can pause, change the bugs
in the middle, and has no second World to keep. Both are a `RaceDriver` for the race screen.

## Rules for the code

- Whatever changes the race must depend on nothing but the `World` and the inputs: no time of day, no
  `<cmath>` sines, no order of addresses, nothing kept outside.
- A new part of the `World` needs its line in `world_parts`. `world_parts_test` finds a forgotten one.
- Times are in seconds and become steps with the race's own rate. There is no fixed number of steps a second.
- Raise `PROTOCOL_VERSION` with every change of what is sent, or of what a step does.

## Several programs on one PC

They share `settings.txt`. Each writes only what was changed in it, and keeps the rest. Logs and crash
reports carry the program's number.

## Tests

`tests/net` puts a host and clients into one program, with made-up delay, jitter and lost packets, and
compares their Worlds bit by bit. `net_speed <ROM>` prints corrections, bytes and time for each delay.
