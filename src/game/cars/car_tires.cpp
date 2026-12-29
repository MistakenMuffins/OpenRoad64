#include "game/cars/car_tires.hpp"

#include <algorithm>

#include "game/traffic/vehicle.hpp"

TireSlide tireSlideOf(const Vehicle& car) {
    constexpr float LEAST = 2, MOST = 7;  // metres a second
    if (!car.is_free) {
        return {};
    }
    const CarMotion& motion = car.state.motion;
    const float slide = std::clamp((motion.slide - LEAST) / (MOST - LEAST), 0.0f, 1.0f);
    // The handbrake locks the rear wheels, and those are what slides then.
    return {motion.controls.has_handbrake ? 0 : slide, slide};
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
