#include "game/physics/attack.hpp"

#include <cmath>
#include <utility>

#include "game/core/numbers.hpp"
#include "game/physics/collide.hpp"
#include "game/physics/weapons.hpp"
#include "game/race/grudges.hpp"
#include "game/race/police.hpp"
#include "game/race/rules.hpp"
#include "game/riders/ordered_target.hpp"

namespace {

constexpr float COMBO_WINDOW = 0.2f;
constexpr float BLOW_SPEED = 30;
// Held together: the weapon goes into the front wheel of the other bike.
constexpr RideButtons WHEEL_JAM_BUTTONS = {RideButton::PUNCH, RideButton::BACKHAND};
constexpr RideButtons ATTACK_BUTTONS = {RideButton::PUNCH, RideButton::BACKHAND, RideButton::KICK, RideButton::TAUNT};

bool hasAny(RideButtons buttons, RideButtons wanted) { return (buttons.bits() & wanted.bits()) != 0; }
bool hasAll(RideButtons buttons, RideButtons wanted) { return (buttons.bits() & wanted.bits()) == wanted.bits(); }

const AttackMoveTuning& timingOf(const RideTuning& tuning, const RiderBody& rider) { return tuning.attack_moves[rider.seat][rider.attack.timing]; }

void setMove(RiderAttack& attack, AttackMove move, Weapon weapon, RideButtons button) {
    attack.move = move;
    attack.weapon = weapon;
    attack.button = button;
}

void sendSwing(Ride& ride, const RiderBody& rider) {
    ride.send({.kind = RideEventKind::ATTACK_SWING, .rider = rider.racer, .place = rider.body.pos, .velocity = rider.body.vel,
               .weapon = rider.attack.weapon, .move = rider.attack.move});
}

// --- The move that runs ---

void releaseBlow(RiderAttack& attack) {
    attack.hold_from = 0;
    attack.shows_weapon = true;
    attack.blow_released = true;
}

// The button was let go at once.
void turnIntoTap(const RideTuning& tuning, RiderBody& rider) {
    RiderAttack& attack = rider.attack;
    const AttackMove tap = timingOf(tuning, rider).tap;
    if (tap != AttackMove::NONE) {
        attack.weapon = Weapon::HANDS;
        attack.move = tap;
        attack.timing = tap;
        RR_weaponBodySetup(tuning, rider);
        RR_attackSetDamage(tuning, attack);
        attack.is_placed = false;
    }
    if (!timingOf(tuning, rider).can_hold) {
        attack.blow_released = true;
    }
}

void windUp(Ride& ride, RiderBody& rider, RideButtons held, RideButtons changed) {
    RiderAttack& attack = rider.attack;
    const AttackMoveTuning& move = timingOf(ride.tuning(), rider);
    const RideButtons button = attack.button;
    const bool is_held = hasAny(held, button);
    const bool is_let_go = (changed.bits() & ~held.bits() & button.bits()) != 0;
    if (isBetween(attack.move, AttackMove::NUNCHAKU, AttackMove::CHAIN_BACK)) {
        attack.shows_weapon = true;
    }
    if (attack.timer <= attack.combo_window && is_let_go) {
        turnIntoTap(ride.tuning(), rider);
        if (button.has(RideButton::TAUNT)) {
            attack.shows_weapon = true;
        }
    } else if (move.can_hold && attack.time >= move.windup_end) {
        if (is_held) {
            attack.shows_weapon = true;
            attack.hold_from = move.windup_end;
            attack.time = move.hold_time;  // a chain keeps swinging from there to windup_end
        } else {
            releaseBlow(attack);
            attack.time = move.windup_end;
            sendSwing(ride, rider);
        }
    } else if (attack.hold_from != 0) {
        if (is_held) {
            attack.shows_weapon = true;
            attack.time += ride.length.seconds;
        } else {
            releaseBlow(attack);
            sendSwing(ride, rider);
        }
    } else {
        attack.time += ride.length.seconds;
        if (button.has(RideButton::TAUNT)) {
            attack.shows_weapon = true;
        }
    }
}

void goOnWithMove(Ride& ride, Rider& rider, RideButtons held, RideButtons changed) {
    RiderAttack& attack = rider.body.attack;
    const AttackMoveTuning& move = timingOf(ride.tuning(), rider.body);
    rider.finish_pose = -1;
    attack.timer += ride.length.seconds;
    if (attack.has_hit) {
        attack.blow_released = true;
    } else {
        attack.anim_time = attack.time;
    }
    if (!move.can_hold) {
        attack.blow_released = true;
    }
    if (attack.blow_released) {
        attack.time += move.speed * ride.length.seconds;
        attack.shows_weapon = true;
        if (attack.has_hit) {
            attack.anim_time += move.speed * 0.5f * ride.length.seconds;
        }
    } else {
        windUp(ride, rider.body, held, changed);
    }
    // It may be another move by now.
    const AttackMoveTuning& now = timingOf(ride.tuning(), rider.body);
    if (attack.time > now.next_from && attack.blow_done) {
        attack.can_attack = true;
    }
    if (attack.blow_live) {
        if (attack.time > now.hit_end) {
            attack.blow_done = true;
            attack.blow_live = false;
        }
    } else if (attack.time > now.hit_start && attack.is_placed && !attack.blow_done) {
        attack.blow_live = true;
        attack.time = now.hit_start;
    }
}

// --- A new one ---

// Which move and weapon the buttons ask for. False if there is nothing to wave about.
bool pickMove(Ride& ride, Rider& rider, RideButtons held, RideButtons changed) {
    RiderAttack& attack = rider.body.attack;
    if (hasAll(held, WHEEL_JAM_BUTTONS)) {
        if (isSwung(attack.selected)) {
            setMove(attack, AttackMove::WHEEL_JAM, attack.selected, WHEEL_JAM_BUTTONS);
        } else {
            setMove(attack, AttackMove::KICK, Weapon::HANDS, WHEEL_JAM_BUTTONS);
        }
    } else if (held.has(RideButton::TAUNT)) {
        if (!isSwung(attack.selected) || rider.gang == Gang::COPS) {
            if (rider.gang == Gang::COPS && changed.has(RideButton::TAUNT)) {
                copShouts(ride, rider);
            }
            setMove(attack, AttackMove::NONE, attack.selected, {});
            return false;
        }
        // The original picks one by the number of the frame, not by chance.
        const int kind = static_cast<int>(ride.world.step & 3);
        setMove(attack, static_cast<AttackMove>(static_cast<int>(AttackMove::TAUNT_1) + kind), attack.selected, {RideButton::TAUNT});
        constexpr int TAUNTS = 4;
        startFromGroup(ride.world, rider, ride.randomOf(rider.machine.racer), RIDER_TAUNTS, TAUNTS, GestureUse::TAUNT);
    } else if (held.has(RideButton::PUNCH)) {
        setMove(attack, RR_attackFirstMove(attack.selected), attack.selected, {RideButton::PUNCH});
    } else if (held.has(RideButton::BACKHAND)) {
        const AttackMove first = RR_attackFirstMove(attack.selected);
        setMove(attack, static_cast<AttackMove>(static_cast<int>(first) + 1), attack.selected, {RideButton::BACKHAND});
    } else {
        setMove(attack, AttackMove::KICK, Weapon::HANDS, {RideButton::KICK});
    }
    return true;
}

// Whom a mod wants them to hit, if that one is near. Else the nearest rider. But the next one, if close, when only that one is
// a player, or only that one is of another gang.
Rider* findTarget(Ride& ride, const Rider& rider) {
    constexpr float NEAR_PLAYER = 5;
    const RiderBody& self = rider.body;
    if (Rider* const ordered = orderedVictim(ride.world, rider)) {
        return ordered;
    }
    Rider* const nearest = ride.world.riders.find(self.nearest);
    Rider* const next = ride.world.riders.find(self.next_nearest);
    if (nearest == nullptr || next == nullptr) {
        return nearest;
    }
    const auto is_player = [](const Rider& who) { return who.control == RiderControl::PLAYER; };
    if (playerCount(ride.world) >= 2 && is_player(rider) && self.next_nearest_distance < NEAR_PLAYER && !is_player(*nearest) && is_player(*next)) {
        return next;
    }
    return isNearerEnemy(rider, *nearest, *next) ? next : nearest;
}

void startMove(Ride& ride, Rider& rider, RideButtons held, RideButtons changed, float steer_x) {
    const RideTuning& tuning = ride.tuning();
    RiderAttack& attack = rider.body.attack;
    attack.attacking = true;
    attack.has_hit = false;
    attack.blow_live = false;
    attack.blow_done = false;
    attack.blow_released = false;
    attack.can_attack = false;
    attack.hold_from = 0;
    attack.shows_weapon = false;
    attack.combo_window = COMBO_WINDOW;
    const RiderGesture before = std::exchange(rider.gesture, {});
    if (!pickMove(ride, rider, held, changed)) {
        rider.gesture = before;  // he only holds the button
        stopAttack(attack, true);
        attack.anim_time = 0;
        return;
    }
    attack.timing = attack.move;
    attack.time = timingOf(tuning, rider.body).speed * ride.length.seconds;
    attack.timer = ride.length.seconds;
    if (const std::optional<float> side = sideOfOrderedPerson(ride.world, rider)) {
        attack.side = *side;
    } else if (Rider* const target = findTarget(ride, rider)) {
        RR_grudgeAttack(ride, rider, *target);
        attack.side = sideTowards(rider, *target, RR_vec3Sub(target->body.body.pos_next, rider.body.body.pos_next));
    } else {
        attack.side = steer_x < 0 ? 1.0f : -1.0f;
    }
    attack.is_placed = false;
    attack.blow_speed = BLOW_SPEED;
    RR_weaponBodySetup(tuning, rider.body);
    RR_attackSetDamage(tuning, attack);
}

}  // namespace

