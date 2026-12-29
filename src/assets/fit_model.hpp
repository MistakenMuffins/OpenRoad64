// A mod's model in the place of one of the game's: the game moves it and puts it into the world as if it were the original.
#pragma once

#include <span>
#include <string_view>

#include "glb.hpp"
#include "model.hpp"

// Gives it the bones of the original, for people and weapons. Whatever is on a bone called `names[i]`, or on one that hangs on that,
// goes to the original's bone i + 1, and all else to `otherwise`. It has to be drawn in the pose that the original has at rest.
void fitToSkeleton(GlbModel& model, const DetailLevel& original, std::span<const std::string_view> names, int otherwise);

// The same for a rider or somebody on foot. Materials called skin_head and skin_torso have the pictures of whoever it is, as the original's do.
void fitPerson(GlbModel& model, const DetailLevel& original);

// The original's models aren't all built around the same point, and some lie sideways. The mod's one looks along x and stands on
// the ground, with its origin where the original's middle is there. `front`: where the original looks, in degrees from x.
// `is_vehicle`: the middle is that of the whole thing, else that of its foot.
void standLike(Model& model, const Model& original, float front, bool is_vehicle);
