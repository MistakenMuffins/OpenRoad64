# Sound and music

All sounds and songs come out of the player's own ROM while the program runs. None are in this project, and
neither is any code of the libraries that the original used: how its data is made up and how it sounds was
worked out from the data and from what the original's machine code sends to the speakers.

## What is where

| | |
|---|---|
| `src/assets/sound` | Reads the ROM's sounds and songs into plain recordings |
| `src/assets/asset_names.inc` | A name for each: `SOUND_CRASH_1`, `SONG_3` |
| `src/audio/mixer` | Mixes whatever plays into one stream. Knows no device and no game |
| `src/audio/loudness.hpp` | How loud the original's volumes are |
| `src/audio/speakers` | Which speaker gets how much: stereo, headphones, 5.1, 7.1 |
| `src/audio/music` | The original's music player: `src/audio/music.c` of the decomp |
| `src/audio/sound_lists` | Which sounds belong together: the original's `src/audio/sound_util.c` |
| `src/audio/sound_output` | The device, with SDL |
| `src/race_sound/sfx` | The sounds of a race, one function each, as the original's `src/audio/sfx.c`: which one, how loud, how high, how often |
| `src/race_sound/page_sounds` | The names that `sound.play` has for those of the pages after a race |
| `src/race_sound/race_sounds` | When they are called: it is told each step of a race once, with its events |
| `src/program/game_sound` | All of it together, for the whole program. This is what the game calls |

```cpp
sound.play(SOUND_NOTICE);
SoundId engine = sound.play(SOUND_CAR_ENGINE_1, {.volume = 100, .place = car.position});
sound.mixer().setPlace(engine, car.position);              // while it plays; also volume and pitch
sound.play(SoundList::BLOW, {.place = rider.position});  // one of several
sound.setMusicLevel(MusicLevel::RACE);
sound.chooseSong(baseId(SONG_3));                        // over and over, for a mode or a menu
```

## Rules

- What sounds never changes a race. It has its own random numbers, never `World::random`.
- The game says what sounds and where, never which speaker. With several players at one screen everything
  comes from the middle and is as loud as for the nearest of them.
- Volumes are the original's, 0 to 255, so numbers from the decomp can be used as they are.
- There is no limit to how many play. Only the 128 most important ones are mixed; the rest goes on unheard and
  comes back when there is room. With the same importance the loudest are heard.
- The device can go away at any time. Then it goes on with the default one, and without any device time
  goes by all the same, so nothing waits for a sound that never ends.

Not here yet: zones with an echo of their own. All sounds go through `Mixer::renderPart`, one after the other and each
with its place: there a zone would take its share.

## A race

`RaceScreen` tells `RaceSounds` of each step once nothing can change it any more, with the events that it sent (`RideEvent`)
and who listens. So a step that is done again is heard once, as it was in the end.

- **Events** are heard once: crashes, blows, swings, cries, weapons, wheels that land. `RideEvent::is_silent` marks those few that
  the original has no sound for although it has one for others of their kind.
- **Lasting sounds** follow from the World itself, in each step: engine, tires, a fallen bike that slides, sirens, vehicles.
  Whatever nobody asks for in two steps stops. So a wrong guess online can't leave a siren behind, and they
  stop while the host is silent, when somebody leaves, and when whoever watches takes another rider.
- **How often**: of each kind (`SfxKind`) every rider has one in so many seconds, by the race's own clock, which stands still in the
  pause menu.
- **Who listens** is a list of riders, those of the players at this PC. Their own sounds are loud and in the middle; everybody
  else's come from where they are, down to nothing at 130 metres. It may change at any time.
- The pause menu, a restart and leaving the race stop everything. After the pause the lasting ones are there again with the
  next step.
- Behind the results the race goes on and is heard, as in the original. Only a player alone who was wrecked or busted sees
  another page there: it stops everything and has a sound of its own. The same goes for several players if all were wrecked
  before anybody finished: the original goes straight to its statistics, which are silent.
- `World` is only read. What goes on from step to step (what plays, since when) is in `RaceSfx`, never in the World and never sent.

A new sound: one function in `sfx`, and one line in `RaceSounds::tellEvent`, or in `RR_bikeSoundsUpdate` if it lasts.

