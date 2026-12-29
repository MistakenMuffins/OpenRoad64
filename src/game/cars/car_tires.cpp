#include "game/cars/car_tires.hpp"

#include <algorithm>
#include <cmath>

#include "game/physics/ground.hpp"
#include "game/traffic/vehicle.hpp"

namespace {

// Metres from its middle down to the ground, by the higher one of its two ends.
float heightOf(const Vehicle& car) {
    const float ground = std::max(car.obj[0].z, car.obj[1].z) / GROUND_UNITS_PER_METRE;
    return car.body.pos.z - ground;
}

}  // namespace

TireSlide tireSlideOf(const Vehicle& car) {
    constexpr float UPRIGHT = 0.7f;           // how far up its own up has to be
    constexpr float JUMPS = 0.5f;             // metres above the ground
    constexpr float LEAST = 2, MOST = 7;      // metres a second to the side
    constexpr float ROLLS = 3;                // slower than this nothing is heard or seen of locked wheels
    const Body& body = car.body;
    if (!car.is_free || car.off_world || body.axes.z.z < UPRIGHT || heightOf(car) > JUMPS) {
        return {};
    }
    const float aside = std::fabs(RR_vec3Dot(body.vel, body.axes.y));
    const float slide = std::clamp((aside - LEAST) / (MOST - LEAST), 0.0f, 1.0f);
    const bool is_locked = car.state.motion.controls.has_handbrake && RR_vec3Length(body.vel) > ROLLS;
    return {slide, is_locked ? 1 : slide};
}

std::array<Vec3f, CAR_WHEELS> tirePlacesOf(const Vehicle& car) {
    constexpr float FROM_SIDE = 0.4f;  // of its width: the tires are a little further in
    const Body& body = car.body;
    std::array<Vec3f, CAR_WHEELS> places;
    for (std::size_t i = 0; i < places.size(); i++) {
        const float along = (i < 2 ? -0.5f : 0.5f) * car.wheelbase;
        const float left = (i % 2 == 0 ? FROM_SIDE : -FROM_SIDE) * car.width;
        places[i] = RR_vec3Add(body.pos, RR_vec3Add(RR_vec3Scale(body.axes.x, along), RR_vec3Scale(body.axes.y, left)));
    }
    return places;
}
