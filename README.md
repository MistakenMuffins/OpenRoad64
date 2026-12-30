# Open Road 64: the Road Rash 64 PC port

![Progress](docs/progress.svg)

## Mission

My mission is to rebuild Road Rash 64 for PC and give Road Rash fans a clean, usable project to work from.

Additionally, my plan was to incorporate as much modding and tools into this game to allow for this to work in the future no matter what happens. Hence the built in editors, so no special programs or code is needed: just the game is all. 

If you're interested in some modding/game deep dives into coding, I've decided to make a discord server, being that forums are all but extinct nowadays. 
[discord.gg/R2DrzDS9vx](https://discord.gg/R2DrzDS9vx) Mainly just to talk about our fav games, modding and ideas and such.

## Play it

You need Windows 10 or 11 (64-bit), a graphics card whose driver has Vulkan 1.3, and **your own ROM of Road Rash 64, USA v1.0**
(`.z64`, `.n64` or `.v64`). The ROM isn't included, and please don't ask for one.

1. Download the newest `OpenRoad64-....zip` from the [releases](https://github.com/MistakenMuffins/OpenRoad64/releases) and unpack all of it into a folder of its own, not into Program Files.
2. Start `OpenRoad64.exe`. The program isn't signed, so Windows may warn that it doesn't know who made it: "More info", then "Run anyway".
3. Choose "Choose ROM", or drop your ROM on the window. It is only read, never changed or copied.
4. Choose "Start game".

F1, or Back on a gamepad, opens the settings at any time, also during a race. The keys and buttons are there under Controls, and
all of them can be changed.

### What is in it

- The whole game: the Big Game from the first bike to the credits with six places to save, and Thrash with every track and mode
- Computer riders, fighting, traffic, people at the road and the police, or play as the police yourself
- Up to four players on one PC, or online with others
- Any resolution up to 32:9, 60fps or higher, sunlight, shadows, weather, and the original's look if you like that better
- Replays, and mods made with Lua: see [Making mods](docs/modding.md). There are editors for them, see "For power users"

### For power users

Settings, Dev has tools for those who make mods or like to take things apart: the World Editor, the Animation Maker and the Object
Editor in the main menu, a debug panel for races (F3) and a key for all lights (F4). **All of them are off at first**; switch on what you
need. If something looks broken after using them, switch them off and start a new race before you report it.

### Good to know

- This is an early version. Online play has been tested with two PCs in one local network; The host needs UDP port 7764 open in their router, and everybody needs the same version of the game.
- Your settings, saved games and mods are in the game's folder. For a new version, unpack it over the old one.
- If something goes wrong, open an [issue](https://github.com/MistakenMuffins/OpenRoad64/issues) with the newest file from the folder
  `logs`, and after a crash also what is in `crashes`. Look through them first if you don't want to show your folders' names.
  Never attach your ROM.

# For developers

Everything below is about the source code.

The game comes from the [matching decomp](https://github.com/MistakenMuffins/RR64_Decomp). The launcher is the first screen, drawn
with SDL. What comes after it draws with Vulkan in windows of its own, and the launcher comes back when they are closed.

No code or art from the recomp or the original game is in here. The background is my own art, and the launcher's lettering is
drawn by my code. Players bring their own ROM; it is checked, never copied.

## Languages

Copy `lang/en.json` to a new file such as `lang/de.json`, change `language.name` and the texts, and
keep the keys and the `{placeholders}`. The language is then a choice under Settings, Gameplay. What
a file lacks shows in English. The lettering has no letters with accents yet; they show as a crossed
box. In the source, `langText("launcher.start")` gives the text; `lang_test` fails if a key is
missing from `en.json` or no longer used.

## Discord

Friends on Discord can see the track that somebody rides, the race and their place in it, or that they are in the menus or an
editor. The game tells it the Discord program on the same PC and nobody else, and never says who plays online with whom or
where. A switch under Settings, Gameplay turns it off.

## Your own music

Put songs into the folder `music` beside the game, also in folders in there: `.mp3`, `.ogg`, `.wav`, `.flac`, `.m4a`, `.aac` or `.wma`, up
to 30 minutes each. They play in turn with the game's songs. Settings, Audio chooses between the game's songs, yours and both, shows what
plays, goes to the next song, and opens the folder. All but `.ogg` and `.wav` are read by Windows itself.

## Updates

When it starts, the game asks GitHub which release is the latest, and the first screen gets a row for its page if that is newer.
It downloads and changes nothing by itself, and sends nothing but the program's name. A switch under Settings, Gameplay turns it off.

## When something goes wrong

Beside the program, `logs/` has the last 50 logs, and `crashes/` a folder with a report and a
minidump for each crash. If the main loop stands still for five seconds, the log gets what every
thread was doing. For a final build, `-DOR64_DEV_TOOLS=OFF` leaves out the checks and the watchdog,
`-DOR64_CRASH_HANDLER=OFF` the crash handler.

## Build

Needs CMake, a C++20 compiler, SDL3 (3.4 or newer) with rendering, and `glslc` from the Vulkan SDK
(vulkan.lunarg.com). An installed SDK is found by itself; otherwise add `-DOR64_GLSLC=<path of glslc>`.
Players need none of it, only a graphics driver with Vulkan 1.3.

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL3_DIR=<SDL3's cmake folder>
    cmake --build build
    build/launcher_test <your ROM> <empty folder> art

For a release add `-DOR64_DEV_TOOLS=OFF -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`: then players need no Visual C++ runtime. The
tests of the game's parts are a project of their own in `tests/`; `-DRR64_DECOMP_DIR=<folder>` and `-DOR64_TEST_ROM=<your ROM>` add
those that compare them with the original.

## Progress bar

`docs/progress.json` lists the parts of each step. Set one to `true` once it is finished and tested, and run
`python tools/progress.py` before pushing; it draws `docs/progress.svg` anew. What is planned for later is under `later`; it
is only named and doesn't count.

## Licence

The code of Open Road 64 has the MIT licence, see `LICENSE`. What others made is in `third_party` with its own licences.
Road Rash is a trademark of Electronic Arts. This project is made by fans, and nobody has licensed or endorsed it.
