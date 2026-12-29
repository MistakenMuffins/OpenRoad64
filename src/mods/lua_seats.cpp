#include "mods/lua_seats.hpp"

#include "game/things/motion.hpp"
#include "game/things/seats.hpp"
#include "mods/lua_objects.hpp"
#include "mods/lua_orders.hpp"
#include "mods/lua_things.hpp"
#include "mods/lua_vehicles.hpp"

namespace {

// Whether they sit in it now.
int riderEnter(ScriptState& state, World& world, Rider& rider, const Args& args) {
    constexpr float NEAREST_CAMERA = 1;  // metres
    if (args.count() != 1) {
        args.expectCount(2);
    }
    Seat seat;
    if (const std::uint64_t object = thingFromLua(state.objects, args[0]); object != 0) {
        seat.object = idOf<MovingObject>(object);
    } else if (const Aim aim = aimFromLua(state, args.call(), args[0]); aim.kind == AimKind::VEHICLE) {
        seat.vehicle = aim.vehicle;
    } else {
        fail("{} needs a vehicle or an object, got {}", args.call().text(), describe(args[0]));
    }
    if (args.count() == 2) {
        const Options options(args, 1, {"camera_distance", "camera_height"});
        seat.camera_distance = options.has("camera_distance") ? options.number("camera_distance", NEAREST_CAMERA, FARTHEST_CAMERA) : FITS_SIZE;
        seat.camera_height = options.has("camera_height") ? options.number("camera_height", 0, FARTHEST_CAMERA) : FITS_SIZE;
    }
    return giveBack(args, sitIn(world, rider, seat));
}

// Whether they sat in something.
int riderLeave(World& world, Rider& rider, const Args& args) {
    args.expectAtMost(1);
    if (!isSeated(rider) || rider.seat.leaves) {
        return giveBack(args, false);
    }
    JoinPlace place = usualWayOut(world, rider);
    if (args.count() == 1) {
        const Options options(args, 0, {"x", "y", "z", "heading", "speed"});
        if (options.has("x") || options.has("y") || options.has("z")) {
            place.pos = {readCoordinate(options, "x"), readCoordinate(options, "y"), options.number("z", -HIGHEST_PLACE, HIGHEST_PLACE, place.pos.z)};
        }
        if (options.has("heading")) {
            place.heading = toRadians(options.number("heading", -MOST_DEGREES, MOST_DEGREES));
        }
        place.speed = options.number("speed", 0, FASTEST_JOIN, place.speed);
    }
    getOut(rider, place);
    return giveBack(args, true);
}

// And whether they drive it, and whether it is a vehicle. Nothing from the moment on in which they were told to leave.
int riderSeat(ScriptState& state, const Rider& rider, const Args& args) {
    const World& world = *state.world;
    const bool is_vehicle = world.vehicles.find(rider.seat.vehicle) != nullptr;
    if (rider.seat.leaves || (!is_vehicle && world.objects.find(rider.seat.object) == nullptr)) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, is_vehicle ? vehicleForLua(state, rider.seat.vehicle) : objectForLua(state, rider.seat.object));
    giveBack(args, rider.seat.drives);
    giveBack(args, is_vehicle);
    return 3;
}

int riderControls(const World&, const Rider& rider, const Args& args) {
    return rider.control == RiderControl::PLAYER ? giveBack(args, controlsForLua(sol::state_view(args.lua()), rider.held.steer, rider.held.pitch, rider.held.throttle, rider.buttons_before))
                                                 : giveBack(args, sol::lua_nil);
}

constexpr RiderFunction SEAT_RIDER_FUNCTIONS[] = {
    {"controls", riderControls},
    {"enter", nullptr, nullptr, nullptr, false, riderEnter},
    {"leave", nullptr, riderLeave},
    {"seat", nullptr, nullptr, riderSeat},
};

}  // namespace

std::span<const RiderFunction> seatRiderFunctions() { return SEAT_RIDER_FUNCTIONS; }
