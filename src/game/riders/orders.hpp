// What mods tell a rider of the computer to do. Plain data in Rider: the host's scripts set it between two steps, it goes to
// every PC like the rest of the World, and each step follows it until somebody changes it. Without any order they ride as in
// the original, to the last bit.
//
// From small to complete:
//   - decisions: one of their own decisions becomes another, the others stay theirs (place on the road, speed, whom to hit, buttons);
//   - task: something ready-made that they do instead of racing (tasks.hpp);
//   - controls: all of them, as a player would have them.
#pragma once

#include <array>
#include <cstdint>

#include "game/core/vec.hpp"
#include "game/person_id.hpp"
#include "game/ride_buttons.hpp"
#include "game/rider_id.hpp"
#include "game/vehicle_id.hpp"

struct Rider;
struct World;

// Somebody or something to go to, or to go for.
enum class AimKind : std::uint8_t { NOTHING, RIDER, PERSON, VEHICLE, PLACE };
constexpr int AIM_KIND_COUNT = 5;

struct Aim {
    AimKind kind = AimKind::NOTHING;
    RiderId rider = {};  // only the one that `kind` names counts
    PersonId person = {};
    VehicleId vehicle = {};
    Vec3f place = {};  // metres in the world
};

enum class RideTask : std::uint8_t {
    NONE,         // the race
    FOLLOW,       // rides behind the aim, `distance` metres away
    CHASE,        // to the aim as fast as they can, and hits whom they reach
    OVERTAKE,     // past the aim, until `distance` metres before it
    FLEE,         // away from the aim, until it is `distance` metres away
    GO_TO,        // to the aim, also off the road, and stops there
    TURN_ROUND,   // brakes and turns on the road, then rides on the other way
    STOP,         // at the right side of the road, and stays there
    PATROL,       // calmly along in their lane, after nobody
};
constexpr int RIDE_TASK_COUNT = 9;

struct RiderOrders {
    // --- Single decisions ---
    bool has_offset = false;
    float offset = 0;      // where on the road: metres to the right of its middle
    bool dodges = true;    // false: they don't get out of the way of traffic and obstacles
    float speed = 0;       // so fast, in metres a second, where bends and grip allow it. 0: their own decision
    float most_speed = 0;  // never faster. 0: no such limit
    bool has_target = false;
    Aim target;            // whom they want to hit, instead of whom they would choose. NOTHING: nobody
    RideButtons held;      // besides what they press themselves, for as long as it stands here
    RideButtons pressed;   // the same for the next step only
    std::array<std::uint32_t, RIDE_BUTTON_COUNT> press_until{};  // each button is held up to and with this World::step
    RideButtons kept_off;  // that they don't press, whatever they decide

    // --- A task ---
    RideTask task = RideTask::NONE;
    Aim aim;
    float distance = 0;         // 0: as usual for the task
    bool is_backward = false;   // against the direction of the race: the path, their lane, the bends and the traffic the other way
    std::uint32_t task_step = 0;  // World::step when they began it
    int task_stage = 0;           // how far they are with it, for tasks.cpp

    // --- Everything ---
    bool has_controls = false;
    std::int8_t steer = 0, pitch = 0;  // as in RiderInput
    std::uint8_t throttle = 0;
    RideButtons buttons;
};
constexpr float FASTEST_ORDER = 500;    // metres a second
constexpr float FARTHEST_ORDER = 1e6f;  // metres

// Whether that one is there and can be reached now: a rider who is on the road, a person who stands.
bool isThere(const World& world, const Aim& aim);
// Where it is now. Nowhere special if it isn't there.
Vec3f placeOf(const World& world, const Aim& aim);
Vec3f speedOf(const World& world, const Aim& aim);  // metres a second

// Begins a task; NONE: back to the race. What the decisions say stays.
void giveTask(const World& world, Rider& rider, RideTask task, const Aim& aim = {}, float distance = 0, bool is_backward = false);
// What they hold down in this step: these, but for what the orders add and keep off.
RideButtons withOrders(const World& world, const Rider& rider, RideButtons own);
// At the end of a step: buttons for one step are over, and who or what has left the race is no aim any more.
void tidyOrders(World& world);
// Whether a step can work with them: they may come from another PC.
bool isWhole(const RiderOrders& orders);
