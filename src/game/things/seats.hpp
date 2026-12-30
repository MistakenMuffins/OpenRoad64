// Riders who sit in vehicles or objects. Only mods put somebody there. A vehicle drives by what its driver holds, inside the race's
// step, so online the PC of that player shows it at once, as with the bike. An object goes where its mod moves it, like any other.
//
// Meanwhile their bike isn't in the world: nobody sees it or runs into it, and it keeps its health and weapons. Its place and that of
// the rider's body are the thing's, so all that asks where somebody is goes on: the distance, the places, the finish, zones, who is
// near. Nobody can hit the rider in there, nor are they put back on the road, wherever they go. Then they sit on the bike again.
#pragma once

#include <optional>

#include "game/physics/ride.hpp"

inline bool isSeated(const Rider& rider) { return rider.seat.vehicle || rider.seat.object; }
// Whether they and the bike are in the world by themselves.
inline bool isOutside(const Rider& rider) { return rider.is_active && !isSeated(rider); }
constexpr float FASTEST_JOIN = 100;  // metres a second, for whoever is put on the road by a mod
// Nobody, if nobody drives it. Not who gets out in the next step.
RiderId driverOf(const World& world, VehicleId id);
// How long, wide and high what they sit in is, in metres. Nothing if its size isn't known.
Vec3f seatSize(const World& world, const Seat& seat);

// --- Between two steps ---

// Whether that is possible: not for whoever is out of the race or has no bike left. The first one in a vehicle drives it and takes it
// over from the traffic. Without orders it stands when they are gone. Who sat in another thing changes over.
bool sitIn(World& world, Rider& rider, const Seat& seat);
// Who sat there before their first step was set up for it on a bike.
void keepSeat(const World& world, Rider& rider, const Seat& seat);
// Beside the thing, on the side where the middle of the road is, as fast as it is.
JoinPlace usualWayOut(const World& world, const Rider& rider);
// In the next step.
void getOut(Rider& rider, const JoinPlace& way_out);
// Their own body comes off the bike as an object, in which they sit then: it goes where a mod moves it, looks as they do and is gone
// once they are on the bike again. The bike becomes one too, loose, and rolls on. The kinds are those of their models, in
// WorldMap::object_kinds. Nothing if they sit in something already or can't.
struct OffBike {
    ObjectId body, bike;
};
std::optional<OffBike> leaveBike(World& world, Rider& rider, int body_kind, int bike_kind);
// Its model's ID, "base:model_bike_dumoto_500". Nothing if the bike's own is an odd one.
std::optional<TextId> modelOfBike(const TextId& bike);
bool isOffBike(const World& world, RiderId id);
// After somebody has moved the thing.
void goAlong(const World& world, Rider& rider);

// --- In each step ---

// At its beginning: who gets out now, by their own wish, as they fell or are to be put back, or because the thing is gone.
void leaveSeats(Ride& ride);
// Instead of driveRider().
void driveFromSeat(Ride& ride, Rider& rider, const RiderInput& input);
// After everything has moved.
void goAlongAll(Ride& ride);

// Whether another PC may send this.
bool isWhole(const Seat& seat);