bool isNearerEnemy(const Rider& rider, const Rider& nearest, const Rider& next) {
    constexpr float NEAR_ENEMY = 3;
    return rider.body.next_nearest_distance < NEAR_ENEMY && rider.gang == nearest.gang && rider.gang != next.gang;
}

float sideTowards(const Rider& rider, const Rider& target, const Vec3f& way) {
    constexpr float ON_ROAD = 10;
    constexpr float ALONG_ROAD = 0.867f;
    const Bike& bike = rider.machine;
    const PathPos& path = rider.path;
    if (std::fabs(path.road_offset) < ON_ROAD && path.normal.y * bike.forward_axis.x - path.normal.x * bike.forward_axis.y > ALONG_ROAD) {
        return path.road_offset <= target.path.road_offset ? -1.0f : 1.0f;
    }
    return RR_vec3Dot(way, bike.side_axis) < 0 ? -1.0f : 1.0f;
}

AttackMove RR_attackFirstMove(Weapon weapon) {
    switch (weapon) {
        case Weapon::CHAIN: return AttackMove::CHAIN;
        case Weapon::NUNCHAKU: return AttackMove::NUNCHAKU;
        case Weapon::CATTLE_PROD: return AttackMove::CATTLE_PROD;
        case Weapon::MACE_SPRAY: return AttackMove::MACE_SPRAY;
        case Weapon::TAZER: return AttackMove::TAZER;
        default: return isSwung(weapon) ? AttackMove::WEAPON : AttackMove::PUNCH;
    }
}

