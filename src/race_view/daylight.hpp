// The light at each time of day, from the height of the sun alone: World::sky has that, so everybody sees the same.
#pragma once

#include "render/scene.hpp"

// `sun_height`: in degrees above the horizon. By day it is the original's light, then come a red evening, and a blue night
// with a moon and stars.
// It goes all the way round in a day. `rises`: it is before noon.
Sunlight sunlightAt(float sun_height, bool rises = false);
