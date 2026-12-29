// A player's hands for tests of a free roam, on any road of the world. road_input.hpp follows a track instead.
#pragma once

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/race/road_map.hpp"
#include "game/world.hpp"

// Rides along whatever road is there. At junctions some take the first way, others the last one.
inline RiderInput roamInput(const World& world, const Rider& rider) {
    const RoadMap& roads = *world.content.road_map;
    const Body& body = rider.machine.body;
    const Vec2f front = {body.axes.x.x, body.axes.x.y};
    MapPlace at = roads.nearest(RR_vec3ToVec2(body.pos), front);
    bool is_against = RR_vec2Dot(roads.alongAt(at, false), front) < 0;
    const bool takes_last = rider.name.back() % 2 == 1;
    for (float left = RR_maxF(body.speed * 0.7f, 9); left > 0;) {
        const float length = roads.curve(at.curve).length;
        const float room = (is_against ? at.t : 1 - at.t) * length;
        if (left < room) {
            at.t += (is_against ? -left : left) / length;
            break;
        }
        left -= RR_maxF(room, 0.1f);
        if (const int next = roads.nextCurve(at.curve, is_against); next != NO_CURVE) {
            at = {next, is_against ? 1.0f : 0.0f};
            continue;
        }
        int best = NO_END;
        for (const RoadExit& exit : roads.exits(RoadMap::endAhead(roads.curve(at.curve).road, is_against))) {
            best = !exit.is_sharp && (best == NO_END || takes_last) ? exit.end : best;
        }
        if (best == NO_END) {
            is_against = !is_against;  // back again
            break;
        }
        at = roads.placeAt(best);
        is_against = RoadMap::isAgainst(best);
    }
    const Vec2f along = roads.alongAt(at, is_against);
    const float lane = roads.sidesAt(at, is_against).lane;
    const Vec2f middle = roads.middleAt(at);
    const Vec2f way = {middle.x + along.y * lane - body.pos.x, middle.y - along.x * lane - body.pos.y};
    const float turn = RR_angleDiff(RR_angleWrap(RR_atan2Fast(way.y, way.x)), body.euler.z);
    const float speed = RR_maxF(32 - std::fabs(turn) * 60, 8);
    RiderInput input;
    input.steer = static_cast<std::int8_t>(RR_clampF(-turn * 250, -90, 90));
    input.throttle = body.speed < speed ? 255 : 0;
    input.buttons.set(RideButton::BRAKE, body.speed > speed + 6);
    return input;
}
