// Where the joints of the game's people are. Their models don't say so: every bone's origin is the middle of the body, and the
// animations shift each bone so that it stays at its joint. So that is where they are read from.
#pragma once

#include <array>
#include <optional>
#include <string_view>

#include "animation.hpp"
#include "core/text_id.hpp"

// Who moves. Each has its own joints.
enum class FigureKind : std::uint8_t { SPORT, CRUISER, FOOT };
constexpr int FIGURE_KIND_COUNT = 3;

// In metres in the model at rest, in the order of RIDER_BONE_NAMES. A bone turns around its own. The two sides are the same.
using Joints = std::array<Vec3f, RIDER_BONE_COUNT>;

// The bone that each hangs on, numbered in the same way. The first has none.
constexpr std::array<int, RIDER_BONE_COUNT> RIDER_PARENTS = {-1, 0, 1, 0, 3, 0, 5, 0, 7, 0, 9};
// The bone on the other side of the body.
constexpr std::array<int, RIDER_BONE_COUNT> OTHER_SIDE = {0, 3, 4, 1, 2, 5, 6, 9, 10, 7, 8};

// Whose animation of the game that is. Nothing if it is none of a rider or of people.
std::optional<FigureKind> figureOf(const TextId& animation);

Joints findJoints(FigureKind kind, const Model& body, const ContentList<Animation>& animations);
