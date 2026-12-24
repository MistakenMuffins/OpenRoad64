#include "game/stand_in_ride.hpp"

#include <algorithm>
#include <cmath>

namespace {

constexpr float BRAKE_POWER = 25;
constexpr float COAST_LOSS = 6;
constexpr float SIDE_SPEED = 7;
constexpr float SIDE_CHANGE = 40;
constexpr float SLIDE_SPEED = 10;  // below this a bike can't move sideways as fast
constexpr float REACH_ACROSS = 2.2f;
constexpr float REACH_ALONG = 2.0f;
constexpr std::uint8_t ATTACK_WAIT_STEPS = 30;
constexpr std::uint8_t STUN_STEPS = 20;
constexpr float HIT_PUSH = 5;
constexpr float HIT_SPEED_KEPT = 0.9f;
constexpr float HIT_DAMAGE = 5;
constexpr std::uint32_t HIT_SCORE = 10;

float approach(float value, float target, float most) {
    return value < target ? std::min(value + most, target) : std::max(value - most, target);
}

bool isAhead(const Rider& a, const Rider& b) {
    if ((a.finish_step != 0) != (b.finish_step != 0)) {
        return a.finish_step != 0;
    }
    if (a.finish_step != b.finish_step) {
        return a.finish_step < b.finish_step;
    }
    return a.motion.position.y > b.motion.position.y;
}

// By slot at first, so the order never depends on what happened before.
std::vector<std::pair<std::uint32_t, Rider*>> ridersBySlot(World& world) {
    std::vector<std::pair<std::uint32_t, Rider*>> riders;
    for (auto [id, rider] : world.riders) {
        riders.emplace_back(id.index, &rider);
    }
    return riders;
}

void settleContact(World& world) {
    auto riders = ridersBySlot(world);
    std::stable_sort(riders.begin(), riders.end(), [](const auto& a, const auto& b) {
        return a.second->motion.position.y > b.second->motion.position.y;
    });
    std::vector<float> pushes(riders.size(), 0.0f);
    for (std::size_t i = 0; i < riders.size(); i++) {
        const auto& [front_slot, front] = riders[i];
        for (std::size_t j = i + 1; j < riders.size(); j++) {
            const auto& [back_slot, back] = riders[j];
            if (front->motion.position.y - back->motion.position.y >= BIKE_LENGTH) {
                break;
            }
            pushes[i] += contactPush(front->motion, back->motion, front_slot < back_slot);
            pushes[j] += contactPush(back->motion, front->motion, back_slot < front_slot);
        }
    }
    for (std::size_t i = 0; i < riders.size(); i++) {
        applyPush(riders[i].second->motion, pushes[i]);
    }
}

void updatePlaces(World& world) {
    auto riders = ridersBySlot(world);
    std::stable_sort(riders.begin(), riders.end(),
                     [](const auto& a, const auto& b) { return isAhead(*a.second, *b.second); });
    for (std::size_t i = 0; i < riders.size(); i++) {
        riders[i].second->place = static_cast<std::uint32_t>(i + 1);
    }
}

}  // namespace

bool stepMotion(const World& world, const Rider& rider, RiderMotion& motion, const RiderInput& input) {
    const BikeKind* found_bike = world.content.bikes.find(rider.bike);
    const TrackKind* track = world.content.tracks.find(world.track);
    const BikeKind bike = found_bike != nullptr ? *found_bike : BikeKind{};
    const float steer = motion.stun > 0 ? 0.0f : std::clamp(input.steer / 127.0f, -1.0f, 1.0f);
    float drive = std::clamp(input.drive / 127.0f, -1.0f, 1.0f);
    if (track != nullptr && motion.position.y >= track->length) {
        drive = -1;  // over the line everyone pulls up
    }

    if (drive > 0) {
        motion.speed = approach(motion.speed, bike.top_speed * drive, bike.acceleration * STEP_SECONDS);
    } else {
        motion.speed = std::max(0.0f, motion.speed - (COAST_LOSS - BRAKE_POWER * drive) * STEP_SECONDS);
    }
    const float slide = std::min(1.0f, motion.speed / SLIDE_SPEED);
    motion.side_speed = approach(motion.side_speed, steer * SIDE_SPEED * slide, SIDE_CHANGE * STEP_SECONDS);
    motion.position.y += motion.speed * STEP_SECONDS;
    applyPush(motion, motion.side_speed * STEP_SECONDS);

    const bool attacks = input.attack && motion.attack_wait == 0 && motion.stun == 0;
    if (attacks) {
        startAttack(motion);
    } else if (motion.attack_wait > 0) {
        motion.attack_wait--;
    }
    if (motion.stun > 0) {
        motion.stun--;
    }
    return attacks;
}

