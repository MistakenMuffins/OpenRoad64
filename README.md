# Open Road 64: the Road Rash 64 PC port

![Progress](docs/progress.svg)

## Mission

My mission is to rebuild Road Rash 64 for PC and give Road Rash fans a clean, usable project to work from.

I do not want money, and I won't be posting donation links or any socials. I am doing this simply for the love of the game
itself, and out of my own desire to delve deep into its code and understand how it works.

## About

The launcher is done as a first version, and a race can be ridden: alone, or with up to four players on
one PC, or online with others. Computer riders fight, people walk beside the road, and the
police chase everybody, or are the players themselves. The music plays, and the race is heard. The Big Game can be
played from the first bike to the credits, with six save places. The game comes from the matching decomp.

The launcher is the first screen, drawn with SDL. What comes after it draws with Vulkan in windows
of its own, and the launcher comes back when they are closed: a race, or the viewer.

No code or art from the recomp or the original game. The background is our own
art, and the lettering is drawn by our own code. Players bring their own ROM; it is checked, never copied.

| File | What |
|---|---|
| `src/main.cpp` | Opens the window, runs the launcher, starts the game |
| **`src/launcher/`** | **The first screen** |
| `launcher.cpp` | Start, ROM choice, settings, exit |
| `race_page.cpp` | What the pages before a race do. The pages themselves are Lua, in `mods/base/menus/` |
| `picture_scene.cpp` | The moving scene behind it, made from the pictures in `art/` |
| `road_scene.cpp` | A road drawn by code, used when there is no background picture |
| `rom.cpp` | Checks the ROM is USA v1.0, in any of the three byte orders |
| **`src/menu/`** | **Every menu, in the launcher and over a race** |
| `menu_painter.cpp`, `menu_list.cpp` | Text, boxes, buttons and rows for all of them |
| `menu_input.cpp` | Turns keys, gamepad and right click into menu actions |
| `input_labels.cpp` | What keys and buttons are called |
| `settings_menu.cpp` | The settings with their sections. F1, and Back on a gamepad, open and close them anywhere, also during a race; nothing else can be put on those two |
| `player_tabs.cpp` | The players' tabs on its Controls page, where they are added and removed |
| `game_ui.cpp`, `script_menu.cpp` | The HUD and the menus that mods make with Lua; the base game's are in `mods/base/` |
| `vector_font.cpp` | Our lettering |
| **`src/online/`** | **The online game that the player hosts or has joined** |
| `online_game.cpp` | Hosts a game or joins one, for the race page and the race screen |
| `online_ui.cpp` | What Lua sees and does in it: the players, the chat, being ready |
| **`src/program/`** | **What the launcher, the race and the viewer all need** |
| `languages.cpp` | Reads the language files, changes the language |
| `crash_message.cpp` | What the player sees after a crash, in their language |
| `drawing.cpp` | Loads the ROM and starts Vulkan with the player's settings; chooses which part of the world is drawn |
| `game_sound.cpp` | All that can be heard, for as long as the program runs: sounds, music, the device (see `docs/sound.md`) |
| **`src/discord/`** | **What friends see on Discord while somebody plays (see below)** |
| **`src/settings/`** | **What the program remembers** |
| `settings.cpp` | `settings.txt`, kept beside the program |
| `controls.cpp` | Which key and gamepad button stands for each N64 button, how strong the rumble is and what the right stick does, for each player |
| `race_choices.cpp` | The next race and who rides in it |
| **Other folders** | |
| `src/core/`, `src/debug/` | Parts for the whole game: lists, JSON, texts; log, crash handler, watchdog |
| `src/assets/` | Models, textures, animations, tracks, the world, sounds and songs from the ROM. `asset_names.inc` names them all. Also reads the `.glb` models of mods, and finds the places on bikes and riders where things can hang (`model_places.hpp`) |
| `src/audio/` | Mixes sounds and music for any speakers (see `docs/sound.md`) |
| `src/game/` | The race itself: physics, riders, traffic, rules (see `docs/physics.md`). Draws nothing and knows no device |
| `src/big_game/` | The Big Game's rules, settings and saved games |
| `src/race_sound/` | What is heard of a race, and when (see `docs/sound.md`) |
| `src/animation/` | Which pose riders, weapons and wheels have, and what the files of the Animation Maker make of them |
| `src/movements/` | What the Animation Maker does with its files: keys, undo, and saving into a mod |
| `src/animation_maker/` | The Animation Maker: its window, handles, panel and timeline |
| `src/race_screen/` | A race in its windows: the players' controls, the steps, what is written over the picture, the pause menu, the debug panel (F3) and the Object Editor |
| `src/race_view/` | What the pictures of a race show: cameras, riders and traffic, daylight, weather, lamps, particles |
| `src/net/` | Races over the network: host, clients, prediction (see `docs/online.md`) |
| `src/mods/` | Mods and their Lua scripts (see `docs/modding.md`) |
| `src/render/` | Draws them with Vulkan, in as many windows and views as wanted |
| `src/viewer/` | The viewer, only in builds with developer tools |
| `mods/` | The base game's own mod, with the HUD, the menus and the Big Game's settings, and three examples |
| `lang/` | Every word the player sees, one file per language |
| `art/` | The launcher's own pictures (see `art/README.txt`) |
| `icon/` | The program's icon. After changing `icon.png`, run `python icon/make_icon.py` |
| `tests/launcher_test.cpp` | Sends it input without a window, saves pictures |
| `tests/race_screen/ride_test.cpp` | Rides races with made-up input, alone and with up to four players |
| `tests/viewer/viewer_test.cpp` | Uses the whole viewer like a player; opens real windows |

## The viewer

Builds with developer tools have a row Viewer in the launcher; `OpenRoad64 --viewer` goes straight
there. MODELS shows every model, texture, sprite and animation, and changes or confirms its name.
People can play their animations there, and sit on any bike. WORLD flies
through the island and the arenas. The keys are at the bottom of the window, for whatever was used
last: mouse, keyboard or gamepad.

A new name is written into `src/assets/asset_names.inc` and everywhere in `src/` and `tests/` where
the old one was used, and the game has it after the next build. That works in the source folder that
the program was built from (`-DOR64_SOURCE_FOLDER=<folder>` names another). If the folder is gone,
new names are kept in `asset_names.txt` beside the program.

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

It needs an application of our own at discord.com/developers. Its name is what Discord shows as the game, and its icon the
picture. Its Application ID goes into `DISCORD_APP_ID` in `src/discord/discord.hpp`; it is no secret. While that is empty,
nothing is shown and the switch can't be used.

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
    build/launcher_test <your ROM> <empty folder>

## Progress bar

`docs/progress.json` lists the parts of each step. Set one to `true` once it is finished and tested, and run
`python tools/progress.py` before pushing; it draws `docs/progress.svg` anew.

## Licence

The code of Open Road 64 has the MIT licence, see `LICENSE`. What others made is in `third_party` with its own licences.
Road Rash is a trademark of Electronic Arts. This project is made by fans, and nobody has licensed or endorsed it.
