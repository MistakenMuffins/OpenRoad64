// Turning round on the road, in several goes if it is narrow.
#pragma once

#include "game/cars/car_road.hpp"

inline bool isTurning(CarMove move) { return move == CarMove::WAITS_TO_TURN || move == CarMove::TURNS_FORWARD || move == CarMove::TURNS_BACKWARD; }
// From now on CarWay::is_against is the other way than before.
void beginTurn(CarSelf& self);
// What it does for that now. When it looks the other way, CarWay::move is NONE again.
CarControls turnRound(CarSelf& self);
