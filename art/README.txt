The launcher's pictures. Original work only: no logos or pictures from the game.

launcher_background.png   3840x2160. The sky, sun, ground and road, without the
                          yellow dashes. Cropped at the edges to fit other
                          window shapes.
launcher_rocks_1.png      Stand still on the horizon. Shadows point right; the
launcher_rocks_2.png      launcher flips them for the left side of the sun.
launcher_pole.png         Comes towards you along the right side of the road.

Save over a picture, build (which copies this folder beside the program) and
restart the launcher. To try one without building, put it in build/art.

The yellow dashes are drawn by the launcher. Where everything stands is at the
top of src/launcher/picture_scene.cpp, in the pixels of the 3840x2160 Photoshop file: if
the road, the horizon or a picture's size changes, change the numbers there too.

Without launcher_background.png the launcher draws its own road.
Words are never part of a picture, so they can be translated.

Menu/   The pictures of the main game's menus, for "Graphics: new". Made by MistakenMuffins in the style of the
        original's, not taken from the game. Which picture stands for which of the original's is in new_graphics.json.
        2560x1440 and at most 256 colours each, so that they load quickly; the logo is 1440x500 with all its colours.

hud/    The HUD's pictures for "Graphics: new", made by MistakenMuffins. A file named after one of the original's pictures
        takes its place: turn_left.png is shown instead of base:sprite_turn_left. More about it in docs/modding.md.

Sky/    The sky for "Clouds: New" in the graphics settings. Each picture goes all around the camera: its left and right edges
        meet, its bottom is the horizon and its top is overhead. sky.png is behind; the clouds come one after the other as the
        weather gets cloudier. When, and how fast the wind moves them, is under "sky" in new_graphics.json.
        The width must be a multiple of 16, best 4096x640 or 8192x1280.

fonts/  The letters of the main game's menus, unchanged, both under the SIL Open Font License 1.1, which allows
        shipping them. Each one's copyright and licence are in the folder with its name: keep them beside it.
          OSP-DIN.ttf                    Copyright (C) 2011 OSP, http://ospublish.constantvzw.org
          DINishCondensed-SemiBold.ttf   Copyright 2021 The DINish Project Authors, https://github.com/playbeing/dinish
