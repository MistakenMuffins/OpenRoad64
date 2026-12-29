#include "game/people/people.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "game/core/angles.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/forces.hpp"
#include "game/physics/lying.hpp"
#include "game/race/score.hpp"
#include "game/race/spawn_plan.hpp"

namespace {

// Metres a second, and how often a second the animation runs, by WalkKind.
constexpr float WALK_SPEEDS[WALK_KIND_COUNT] = {0, 5, 2.5f};
constexpr float WALK_ANIM_SPEEDS[WALK_KIND_COUNT] = {1, 1.5f, 1};

void runAnimation(Person& person, float time) {
    person.anim_time += time;
    if (person.anim_time > 1) {
        person.anim_time -= 1;
    }
}

void slowSpin(Body& body, float part) {
    body.ang_vel = RR_vec3Scale(body.ang_vel, part);
    body.ang_mom = RR_vec3Scale(body.ang_mom, part);
}

void straightenUp(Body& body) {
    body.euler.x *= 0.5f;
    body.euler.y *= 0.5f;
}

// --- How they move on their feet ---

// Straight on.
void walk(const Ride& ride, Person& person) {
    Body& body = person.body;
    const auto kind = static_cast<std::size_t>(person.walk_kind);
    person.walk_timer += ride.length.seconds;
    runAnimation(person, ride.length.seconds * WALK_ANIM_SPEEDS[kind]);
    body.vel = RR_vec3Scale(body.axes.x, WALK_SPEEDS[kind]);
    slowSpin(body, 0.5f);
    straightenUp(body);
    body.quat = RR_eulerToQuat(body.euler);
}

void stand(const Ride& ride, Person& person) {
    constexpr float ANIM_SPEED = 0.4f;
    Body& body = person.body;
    person.stand_timer += ride.length.seconds;
    runAnimation(person, ride.length.seconds * ANIM_SPEED);
    body.vel = RR_vec3Scale(body.vel, 0.5f);
    slowSpin(body, 0.5f);
}

// --- What they decide ---
// Only here is said what they want: another kind of person, who flees or crosses the road, would decide something else.

void beginToStand(Person& person, float seconds) {
    person.body.vel = RR_vec3Scale(person.body.vel, 0.25f);
    person.body.at_rest = true;
    person.anim_time = 0;
    person.new_state = PersonState::STANDING;
    person.state_time = seconds;
}

void beginToWalk(Person& person, WalkKind kind, float seconds, float heading) {
    Body& body = person.body;
    person.walk_kind = kind;
    person.new_state = PersonState::WALKING;
    person.state_time = seconds;
    person.anim_time = 0;
    body.at_rest = false;
    straightenUp(body);
    body.euler.z = RR_angleWrap(heading);
    body.quat = RR_eulerToQuat(body.euler);
}

// They walk for a while, stand for a while, and walk back; now and then they run. The original also knows people who go in
// any direction from where they stood at first, but brings none.
void decide(Ride& ride, Person& person) {
    Random& random = ride.world.random;
    if (person.state == PersonState::WALKING && person.walk_timer > person.state_time) {
        beginToStand(person, RR_randF(random, 2) + 2);
    } else if (person.state == PersonState::STANDING && person.stand_timer > person.state_time) {
        const WalkKind kind = RR_randI(random, 50) < 3 ? WalkKind::RUN : WalkKind::WALK;
        beginToWalk(person, kind, RR_randF(random, 1) + 2, person.body.euler.z + std::numbers::pi_v<float>);
    }
}

// --- Lying ---

// Turns whoever lies there flat on their back or their face.
void lieFlat(Person& person) {
    constexpr float FLAT = 0.985f;
    constexpr float BACK_TORQUE = 64;
    constexpr float FRONT_TORQUE = -48;
    Body& body = person.body;
    const Vec3f& normal = person.obj[BodyEnd::HEAD].now.normal;
    const float face_up = RR_vec3Dot(normal, body.axes_next.x);
    if (face_up == 0) {
        return;
    }
    if (std::fabs(face_up) < FLAT) {
        body.at_rest = false;
    }
    const Vec3f twist = RR_vec3Cross(body.axes_next.x, normal);
    body.torque = RR_vec3Add(body.torque, RR_vec3Scale(twist, face_up > 0 ? BACK_TORQUE : FRONT_TORQUE));
}

// Off the ground again, which also turns them.
void pushOff(Person& person, BodyEnd end, const Vec3f& place) {
    constexpr float BOUNCE = 0.85f;
    constexpr float TURN_LEFT = 0.25f;
    Body& body = person.body;
    const Vec3f& normal = person.obj[end].now.normal;
    const Vec3f arm = RR_vec3Sub(place, body.pos);
    const Vec3f push = RR_vec3Scale(normal, RR_bodyContactImpulse(body, normal, arm, BOUNCE, false));
    body.impulse = RR_vec3AddMaxLength(body.impulse, push);
    body.ang_impulse = RR_vec3AddMaxLength(body.ang_impulse, RR_vec3Scale(RR_vec3Cross(arm, push), TURN_LEFT));
}

}  // namespace