void RR_attackSetDamage(const RideTuning& tuning, RiderAttack& attack) {
    const auto set = [&](float damage, float push) {
        attack.damage = damage;
        attack.push = push;
    };
    switch (attack.move) {
        case AttackMove::NONE: break;  // as it was
        case AttackMove::PUNCH_TAP: set(160, 400); break;
        case AttackMove::BACKHAND_TAP: set(180, 425); break;
        case AttackMove::PUNCH: set(240, 490); break;
        case AttackMove::BACKHAND: set(260, 510); break;
        case AttackMove::KICK_TAP: set(250, 2000); break;
        case AttackMove::KICK: set(250, 1500); break;
        default: set(tuning.weapons[attack.weapon].damage, tuning.weapons[attack.weapon].push);
    }
}

void stopAttack(RiderAttack& attack, bool can_attack) {
    attack.attacking = false;
    attack.can_attack = can_attack;
    attack.blow_live = false;
    attack.time = 0;
}

void resetAttack(RiderAttack& attack) {
    stopAttack(attack, true);
    attack.timing = AttackMove::PUNCH_TAP;
    attack.direction = {};
    attack.blow_speed = BLOW_SPEED;
    attack.side = 1;
    attack.hold_from = 0;
    attack.timer = 0;
    attack.anim_time = 0;
    attack.combo_window = COMBO_WINDOW;
    attack.blow_released = false;
    attack.has_hit = false;
    attack.blow_done = false;
    attack.shows_weapon = false;
}

void RR_riderAttackControls(Ride& ride, Rider& rider, RideButtons held, RideButtons changed, float steer_x) {
    RiderAttack& attack = rider.body.attack;
    if (attack.time == 1) {
        stopAttack(attack, true);
        attack.anim_time = 0;
    }
    if (attack.attacking) {
        goOnWithMove(ride, rider, held, changed);
    }
    if (attack.can_attack && hasAny(held, ATTACK_BUTTONS)) {
        startMove(ride, rider, held, changed, steer_x);
    } else if (held.has(RideButton::NEXT_WEAPON) && changed.has(RideButton::NEXT_WEAPON)) {
        selectNextWeapon(ride, rider);
    }
    if (attack.time > 1) {
        attack.time = 1;
    }
}

