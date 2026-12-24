# Open Road 64: the Road Rash 64 PC port

![Progress](docs/progress.svg)

The launcher is done as a first version, and what reads and draws the game's models, textures and
world; the game itself is not in here yet. It is
meant to come from the matching decomp.

The launcher is the first screen, drawn with SDL. What comes after it draws with Vulkan in windows
of its own, and the launcher comes back when they are closed. So far that is only the viewer; the
game will start from `runGame` in `src/main.cpp`.

No code or art from the recomp or the original game. The background is our own
art, and the lettering is drawn by our own code. Players bring their own ROM; it is checked, never copied.

| File | What |
|---|---|
| `src/main.cpp` | Opens the window, runs the launcher, starts the game |
| `src/launcher.cpp` | The first screen: start, ROM choice, settings, exit |
| `src/settings_menu.cpp` | The settings on their tabs; the game can open the same menu later |
| `src/languages.cpp` | Reads the language files, changes the language |
| `src/crash_message.cpp` | What the player sees after a crash, in their language |
| `src/menu_input.cpp` | Turns keys, gamepad and right click into menu actions |
| `src/menu_style.cpp` | Colours and text the two menus share |
| `src/picture_scene.cpp` | The moving scene behind it, made from the pictures in `art/` |
| `src/road_scene.cpp` | A road drawn by code, used when there is no background picture |
| `src/vector_font.cpp` | Our lettering |
| `src/rom.cpp` | Checks the ROM is USA v1.0, in any of the three byte orders |
| `src/controls.cpp` | Which key and gamepad button stands for each N64 button |
| `src/drawing.cpp` | Loads the ROM and starts Vulkan with the player's settings; chooses which part of the world is drawn |
| `src/settings.cpp` | `settings.txt`, kept beside the program |
| `src/core/`, `src/debug/` | Parts for the whole game: lists, JSON, texts; log, crash handler, watchdog |
| `src/assets/` | Models, textures, tracks and the world from the ROM. `asset_names.inc` names them all |
| `src/render/` | Draws them with Vulkan, in as many windows and views as wanted |
| `src/viewer/` | The viewer, only in builds with developer tools |
| `lang/` | Every word the player sees, one file per language |
| `art/` | The launcher's own pictures (see `art/README.txt`) |
| `icon/` | The program's icon. After changing `icon.png`, run `python icon/make_icon.py` |
| `tests/launcher_test.cpp` | Sends it input without a window, saves pictures |
| `tests/viewer/viewer_test.cpp` | Uses the whole viewer like a player; opens real windows |

## The viewer

Builds with developer tools have a row Viewer in the launcher; `OpenRoad64 --viewer` goes straight
there. MODELS shows every model, texture and sprite, and changes or confirms its name. WORLD flies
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

## When something goes wrong

Beside the program, `logs/` has the last ten logs, and `crashes/` a folder with a report and a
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