// --- Forces ---

void RR_propContactForces(const Ride& ride, Person& person) {
    LyingBody lying{ride, person.body, person.depth, person.obj};
    lying.addForcesOfOneEnd(lying.frictionAt(lying.deeperEnd()));
}

void RR_propForces(const Ride& ride, Person& person) {
    Body& body = person.body;
    body.force.z -= body.params.mass * (person.state == PersonState::AIR ? ride.tuning().air_gravity : ride.tuning().gravity);
    if (person.state == PersonState::DOWN) {
        addDrag(ride, body, 1);
        RR_propContactForces(ride, person);
    }
}

// Whoever is pushed on their feet tips over a little, as if the feet stuck to the ground.
void RR_propStandUpright(Person& person) {
    constexpr float FEET_HOLD = 0.15f;
    if (!person.isUpright()) {
        return;
    }
    Body& body = person.body;
    const Vec3f& normal = person.obj[BodyEnd::FEET].now.normal;
    Vec3f across = RR_vec3Sub(body.impulse, RR_vec3Scale(normal, RR_vec3Dot(body.impulse, normal)));
    const float size = RR_vec3Normalize(across);
    const float tilt = body.params.mass * 0.25f * person.height * person.height * body.params.inv_inertia.z;
    across = RR_vec3Scale(across, -size * FEET_HOLD / (tilt + 1));
    body.impulse = RR_vec3AddMaxLength(body.impulse, across);
    const Vec3f twist = RR_vec3Scale(RR_vec3Cross(across, body.axes.z), person.height * 0.5f);
    body.ang_impulse = RR_vec3AddMaxLength(body.ang_impulse, twist);
}

// --- The ground ---

// On their feet they are put on the ground. Lying or in the air, an end that is deep in it is thrown back.
void RR_propKeepOnGround(const Ride& ride, Person& person) {
    Body& body = person.body;
    const bool was_off_world = person.off_world;
    person.off_world = false;
    // Without ground, height 0 counts as the ground, and the end itself as its lowest place.
    const auto depth_at = [&](BodyEnd end, const Vec3f& place) {
        if (findGroundBelow(ride, body, person.obj[end], place)) {
            return endDepth(person.obj[end], true, place);
        }
        person.off_world = true;
        return 0 - place.z;
    };
    const Vec3f feet = endPlace(body.pos, body.axes, BodyEnd::FEET);
    float feet_depth = depth_at(BodyEnd::FEET, feet);
    if (person.isUpright()) {
        if (person.off_world == was_off_world) {
            if (feet_depth < GROUND_DEPTH_AIR) {
                feet_depth = 0;
                person.new_state = PersonState::AIR;
                person.health = 0;
            }
            if (feet_depth > GROUND_DEPTH_MAX) {
                pushOff(person, BodyEnd::FEET, feet);
            }
        }
        body.pos.z += feet_depth;
        return;
    }

    const Vec3f head = endPlace(body.pos, body.axes, BodyEnd::HEAD);
    const float head_depth = depth_at(BodyEnd::HEAD, head);
    if (feet_depth > GROUND_DEPTH_MAX) {
        pushOff(person, BodyEnd::FEET, feet);
    }
    if (head_depth > GROUND_DEPTH_MAX) {
        pushOff(person, BodyEnd::HEAD, head);
    }
    float depth = feet_depth > head_depth ? feet_depth : head_depth;
    if (depth < GROUND_DEPTH_AIR) {
        person.health = 0;
        depth = 0;
        person.new_state = PersonState::AIR;
    } else if (person.state == PersonState::AIR && depth > 0) {
        person.new_state = PersonState::DOWN;
        person.health = 0;
    }
    body.pos.z += depth < GROUND_DEPTH_MAX ? depth * 0.5f : depth - GROUND_DEPTH_MAX;
}

// Below their next place.
void RR_propFindGround(const Ride& ride, Person& person) {
    constexpr float NOT_RIGHT = 4;  // no ground is that far away
    const Body& body = person.body;
    for (const BodyEnd end : BODY_ENDS) {
        if (end == BodyEnd::HEAD && person.isUpright()) {
            person.depth[end] = 0;
            RR_objInit(person.obj[end]);
            continue;
        }
        const Vec3f place = endPlace(body.pos_next, body.axes_next, end);
        findGroundBelow(ride, body, person.obj[end], place);
        person.depth[end] = endDepth(person.obj[end], true, place);
        if (std::fabs(person.depth[end]) > NOT_RIGHT) {
            person.depth[end] = 0;
            RR_objReset(person.obj[end]);
        }
    }
}

// --- A step ---