// --- The weapon's body ---

void RR_weaponBodySetup(const RideTuning& tuning, RiderBody& rider) {
    constexpr Sphere FOREARM = {{0, -0.4f, 0}, 0.3f};
    Body& weapon = rider.attack.body;
    BodyParams& params = weapon.params;
    const float radius = tuning.attack_moves[rider.seat][rider.attack.move].radius;
    const Sphere hand = {{}, radius};
    const auto set = [&](float mass, float inertia, float length) {
        params.mass = mass;
        params.radius = radius;
        params.max_radius = radius + length;
        params.inertia = {inertia, inertia, inertia};
        params.inv_inertia = {1.0f / inertia, 1.0f / inertia, 1.0f / inertia};
    };
    params.sphere_count = 3;
    switch (rider.attack.weapon) {
        case Weapon::HANDS:
            set(20, 14, 0.7f);
            params.sphere_count = 2;
            params.spheres[0] = FOREARM;
            params.spheres[1] = hand;
            break;
        case Weapon::BASEBALL_BAT:
        case Weapon::BATON:
        case Weapon::NUNCHAKU:
        case Weapon::CHAIN:
            set(60, 42, 0.9f);
            params.spheres = {FOREARM, hand, Sphere{{0, 0.6f, 0}, 0.3f}};
            break;
        case Weapon::TAZER:
            set(60, 42, 0.5f);
            params.spheres = {FOREARM, hand, Sphere{{0, 0.3f, 0}, 0.2f}};
            break;
        case Weapon::POOL_CUE:
        case Weapon::BANANA:
            // Light and long.
            set(40, 28, 1.1f);
            params.spheres = {hand, Sphere{{0, 0.5f, 0}, 0.25f}, Sphere{{0, 0.925f, 0}, 0.175f}};
            break;
        default:
            set(60, 42, 0.75f);
            params.spheres = {FOREARM, hand, Sphere{{0, 0.5f, 0}, 0.25f}};
    }
    params.friction_kind = FrictionKind::MACHINE;
    params.drag_scale = 0;
    const Body& body = rider.body;
    weapon.pos = body.pos;
    weapon.pos_next = body.pos_next;
    weapon.vel_next = body.vel_next;
    weapon.ang_vel_next = body.ang_vel_next;
    weapon.axes = body.axes;
    weapon.axes_next = body.axes_next;
    weapon.at_rest = false;
    weapon.no_rest = false;
}

namespace {

// Half way between the rider's own up and the world's, and the side that goes with it.
Axes weaponAxes(const Axes& rider) {
    Axes axes;
    axes.x = rider.x;
    axes.z = rider.z;
    axes.z.z += 1.0f;
    RR_vec3Normalize(axes.z);
    axes.y = RR_vec3Cross(axes.z, axes.x);
    return axes;
}

// Those of the weapon itself, which turns with the blow.
Axes turnedAxes(const Axes& axes, float side, float angle, bool is_straight) {
    Axes turned = {axes.x, RR_vec3Scale(axes.y, side), RR_vec3Scale(axes.z, side)};
    if (!is_straight) {
        turned.y = RR_vec3RotateAxis(turned.y, turned.z, side * angle);
        turned.x = RR_vec3RotateAxis(turned.x, turned.z, side * angle);
    }
    return turned;
}

}  // namespace

