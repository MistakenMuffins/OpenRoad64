// Whoever and whatever is in a free car's way: the other vehicles, riders and people, and things that stand on the road.
#pragma once

#include "game/cars/car_road.hpp"

// How it gets past them.
struct CarPassage {
    float shift = 0;  // metres to the right of the line that it wanted
    float speed = 0;  // no faster than this
    bool is_blocked = false;  // there is no room: it has to wait
    bool is_by_fixed = false;  // for something that never goes away
};
CarPassage findPassage(const CarSelf& self, const CarRoad& road, const CarLine& line, float wanted_speed);

// Whether nobody is so near before the car, or behind it, that it can't go so many metres straight on.
bool hasRoom(const CarSelf& self, bool is_backward, float metres);
// Whether somebody is there, or comes there within those seconds. Whom it chases only counts `with_aim`.
bool isAnybodyNear(const CarSelf& self, const Vec2f& place, float height, float metres, float seconds, bool with_aim);