float contactPush(const RiderMotion& bike, const RiderMotion& other, bool bike_is_first) {
    const float across = bike.position.x - other.position.x;
    if (std::abs(bike.position.y - other.position.y) >= BIKE_LENGTH || std::abs(across) >= BIKE_WIDTH) {
        return 0;
    }
    const float side = across != 0 ? std::copysign(1.0f, across) : (bike_is_first ? 1.0f : -1.0f);
    return side * (BIKE_WIDTH - std::abs(across)) * 0.5f;
}

void applyPush(RiderMotion& motion, float push) {
    motion.position.x = std::clamp(motion.position.x + push, -ROAD_HALF_WIDTH, ROAD_HALF_WIDTH);
}

std::vector<RiderId> stepRiders(World& world, std::span<const RiderInput> inputs) {
    std::vector<RiderId> attackers;
    const TrackKind* track = world.content.tracks.find(world.track);
    world.step++;
    for (auto [id, rider] : world.riders) {
        const RiderInput input = id.index < inputs.size() ? inputs[id.index] : RiderInput{};
        if (stepMotion(world, rider, rider.motion, input)) {
            attackers.push_back(id);
        }
        if (track != nullptr && rider.finish_step == 0 && rider.motion.position.y >= track->length) {
            rider.finish_step = world.step;
        }
    }
    settleContact(world);
    updatePlaces(world);
    return attackers;
}

RiderMotion moveAhead(RiderMotion motion, float steps) {
    motion.position.y += motion.speed * steps * STEP_SECONDS;
    return motion;
}

bool canReach(const RiderMotion& attacker, const RiderMotion& target, float slack) {
    return std::abs(attacker.position.x - target.position.x) <= REACH_ACROSS + slack &&
           std::abs(attacker.position.y - target.position.y) <= REACH_ALONG + slack;
}

void startAttack(RiderMotion& motion) {
    motion.attack_wait = ATTACK_WAIT_STEPS;
}

void landAttack(World& world, RiderId attacker_id, RiderId victim_id) {
    Rider* attacker = world.riders.find(attacker_id);
    Rider* victim = world.riders.find(victim_id);
    if (attacker == nullptr || victim == nullptr) {
        return;
    }
    const float side = victim->motion.position.x >= attacker->motion.position.x ? 1.0f : -1.0f;
    victim->motion.side_speed = side * HIT_PUSH * (0.8f + RR_randF(world.random, 0.4f));
    victim->motion.speed *= HIT_SPEED_KEPT;
    victim->motion.stun = STUN_STEPS;
    addDamage(*victim, HIT_DAMAGE);
    attacker->score += HIT_SCORE;
}

RiderInput computerInput(World& world, RiderId id) {
    constexpr std::uint32_t LANE_STEPS = 100;  // how long one keeps to a part of the road
    RiderInput input;
    const Rider* rider = world.riders.find(id);
    if (rider == nullptr) {
        return input;
    }
    Random lane_random{((world.step + id.index * 37) / LANE_STEPS + 1) * 2654435761u ^ (id.index + 1) * 40503u};
    RR_randNext(lane_random);
    const float lane = (RR_rand01(lane_random) * 2 - 1) * (ROAD_HALF_WIDTH - 1);
    input.steer = static_cast<std::int8_t>(std::clamp((lane - rider->motion.position.x) * 60, -127.0f, 127.0f));
    // Slightly different speeds keep them from riding as one.
    input.drive = static_cast<std::int8_t>(110 + id.index % 12);

    if (rider->motion.attack_wait == 0 && RR_rand01(world.random) < 0.03f) {
        for (auto [other_id, other] : world.riders) {
            if (!(other_id == id) && canReach(rider->motion, other.motion, 0)) {
                input.attack = true;
                input.target = other_id;
                break;
            }
        }
    }
    return input;
}

void placeLateRider(World& world, RiderId id) {
    Rider* late = world.riders.find(id);
    if (late == nullptr) {
        return;
    }
    const Rider* last = nullptr;
    for (auto [other_id, other] : world.riders) {
        const bool is_racing = !(other_id == id) && other.finish_step == 0;
        if (is_racing && (last == nullptr || other.motion.position.y < last->motion.position.y)) {
            last = &other;
        }
    }
    if (last != nullptr) {
        late->motion.position.y = last->motion.position.y;
    }
}
