// The engines of the other riders. The original has none: there only a player's own bike is heard. They are softer than one's own, but
// for a moment when somebody comes past much faster or slower.
#include <algorithm>
#include <cmath>
#include <vector>

#include "game/core/numbers.hpp"
#include "race_sound/sfx_tools.hpp"

namespace {

constexpr std::size_t MOST_HEARD = 4;  // the nearest
constexpr float RANGE = 80;  // metres
constexpr float OWN_VOLUME = 140.8f;  // as a player's bike has
constexpr float SOFTER = 0.55f;  // of that, for who rides along
constexpr float LOUDEST = 1.1f;  // and for who comes past
constexpr float PASSING_RANGE = 30;  // metres: there it gets louder
constexpr float PASSING_SPEED = 12;  // metres a second between the two, for all of it

struct Near {
    const Rider* rider;
    const Rider* listener;
    float distance;
};

float semitonesOf(float leaving) {
    constexpr float SPEED_OF_SOUND = 338;  // the original's
    constexpr float FASTEST = 150;
    return -12 * std::log2(1 + RR_clampF(leaving, -FASTEST, FASTEST) / SPEED_OF_SOUND);
}

// Once for each time that somebody comes past: the wind of it.
void whoosh(RaceSfx& sfx, OtherEngine& engine, const Near& near, float speed, float leaving) {
    constexpr float NEAR = 9, FAR = 30;
    constexpr float LEAST_SPEED = 10, FULL_SPEED = 30;
    constexpr float QUIET = 50, LOUD = 100;
    constexpr float HIGHER = 4;  // semitones than for a car
    if (near.distance > FAR) {
        engine.has_passed = false;
    } else if (!engine.has_passed && near.distance < NEAR && speed > LEAST_SPEED && leaving < 0) {
        engine.has_passed = true;
        const float part = RR_clampF((speed - LEAST_SPEED) / (FULL_SPEED - LEAST_SPEED), 0, 1);
        play(sfx, {{(sfx.frame & 1) != 0 ? SOUND_CAR_PASS_2 : SOUND_CAR_PASS_1}, QUIET + (LOUD - QUIET) * part, IMPORTANCE_OTHERS, near.rider->machine.racer, 0, HIGHER});
    }
}

}  // namespace

void sfxOtherEngines(RaceSfx& sfx) {
    constexpr float KEEPS = 3;  // metres that another has to be nearer to take somebody's place
    constexpr float FADE_SECONDS = 0.3f;
    std::vector<Near> all;
    for (const auto [id, rider] : sfx.world->riders) {
        const Bike& bike = rider.machine;
        const Rider* const listener = listenerNear(sfx, bike.body.pos);
        if (listener == nullptr || sfx.isListener(id) || !rider.is_active || rider.seat.vehicle || rider.seat.object || bike.tumbling || !bike.rider_on) {
            continue;
        }
        if (const float distance = RR_vec3Distance(bike.body.pos, listener->machine.body.pos); distance < RANGE) {
            all.push_back({&rider, listener, distance});
        }
    }
    const auto keyOf = [](const Near& near) { return RaceSfx::keyOf(near.rider->machine.racer); };
    std::ranges::stable_sort(all, {}, [&](const Near& near) { return near.distance - (sfx.other_engines.contains(keyOf(near)) && sfx.other_engines[keyOf(near)].level > 0 ? KEEPS : 0); });
    std::erase_if(sfx.other_engines, [&](const auto& entry) { return std::ranges::find(all, entry.first, keyOf) == all.end(); });

    const float fade = sfx.world->rules.stepSeconds() / FADE_SECONDS;
    for (std::size_t i = 0; i < all.size(); i++) {
        const Near& near = all[i];
        const Bike &bike = near.rider->machine, &own = near.listener->machine;
        OtherEngine& engine = sfx.other_engines[keyOf(near)];
        engine.level = RR_clampF(engine.level + (i < MOST_HEARD ? fade : -fade), 0, 1);
        const Vec3f way = RR_vec3Sub(bike.body.pos, own.body.pos), moves = RR_vec3Sub(bike.body.vel, own.body.vel);
        const float speed = RR_vec3Length(moves);
        const float leaving = near.distance > 0 ? RR_vec3Dot(way, moves) / near.distance : 0;
        whoosh(sfx, engine, near, speed, leaving);
        if (engine.level > 0) {
            const float passing = RR_clampF(1 - near.distance / PASSING_RANGE, 0, 1) * RR_clampF(speed / PASSING_SPEED, 0, 1);
            const float volume = OWN_VOLUME * (SOFTER + (LOUDEST - SOFTER) * passing) * (1 - near.distance / RANGE) * engine.level;
            keepEngine(sfx, *near.rider, volume, IMPORTANCE_OTHERS, semitonesOf(leaving));
        }
    }
}