void RR_propUpdate(Ride& ride, Person& person) {
    Body& body = person.body;
    RR_propForces(ride, person);
    RR_propStandUpright(person);
    if (person.state == PersonState::WALKING) {
        walk(ride, person);
    } else {
        person.walk_timer = 0;
    }
    if (person.state == PersonState::STANDING) {
        stand(ride, person);
    } else {
        person.stand_timer = 0;
    }
    decide(ride, person);

    RR_bodyIntegrateLinear(body, ride.length);
    RR_bodyIntegrateAngular(body, ride.length);
    // As the original, once a step, however long that is.
    if (person.state != PersonState::AIR) {
        body.vel = RR_vec3Scale(body.vel, 0.99f);
    }
    if (!person.isUpright()) {
        const float spin_left = person.state == PersonState::AIR ? 0.99f : 0.96f;
        slowSpin(body, spin_left);
        body.ang_vel_next = RR_vec3Scale(body.ang_vel_next, spin_left);
    }
    RR_bodyClearImpulses(body);
    if (body.at_rest) {
        body.vel = RR_vec3Scale(body.vel, 0.25f);
        slowSpin(body, 0.25f);
    }
    RR_propKeepOnGround(ride, person);
    person.state = person.new_state;
    if (person.isUpright()) {
        body.at_rest = person.state == PersonState::STANDING;
    }
    if (body.no_rest) {  // only if a mod has thrown them or put them somewhere: they don't come to rest at the top of their way
        constexpr float SLIDES = 1;  // metres a second
        body.at_rest = body.at_rest && person.state != PersonState::AIR;
        body.no_rest = person.state == PersonState::AIR || (person.state == PersonState::DOWN && body.speed > SLIDES);
    }

    RR_bodyPredictLinear(body, ride.length);
    RR_bodyPredictAngular(body, ride.length);
    RR_bodyStepDelta(body);
    RR_bodyClearForces(body);
    RR_propFindGround(ride, person);
    if (person.state == PersonState::DOWN) {
        lieFlat(person);
    }
}

void movePeople(Ride& ride) {
    SlotList<Person>& people = ride.world.people;
    for (const PersonId id : byAge(people)) {
        Person& person = *people.find(id);
        RR_propUpdate(ride, person);
        if (person.off_world) {
            people.remove(id);
        }
    }
}

// --- What scripts do to them ---

void sendWalking(Person& person, WalkKind kind, float heading) {
    constexpr float SECONDS = 3;
    if (person.isUpright()) {
        beginToWalk(person, kind, SECONDS, heading);
        person.state = person.new_state;
        person.walk_timer = 0;
    }
}

void letStand(Person& person, float seconds) {
    if (person.isUpright()) {
        beginToStand(person, seconds);
        person.state = person.new_state;
        person.stand_timer = 0;
    }
}

void knockDown(Person& person, const Vec3f& push) {
    if (!person.isUpright()) {
        return;
    }
    Body& body = person.body;
    person.state = person.new_state = PersonState::DOWN;
    person.health = 0;
    body.at_rest = false;
    // At the head, so that they tip over instead of sliding away on their feet.
    const Vec3f arm = RR_vec3Scale(body.axes.z, person.height * 0.5f);
    const Vec3f impulse = RR_vec3Scale(push, body.params.mass);
    body.impulse = RR_vec3AddMaxLength(body.impulse, impulse);
    body.ang_impulse = RR_vec3AddMaxLength(body.ang_impulse, RR_vec3Scale(RR_vec3Cross(arm, impulse), 0.25f));
}

// --- What riders do to them ---

namespace {

// `hit` says how. Only the first time counts, as they never get up again.
void countHit(Ride& ride, Rider& rider, PersonId id, RideEvent hit) {
    Person& person = *ride.world.people.find(id);
    person.health = 0;
    rider.people_hit++;
    RR_scorePedHit(ride, rider);
    hit.rider = rider.machine.racer;
    hit.person = id;
    hit.place = person.body.pos;
    hit.velocity = person.body.vel;
    ride.send(hit);
}

}  // namespace

void RR_attackHitProp(Ride& ride, Rider& rider, PersonId id, float damage) {
    Person& person = *ride.world.people.find(id);
    person.new_state = PersonState::DOWN;
    if (damage > 0 && person.health > 0) {
        const RiderAttack& attack = rider.body.attack;
        countHit(ride, rider, id, {.kind = RideEventKind::PERSON_KNOCKED_DOWN, .strength = damage, .weapon = attack.weapon, .move = attack.move});
    }
}

void RR_racerRunOverProp(Ride& ride, Rider& rider, PersonId id, float impulse) {
    Person& person = *ride.world.people.find(id);
    if (person.health > 0) {
        person.new_state = PersonState::DOWN;
        countHit(ride, rider, id, {.kind = RideEventKind::PERSON_RUN_OVER, .strength = impulse});
    }
}