A mod's bike sounds like the one that it looks like (`BikeKind::looks_like`).

The race's statistics, "won", "qualified", "lost" and "game over" have their functions (`RR_sfxRaceWon`, `RR_sfxStatBatteries` ...),
but their pages aren't in the program yet, so nobody calls them.

## The data in the ROM

Four files behind each other. All numbers have their highest byte first.

| From | What |
|---|---|
| `0x1305500` | The list of recordings |
| `0x1312CF0` | The recordings themselves |
| `0x1E06160` | The effects |
| `0x1E08380` to `0x1E08690` | The seven songs, `0x70` bytes each |

**The list of recordings** begins with 16 letters, `N64 PtrTablesV2`. At `0x20` stands how many there are (312), then where
four lists are: a note for each, a fine tuning for each (always 0), and where each one's entry is. The note is a signed
byte: 0 for the 30 recordings that have 44100 samples a second, -12, an octave lower, for the 282 with 22050.
An entry has six numbers of four bytes: where the recording is, how many bytes, 0, where its loop is or 0, where its table
is, 0.

**A recording** is packed: 9 bytes for 16 samples. The first byte's upper half says by how many bits the 16 numbers of
4 bits that follow are shifted up, the lower half which of four predictors is used. A predictor has two rows of 8
numbers, in 2048ths, one for each of the last two samples. Every 8 samples are guessed from the two before them and the
numbers that were already read, and the shifted number is added to the guess. The result is cut off at 16 bits.

**A loop** has its start, its end, how often (always for ever), and the 16 samples before the start as they come out of
the unpacking. 52 recordings have one. Ours are unpacked as a whole, which gives the same samples: the tests check it. Some
loops jump where they start over, so they click a little: that is in the original.

**An effect** is a list of commands. All 312 look the same but for two numbers: which recording it is (always the
one with its own number) and for how many ticks it plays. `7F FF` means for ever. A number is one byte below `0x80`, or
two, of which the first has its highest bit set and holds the upper part. The rest, volume, middle, no attack and no end, is
the same everywhere. Each has an importance, too, which is always 100.

**A song** is not a tune with notes and instruments either: it is one long recording (the numbers 29 to 35), played as
one note. So the seven songs are effects of one to two minutes.

## What the original makes of it

- It makes 736 stereo samples at a time, 44100 a second. Its player goes on 60 times a second, by 409/256 ticks for effects
  and 204/256 for songs.
- A sound ends after its ticks, whatever its pitch, and is cut off there. If its recording is shorter it is silent before.
- The volume that counts is `volume * 127^3 / 8192`, cut to a whole number, at most 32767, less 1. Divided by 32768
  and squared that is what the samples are multiplied by. So everything from 132 on is equally loud, and the player's
  own 140 is, too.
- Everything comes from the middle: 128 of 255. The original never uses anything else, and no echo.
- Every start and every change of volume glides, in a straight line, over 736 samples. A stop doesn't.
- The pitch is in semitones.
- Between two samples it calculates with four of them and one of 64 curves. They all belong to one well-known family (the
  cubic one with two numbers, here B = 0.58 and C = 0.2), found by fitting the chip's output. What gets louder than 16
  bits can say is cut off before the volume is applied.
- 16 sounds play at once. A new one only replaces a less important one.
- Music: the songs are played in an order that is shuffled once, when the main menu opens for the first time; the first
  is always the same. Each place in the game wants one of three volumes: in the race, elsewhere (menus, and after
  the finish), or none (statistics, wrecked, busted, game over). The volume glides there, all of it in 1.3 seconds.
  The pause menu silences it at once.
- Its menus make no sound at all when one moves, chooses or goes back. Only the cheat codes and the Controller Pak do
  (`SOUND_NOTICE`). So ours are silent as well.

## What is different here

