// Which roads a free car takes: where it is on the network, and the way that it chooses at the next junctions.
#pragma once

#include <optional>

#include "game/cars/car_self.hpp"

// Finds the road that it is on or beside now, and which way it goes there. When it comes over a junction this is the next road.
void followRoad(CarSelf& self);
// The same for its aim.
void followAim(CarSelf& self, const Vec2f& aim);

// Chooses the way to that place: the next roads. Whether it has to turn round for it first. It keeps the one that it has for a while,
// and CarWay::has_no_way says whether there is none.
bool chooseWayTo(CarSelf& self, const MapPlace& goal);
// The next roads for one that only drives on: along the race's road, or else any, but always the same ones for the same car.
void chooseAnyWay(CarSelf& self);
// Away from there.
void chooseWayFrom(CarSelf& self, const Vec2f& place);

// Whether the race goes along the road that this curve is of. Never if the track has no path.
bool isRaceRoad(const Ride& ride, const RoadMap& roads, int curve);
// The place on the race's road that is nearest to the car.
MapPlace raceRoadNear(const CarSelf& self);
