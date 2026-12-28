// Turning round on the road, with a bike that needs 16 metres for it and can't go back.
#pragma once

#include <optional>

#include "game/riders/way_drive.hpp"

// While they look the other way than they want to ride: slowly along the edge of the road until there is room and nobody comes, and
// then round. Nothing once they look the right way.
std::optional<RideControls> turnTo(CpuRider& self, bool is_backward);
