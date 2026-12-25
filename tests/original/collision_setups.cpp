#include "collision_setups.hpp"

#include <array>
#include <cmath>

#include "original_constants.hpp"

namespace {

float around(Random& random, float most) { return RR_randF(random, 2 * most) - most; }
Vec3f around(Random& random, const Vec3f& place, float most) {
    return {place.x + around(random, most), place.y + around(random, most), place.z + around(random, most * 0.5f)};
}
bool chance(Random& random, int percent) { return RR_randI(random, 100) < percent; }

// One of the race, or nobody.
RiderId anybody(Call& call, Random& random) {
    const RiderId id = {static_cast<std::uint32_t>(RR_randI(random, static_cast<int>(call.world().riders.size()))), 1};
    return chance(random, 40) || !call.world().riders.find(id)->is_active ? RiderId() : id;
}

}  // namespace

void moveBody(Body& body, const Vec3f& way) {
    body.pos = RR_vec3Add(body.pos, way);
    body.pos_next = RR_vec3Add(body.pos_next, way);
    body.spheres_ready = false;
}

void moveBike(Bike& bike, const Vec3f& way) {
    moveBody(bike.body, way);
    for (BikeWheel& wheel : bike.wheel) {
        wheel.pos = RR_vec3Add(wheel.pos, way);
        wheel.pos_next = RR_vec3Add(wheel.pos_next, way);
    }
    bike.front_pos = RR_vec3Add(bike.front_pos, way);
    bike.rear_pos = RR_vec3Add(bike.rear_pos, way);
}

void throwBody(Random& random, Body& body, const Vec3f& place, float most) {
    moveBody(body, RR_vec3Sub(around(random, place, most), body.pos));
    const Vec3f more = {around(random, 1.5f), around(random, 1.5f), around(random, 0.5f)};  // in this step
    body.pos_next = RR_vec3Add(body.pos_next, more);
    body.step = RR_vec3Sub(body.pos_next, body.pos);
    vary(random, body.vel, 20);
    vary(random, body.vel_next, 20);
    vary(random, body.ang_vel_next, 4);
    body.speed = RR_vec3Length(body.vel);
}

void throwBike(Random& random, Bike& bike, const Vec3f& place, float most) {
    const Vec3f before = bike.body.pos;
    const Vec3f before_next = bike.body.pos_next;
    throwBody(random, bike.body, place, most);
    const Vec3f way = RR_vec3Sub(bike.body.pos, before);
    const Vec3f way_next = RR_vec3Sub(bike.body.pos_next, before_next);
    for (BikeWheel& wheel : bike.wheel) {
        wheel.pos = RR_vec3Add(wheel.pos, way);
        wheel.pos_next = RR_vec3Add(wheel.pos_next, way_next);
    }
    bike.front_pos = RR_vec3Add(bike.front_pos, way_next);
    bike.rear_pos = RR_vec3Add(bike.rear_pos, way_next);
    bike.tumbling = chance(random, 30);
    bike.hop_step = chance(random, 25) ? RR_randI(random, 4) : 0;
    if (chance(random, 50)) {
        constexpr std::array STATES = {BikeState::RIDING, BikeState::AIRBORNE, BikeState::WHEELIE, BikeState::DOWN_BODY};
        bike.state = STATES[RR_randI(random, 4)];
    }
    bike.wheelie_timer = chance(random, 20) ? 0.5f : 0;
}

void varyRider(Call& call, Random& random, Rider& rider) {
    if (chance(random, 40)) {
        rider.body.health = RR_randF(random, 100);
    }
    rider.body.on_bike = chance(random, 75);
    for (Blame* blame : {&rider.machine.blame, &rider.body.blame}) {
        blame->racer = anybody(call, random);
        blame->last_hitter = anybody(call, random);
        // Without somebody the original would write a racer event to address 0 (RR_racerRamRider).
        blame->time = blame->last_hitter && chance(random, 50) ? RR_randF(random, 2) : 0;
        blame->chain = RR_randI(random, 4);
    }
    rider.order = RR_randI(random, 14);
    rider.control = chance(random, 50) ? RiderControl::PLAYER : RiderControl::COMPUTER;
    // The original only looks whether both are players if it knows of two.
    u32 players = 0;
    for (auto [id, other] : call.world().riders) {
        players += other.is_active && other.control == RiderControl::PLAYER ? 1 : 0;
    }
    call.memory().console().cpu.write32(call.memory().global("g_player_count"), players);
}