void RR_weaponBodyUpdate(const RideTuning& tuning, RiderBody& rider) {
    RiderAttack& attack = rider.attack;
    const AttackMoveTuning& move = timingOf(tuning, rider);
    const Body& body = rider.body;
    Body& weapon = attack.body;
    if (move.hit_end == move.hit_start) {
        return;
    }
    Vec3f hand = move.reach;
    hand.y *= attack.side;
    float t = attack.time - move.hit_start;
    t = RR_clampF(t / (move.hit_end - move.hit_start), 0, 1);  // how far the blow is
    float reach = 0.3f;  // from the hand, along the blow
    if (isSpray(attack.move)) {
        reach += 0.18f;
    } else if (isZap(attack.move)) {
        reach += 0.15f;
    }
    const bool is_straight = rider.seat == SeatKind::CRUISER && attack.move == AttackMove::WEAPON_BACK;
    if (is_straight) {
        reach += t * 0.1f + 0.15f;
    }
    // Where it is now goes by the direction of the last step.
    if (attack.is_placed) {
        weapon.pos = RR_vec3Transform(hand, body.axes.x, body.axes.y, body.axes.z);
        weapon.pos = RR_vec3Add(RR_vec3Scale(attack.direction, reach), weapon.pos);
        weapon.pos = RR_vec3Add(body.pos, weapon.pos);
    } else {
        weapon.pos = body.pos;
    }
    // And after this step.
    const Axes next = weaponAxes(body.axes_next);
    float angle = move.angle_start + t * (move.angle_end - move.angle_start);
    angle *= attack.side;
    const Vec3f turned = RR_vec3RotateZ({0, attack.side, 0}, angle);
    attack.direction = RR_vec3Transform(turned, next.x, next.y, next.z);
    weapon.pos_next = RR_vec3Transform(hand, next.x, next.y, next.z);
    weapon.pos_next = RR_vec3Add(RR_vec3Scale(attack.direction, reach), weapon.pos_next);
    weapon.pos_next = RR_vec3Add(body.pos_next, weapon.pos_next);
    attack.is_placed = true;
    weapon.vel_next = RR_vec3Add(RR_vec3Scale(attack.direction, attack.blow_speed), body.vel_next);
    weapon.ang_vel_next = body.ang_vel_next;
    weapon.axes = turnedAxes(weaponAxes(body.axes), attack.side, angle, is_straight);
    weapon.axes_next = turnedAxes(next, attack.side, angle, is_straight);
    RR_bodyStepDelta(weapon);
    weapon.impulse = {};
}

void moveWeapon(const RideTuning& tuning, RiderBody& rider) {
    constexpr float BEFORE_SPRAY = 0.1f;
    constexpr float BEFORE_BLOW = 0.25f;
    const RiderAttack& attack = rider.attack;
    const AttackMoveTuning& move = timingOf(tuning, rider);
    const bool is_time = move.blinds ? attack.time >= move.hit_start - BEFORE_SPRAY
                         : move.stuns ? attack.time >= move.hold_time
                                      : attack.attacking && attack.time >= move.hit_start - BEFORE_BLOW;
    if (is_time) {
        RR_weaponBodyUpdate(tuning, rider);
    }
}

// --- The push ---

float withPower(const Ride& ride, const RiderAttack& attack, float usual, float doubled, float quadrupled) {
    const PowerUp everybodys = ride.world.race.everybodys_power;
    if (attack.power_up == PowerUp::DOUBLE_DAMAGE || everybodys == PowerUp::DOUBLE_DAMAGE) {
        return doubled;
    }
    return attack.power_up == PowerUp::QUAD_DAMAGE || everybodys == PowerUp::QUAD_DAMAGE ? quadrupled : usual;
}

float RR_attackPushBody(const Ride& ride, const RiderBody& rider, Body& target, const Hit& hit) {
    constexpr float MOST_FOR_MASS = 20;
    constexpr float FORWARD = 1.7f;
    const RiderAttack& attack = rider.attack;
    const float most = target.params.mass * MOST_FOR_MASS;
    float strength = most < attack.push ? most : attack.push;
    // ORIGINAL BUG: what makes everybody hit harder, as in TAG, doesn't push harder unless he has a power-up as well.
    if (attack.power_up != PowerUp::NONE || !ride.has(OriginalBug::STRONG_RACES_PUSH_AS_USUAL)) {
        strength *= withPower(ride, attack, 1, 3, 6);
    }
    Vec3f forward;
    switch (attack.move) {
        case AttackMove::PUNCH:
        case AttackMove::WEAPON:
        case AttackMove::NUNCHAKU:
        case AttackMove::NUNCHAKU_BACK:
        case AttackMove::CHAIN:
        case AttackMove::CHAIN_BACK: forward = RR_vec3Scale(rider.body.axes.x, FORWARD); break;
        case AttackMove::BACKHAND:
        case AttackMove::WEAPON_BACK: forward = RR_vec3Scale(rider.body.axes.x, -FORWARD); break;
        default: break;
    }
    Vec3f push = RR_vec3Add(attack.direction, forward);
    RR_vec3Normalize(push);
    push = RR_vec3Scale(push, strength);
    target.impulse = RR_vec3AddMaxLength(target.impulse, push);
    const Vec3f arm = RR_vec3Sub(hit.place, RR_vec3Lerp(target.pos, target.pos_next, hit.time));
    target.ang_impulse = RR_vec3AddMaxLength(RR_vec3Cross(arm, push), target.ang_impulse);
    return strength;
}