| | Why |
|---|---|
| Changes and ends come up to a frame, 17 ms, earlier or later | The original can only change something at quarters of its 736 samples, and its 60 steps a second don't fit those. How far it is off drifts, and nobody planned it |
| A stopped sound fades in 5 ms | The original's stop clicks |
| Too much at once is turned down for a moment | The original cuts it off, which crackles |
| The middle is the middle | The original's is a tenth of a decibel to the left for effects, to the right for songs |
| Recordings with 44100 samples a second start 3 samples later | The original's chip begins them that much earlier |
| Sounds can have a direction | So one hears where others are; with Stereo and split screen it is less, or none |
| No 16 voices | They were for the console's sake |
| The engines of the four nearest other bikes are heard, up to 80 metres away and much softer than one's own. Whoever comes past much faster or slower is loud for a moment, higher as they come and lower as they go, with the wind of a passing car | In the original only one's own engine is heard, so the others are silent. Settings, Audio, Other bikes' engines: Off is as in the original |
| Of several cries or blows never the same twice in a row, each up to 0.8 semitones higher or lower | It is less tiring. Settings, Audio, Varied sounds: Off picks as the original does |

A sound with a direction still has the original's volume: as far away as it is from the nearest listener's bike, over the
ground, down to nothing at 130 metres.

In a race:

| | Why |
|---|---|
| What others do can be up to 4 of 255 louder or quieter, and skids come one step later | The original works them out in the middle of a step, we at its end, when it is certain. One skid in some hundred, that is over within its step, isn't heard at all |
| A vehicle's sound may begin one step earlier | The same: it brakes or drives on at the end of a step |
| Sounds with a delay come on time | The original looks for them once in each picture, and only has room for five |
| A pause drops those that still wait | The original plays them behind its menu |
| The music comes back on the settings' Audio page | The pause is silent as in the original, but whoever chooses a volume has to hear it. On the rows In game and Elsewhere it is as loud as it would be there. The same in the launcher and in the menus' options |
| Vehicles that leave the race stop | In the original one's engine could go on |
| Nobody shouts who isn't one of the police | The original asks for a sound that it doesn't have |
| Weapons that players at other PCs choose aren't heard | It would be in the middle and loud. The original has no other PCs |

Bugs of the original that can be heard, each with its switch, on by default:

| | |
|---|---|
| `NO_MUSIC_AFTER_CAMERA` | Music stays away after the pause menu's camera page |
| `ONLY_FIRST_PLAYER_HEARS` | On a split screen everybody only hears what is near the first player |
| `LIGHT_FALLS_EQUALLY_LOUD` | A factor that is too small makes all light falls equally loud |
| `SILENT_BLOWS_ON_THINGS` | A blow on a house or wall sounds by how hard the rider's body hits it, not the weapon |

## Tests

| | |
|---|---|
| `tests/original/sound_calls_test` | The original's machine code, with its sound chip's program, against ours, sample by sample: all effects, volumes, pitch, four at once, all seven songs from beginning to end, the music player over 20,000 pictures, and all lists |
| `tests/original/race_sounds_test` | The original's machine code against `sfx`: 43 functions with 8,000 calls each, every bit the same with varied sounds off and the bugs on; and eleven whole races, one of them also behind its results, picture by picture. What may differ there is at its top |
| `tests/race_sound/race_sound_test` | Without a ROM: what comes, goes and stops when, who hears whom, the switches, the end of a race |
| `tests/audio/mixer_test` | Clicks, times, importance, speakers, headphones, too much at once, what 200 sounds cost |
| `tests/audio/sound_rom_test` | All of the ROM's sounds as numbers; loops; damaged ROMs. With a folder it writes examples as WAV files, to listen to |
| `tests/audio/sound_output_test` | Devices that come and go, with SDL's dummy |
| `ride_test ... sound` | The music in a race and in its pause menu; what the settings do; which sounds a race full of fights and vehicles asks for; pause, restart, results; steps done again are heard once; 24 races through all modes, one to four players, up to 200 riders, tracks from all over |
| `ride_test ... online` | Two PCs' worth of windows: both hear their engines, also after the host begins anew, and nothing once it is over |
| `ride_test ... listen` | No test: writes a minute of a race and each of its sounds as WAV files, to listen to. They are the ROM's: never into git |

`tests/original/rsp` runs the program of the console's sound chip, which is in the ROM too. It was written from what is
known about the chip, only does what these tests need, and is never part of the game.

No test ever opens a real device.
