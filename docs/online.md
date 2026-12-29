# Online

`src/net` lets any number of riders share a race. `src/online/online_game` opens and joins games for the
program, `src/race_screen/net_race` rides in them. Nothing listens or connects before the player
chooses Host or Join in the multiplayer menu.

## The idea

A step of the race gives the same bits on every PC if it begins with the same `World` and everybody's
input is the same. So no places and speeds are sent. The host decides what everybody did in each step,
and tells it: up to 5 bytes for a rider, a little more while he holds a button of a mod, and only for those whose input has changed. Each PC works out the rest.

What isn't input is sent as well: what scripts, the console, or people who come and go have changed in
the `World`. The host compares its parts before and after them (`world_parts`), so a script may change
what it likes without a thought for the network.

Because of this, a race costs hardly more to send with 50 riders than with 2, and what people see is
exact: every contact, jump and crash is worked out with the full physics.

## What the host decides

The track, the mode and laps, the level, steps a second (17 to 60), handling, N64 jumps, how held
wheelies end, the original's bugs, catching up, the computer's riders and how good they are, the police, vehicles and people,
the weather and the time of day, the random numbers' seed, the mods, and when the race starts, starts again and ends.
All this goes to the clients with the race (`RaceSetup`, `RaceRules`).
Bikes and tracks come from each player's own ROM and mods; a checksum shows whether they are the same, and
who has others is refused.

A client only decides what its own riders do, their names, bikes and looks, whether they are ready, and what
they write. The host checks every packet: a client can send nonsense, but it can't change the race.

## The host

`Host` runs the race and never waits for anybody. If a rider's input is missing when its step comes, he
does what he did last. `HostThread` keeps it going on a thread of its own, whatever the windows are
doing. The players at the host's PC connect to it like all others, only inside the program, so there is
one path for everybody.

The host brings the computer's riders (`addComputerRiders`); what they do isn't sent, as each PC works it out alike. The
computer also rides for a player who isn't heard of any more, until they are back.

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

With every step the host tells how early the newest input came, and the clock learns only from that. So the
host tells it of any input, however early or late, even if it keeps none for later than
`LONGEST_AHEAD_SECONDS`. That is also the most that a client rides ahead of the last news. When the race has
another number of steps a second, the host forgets the input for later steps, and takes new input only from a
client that has heard of the change: before that, the numbers of its steps mean other moments.

The others are shown at the same moment as the own bike, not in the past. That is why riders can push
each other: both sit where the physics has them. The price is that somebody who suddenly steers was
guessed wrongly for the time his input is under way.

**Corrections.** If a guess was wrong, the riders' places in the race are put right at once, and the
picture glides there: `RiderCorrection` holds the difference, half of which is gone after a tenth of a
second. Being put back on the road, or a difference too large to glide, is a cut.

**Lights.** They change nothing in the race, but mods flash them, and news comes unevenly. So they are shown as
they were a fixed number of steps ago (`LightDelay`), each change for as long as at the host. What the own
players switch with their buttons since then shows at once.

**Events.** What a player's own rider does is reported when it is predicted, what the others do when it
is confirmed. So is what can't be taken back: the finish, and a wrecked bike. Nothing is reported twice.

**Random numbers.** Online each rider has his own row (`RaceRules::has_own_randoms`). With one row for
all, as in the original, one wrong guess would change everybody's numbers. Races on one PC keep the
original's order.

## The lobby

`net/lobby.hpp` has what the players see of each other besides the race: who is there with which bike and rider, who is
ready, who hosts, each one's ping, the chat, and the race that the host has chosen. The host keeps it and tells everybody;
`Client::lobby()` is a client's copy, and `OnlineGame::lobby()` the same for the program. It works in the same way before,
during and after a race. Players' marks, pings and chat aren't in the `World`, so a race with chat is the same as one
without, bit for bit. The next race is: while none is on, the host changes the `World`'s track and rules, as before.

What the players look at is Lua: `mods/base/menus/online.lua` has the pages before a race and what replaces them during one, and
`mods/base/hud/chat.lua` shows new lines while one rides. They use `online.*`, which `src/online/online_ui.cpp` makes from
`OnlineGame`; docs/modding.md has its list. During a race T opens the line to type in, unless somebody at this PC rides with
that key. Whoever types rides on, with a gamepad or the mouse; the keys only write until then.

**Who is there.** The whole list goes out again when something in it has changed, but at most ten times a second. The pings
follow every 2 seconds. The host measures them, and the time that a program needs to answer, about one picture, is in them.

**Picking bikes.** Once the host has decided on a race (`Host::letPick`), everybody picks a bike and says that he is ready.
The race begins when all are, or when the host starts it anyway. Whoever isn't heard of any more isn't waited for. The host can
also go back (`stopPicking`). Letting them pick and every start of a race take all marks away.

**Watching.** In the program's games whoever comes during a race watches it, and rides in the next one
(`HostSettings::late_players_ride`). So does whoever is wrecked or busted: `RaceScreen` then shows somebody else, the players
first. Nobody has to leave for that, and the race goes on until the host or its end ends it.

**Chat.** The host gives each line a number and keeps the last 50. A client gets all those that it hasn't got yet, so who
comes late or was away for a moment needs nothing special. Texts are cleaned like names: only proper UTF-8, no control
characters, nothing invisible, at most 240 bytes. The host drops what is too much: a connection may send 8 lines at once and
then one each second. An honest client stops a little earlier and says so (`say()` gives false). Who has written a line
follows from the connection. Lines aren't written to the log. Who leaves and joins again may send 8 lines at once again;
against somebody who does that on purpose there is only removing him.

**Removing a player.** There is no message for it: only the program that hosts can do it (`Host::removePlayer`), so no client
can even try. Players at one PC share a connection, so all of them go (`LobbyPlayer::pc` shows who belongs together). The
host then lets nobody in from that IP address until he stops hosting. The address is the only thing about a stranger that
he can't simply make up, as the host's answers have to reach him. Still, this is what it can't do:

- Who gets another address, by a VPN, a phone or a restart of his router, can come back.
- Several PCs behind one router have one address, seen from outside. If one of them is removed, the others may stay, but
  nobody new gets in from there. Who loses the connection can come back with his key (`ClientSettings::rejoin_key`); the
  program doesn't keep that yet, so for now he can't.
- On the host's own PC all windows have the same address. After one of them is removed, no other can join from there.
- After the host has stopped and hosts again, everybody can join.

A name says nothing about who somebody is. The host only sees to it that no two are the same.

## Finding games

While the page for joining is open, `GameSearch` asks in the PC's own networks once a second whether somebody hosts, by
broadcast to the usual port and the player's own. A host answers with his name, how many are there, the track, and whether a
race is on. He only answers addresses nearby, and never with more bytes than he was asked with, so nobody can use him to flood
somebody else. Games on the internet can't be found like this: for those one types the host's address.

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
compares their Worlds bit by bit. `fight_test` does it with players who strike each other all the time. `net_speed <ROM>` prints corrections, bytes and time for each delay.
