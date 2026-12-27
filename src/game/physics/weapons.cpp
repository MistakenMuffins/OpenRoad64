#include "game/physics/weapons.hpp"

#include <algorithm>

#include "game/physics/body.hpp"
#include "game/physics/collide.hpp"
#include "game/race/rules.hpp"

namespace {

// Goes on to the next weapon he has, unless he has the one that is selected.
void skipMissing(Rider& rider) {
    Weapon& selected = rider.body.attack.selected;
    while (static_cast<int>(selected) < WEAPON_COUNT && rider.machine.weapon_count[selected] == 0) {
        selected = static_cast<Weapon>(static_cast<int>(selected) + 1);
    }
    if (static_cast<int>(selected) >= WEAPON_COUNT) {
        selected = Weapon::HANDS;
    }
}

}  // namespace

bool RR_riderAddWeapon(Rider& rider, Weapon weapon) {
    std::uint8_t& count = rider.machine.weapon_count[weapon];
    if (count >= WEAPON_MAX_CARRIED) {
        return false;
    }
    count++;
    rider.body.attack.selected = weapon;
    return true;
}

void removeWeapon(Rider& rider, Weapon weapon) {
    std::uint8_t& count = rider.machine.weapon_count[weapon];
    if (count > 0) {  // only a mod can take the last one away in the middle of a blow
        count--;
    }
    skipMissing(rider);
}

void selectNextWeapon(Ride& ride, Rider& rider) {
    Weapon& selected = rider.body.attack.selected;
    selected = static_cast<Weapon>(static_cast<int>(selected) + 1);
    skipMissing(rider);
    ride.send({.kind = RideEventKind::WEAPON_SELECTED, .rider = rider.body.racer, .place = rider.body.body.pos, .weapon = selected});
}

void giveFirstWeapon(const Ride& ride, Rider& rider) {
    const Weapon by_mode = modeRules(ride.world).first_weapon;
    const Weapon weapon = rider.first_weapon != Weapon::NONE ? rider.first_weapon
                          : by_mode != Weapon::NONE        ? by_mode
                                                           : ride.level().first_weapon[rider.body.seat];
    EnumArray<std::uint8_t, Weapon, WEAPON_COUNT>& count = rider.machine.weapon_count;
    count[weapon] = 1;
    for (std::size_t i = 0; i < WEAPON_COUNT; i++) {
        count.values[i] = std::max(count.values[i], rider.first_weapons.values[i]);
    }
    rider.body.attack.selected = weapon;
}

Weapon weaponOf(PickupKind kind) {
    constexpr int BEFORE_WEAPONS = 2;  // the kinds from SPIKED_CLUB on have the weapons' order
    return kind < PickupKind::SPIKED_CLUB ? Weapon::NONE : static_cast<Weapon>(static_cast<int>(kind) - BEFORE_WEAPONS);
}

bool RR_riderTakePickup(Ride& ride, Rider& rider, PickupKind kind) {
    constexpr float POWER_UP_TIME = 25;  // seconds
    constexpr float REPAIR = 38;
    RiderAttack& attack = rider.body.attack;
    Bike& bike = rider.machine;
    switch (kind) {
        case PickupKind::DOUBLE_DAMAGE:
        case PickupKind::QUAD_DAMAGE:
            attack.power_up = kind == PickupKind::QUAD_DAMAGE ? PowerUp::QUAD_DAMAGE : PowerUp::DOUBLE_DAMAGE;
            attack.power_up_time = POWER_UP_TIME;
            break;
        case PickupKind::REPAIR: bike.health = std::min(bike.health + REPAIR, bike.max_health); break;
        default:
            if (weaponOf(kind) == Weapon::NONE) {
                return false;  // from a mod
            }
            if (!RR_riderAddWeapon(rider, weaponOf(kind))) {
                return false;
            }
    }
    ride.send({.kind = RideEventKind::PICKED_UP, .rider = rider.body.racer, .place = rider.body.body.pos, .weapon = weaponOf(kind), .pickup = kind});
    return true;
}

// A pickup is a cylinder that stands around its place.
bool RR_riderTouchPickup(Ride& ride, Rider& rider, PickupPlace& pickup) {
    constexpr float RADIUS = 400 * 0.005f;
    constexpr float HEIGHT = 1200 * 0.01f;
    constexpr float BELOW = 4;  // it begins
    constexpr float NEVER = 2;  // later than this step
    Body& body = rider.body.body;
    const Vec2f middle = RR_vec3ToVec2(pickup.position);
    if (RADIUS + body.params.max_radius + RR_vec2Length(RR_vec3ToVec2(body.step)) < RR_vec2Distance(RR_vec3ToVec2(body.pos), middle)) {
        return false;
    }
    if (!body.spheres_ready) {
        RR_bodySpheresUpdate(body);
    }
    const float bottom = pickup.position.z - BELOW;
    pickup.position.z = bottom + BELOW;  // the original moves it down for the test and up again, which rounds it
    const auto is_beside = [&](float z) { return bottom <= z && z <= bottom + HEIGHT; };
    for (int i = 0; i < body.params.sphere_count; i++) {
        const Vec3f& now = body.spheres_now[i];
        const Vec3f& next = body.spheres_next[i];
        const float radius = body.params.spheres[i].radius;
        float time = 0;
        if (!is_beside(now.z) || !(RR_vec2Distance(RR_vec3ToVec2(now), middle) < radius + RADIUS)) {
            time = RR_circlePointSweepTime(RR_vec3ToVec2(now), RR_vec3ToVec2(next), radius, middle, RADIUS);
            if (!is_beside(now.z + time * (next.z - now.z))) {
                time = NEVER;
            }
        }
        if (0 <= time && time < 1) {
            return RR_riderTakePickup(ride, rider, pickup.kind);
        }
    }
    return false;
}
