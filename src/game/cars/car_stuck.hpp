// A free car that doesn't get on: it goes back a little and tries another way, and in the end it is put back on the road.
#pragma once

#include "game/cars/car_road.hpp"

inline void beginMove(CarWay& way, CarMove move) {
    way.move = move;
    way.move_time = 0;
}
// After each step's controls, however it came to them: notices when it wants to drive and can't. `is_blocked`: others are in its way.
// `is_by_fixed`: by something that never goes away, so that it doesn't wait as long.
// `free_side`: where it would get round them, -1 to the left, 1 to the right; 0 if it doesn't know.
void noticeStuck(CarSelf& self, const CarControls& controls, bool is_blocked, bool is_by_fixed, int free_side);
// Backwards, away from what it is stuck at. CarWay::move is NONE again when that is done.
CarControls backOff(CarSelf& self);
// Puts it into its lane, at the first free place from where it was last on a road. A car that players can see waits longer for that.
// False if there is no such place now.
bool putBack(CarSelf& self);