Vec3f placeAtSomething(Call& call, Random& random) {
    const WorldMap& map = call.memory().map();
    Vec3f found = call.world().riders.find({0, 1})->machine.body.pos;
    int seen = 0;
    const auto consider = [&](const Vec3f& place, float height) {
        // Each is as likely as the others.
        if (RR_randI(random, ++seen) == 0) {
            found = {place.x, place.y, place.z + RR_randF(random, 1.3f * std::fmin(height, 3.0f))};
        }
    };
    if (chance(random, 15) && !call.world().placed_objects.empty()) {
        for (const PlacedObject& object : call.world().placed_objects) {
            consider(object.position, 1);
        }
        return found;
    }
    // One cell, and one sort of thing in it: there are far more sheets and trees than anything else.
    const WorldCell* cell = nullptr;
    int cells = 0;
    for (const WorldCell& other : map.cells) {
        if (other.exists && !other.walls.empty() && RR_randI(random, ++cells) == 0) {
            cell = &other;
        }
    }
    if (cell == nullptr) {
        return found;
    }
    const int sort = RR_randI(random, 5);
    for (const Wall& wall : cell->walls) {
        if (static_cast<int>(wall.kind) == sort) {
            const float along = RR_randF(random, 1);
            const Vec3f place = RR_vec3Lerp(wall.a, wall.b, along);
            consider(wall.kind == WallKind::TRIANGLE ? RR_vec3Lerp(place, wall.c, RR_randF(random, 1)) : place, wall.height);
        }
    }
    for (const SceneryItem& item : cell->scenery) {
        if (sort >= 3 && map.object_kinds[item.kind].is_box == (sort == 3)) {
            consider(item.position, 1.5f);
        }
    }
    return found;
}

void skipLaterThings(Call& call) {
    constexpr float MOVING_REACH = 24;  // the moving grid's square and those around it
    constexpr float PICKUP_REACH = 8;
    Cpu& cpu = call.memory().console().cpu;
    const auto isNearSomebody = [&](const Vec3f& place, float reach) {
        for (auto [id, rider] : call.world().riders) {
            for (const Body* body : {&rider.machine.body, &rider.body.body}) {
                const Vec3f& next = body->pos_next;
                if (rider.is_active && std::fabs(next.x - place.x) < reach && std::fabs(next.y - place.y) < reach) {
                    return true;
                }
            }
        }
        return false;
    };
    const auto read = [&](u32 address) { return Vec3f{cpu.readFloat(address), cpu.readFloat(address + 4), cpu.readFloat(address + 8)}; };
    const auto forEach = [&](const char* list, auto function) {
        for (u32 inst = cpu.read32(call.memory().global(list)); inst != 0; inst = cpu.read32(inst + at::Inst::next.offset)) {
            function(inst, cpu.read32(inst + at::Inst::owner.offset));
        }
    };
    for (auto [id, rider] : call.world().riders) {
        const u32 body = cpu.read32(call.memory().racerAddress(static_cast<int>(id.index)) + at::Racer::rider.offset);
        if (rider.is_active && cpu.read16(body + at::Rider::blow_live.offset) != 0 && cpu.read16(body + at::Rider::has_hit.offset) == 0) {
            call.skip("somebody strikes");
        }
    }
    forEach("g_prop_insts", [&](u32, u32 prop) {
        if (cpu.read16(prop + at::Prop::can_be_hit.offset) != 0 && isNearSomebody(read(prop + at::Prop::body.offset + at::Body::pos_next.offset), MOVING_REACH)) {
            call.skip("a person on the road");
        }
    });
    forEach("g_traffic_insts", [&](u32, u32 vehicle) {
        if (cpu.read16(vehicle + at::Traffic::is_driving.offset) != 0 && isNearSomebody(read(vehicle + at::Traffic::body.offset + at::Body::pos.offset), MOVING_REACH)) {
            call.skip("a vehicle");
        }
    });
    forEach("g_object_insts", [&](u32 inst, u32 link) {
        if (cpu.read32(inst + at::Inst::type.offset) == original::INST_TYPE_PICKUP && isNearSomebody(read(link + at::Link::pos.offset), PICKUP_REACH)) {
            call.skip("something to pick up");
        }
    });
}
