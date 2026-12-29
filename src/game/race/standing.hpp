// How a race stands: where each rider is on the track, and the race itself. Plain data in World. From
// RacerInfo, RacerStatus, PathPos and RaceState in the decomp's src/race/race.h, ai/racer.h and
// physics/bike.h; the functions are in racer_info.hpp, put_back.hpp and race.hpp.
#pragma once

#include <cstdint>
#include <limits>
#include <vector>

#include "assets/world_map.hpp"  // for PickupPlace
#include "game/core/random.hpp"
#include "game/core/vec.hpp"
#include "game/physics/weapon.hpp"
#include "game/race/obstacle.hpp"
#include "game/rider_id.hpp"
#include "game/vehicle_id.hpp"

constexpr float NO_GAP = std::numeric_limits<float>::max();

// A rider's standing. More of it is in Rider itself: order, place, score, finish_step, finish_pose, is_out.
struct RacerInfo {
    // His place on the path: the node before him, and how far he is on the curve from there.
    int node = 0;
    float t = 0;
    float node_length = 0;  // of that curve
    float node_dist = 0;    // from the start of the path to the node
    int lap = 0;            // 0 is the first
    bool has_reached_path = false;  // before that he is on the way to the start, see approach.hpp

    // Off the track is more than 8 m beside its shoulders. What he gains there counts as skipped.
    bool off_track = false;
    float off_track_ridden = -1;  // the bike's odometer when he left it; -1: he is on it
    float off_track_gain = 0;     // how far he got along the track meanwhile
    float skipped = 0;
    bool is_cheater = false;      // skipped 5 % of the race: his place doesn't count for the others

    // The ones before and behind him, and the gaps to them along the path.
    RiderId nearest;
    RiderId ahead;
    RiderId behind;
    float nearest_gap = NO_GAP;
    float ahead_gap = NO_GAP;
    float behind_gap = NO_GAP;  // below 0

    bool racing = false;   // still in the race; never the police
    bool is_cop = false;
    bool busted = false;   // out: caught by the police
    bool wrecked = false;  // out: his bike is beyond repair
    bool finished = false;
    bool cop_finished = false;
    bool is_it = false;    // in a game of tag
    int race_time = 0;     // 1/100 s until he finished or was out
};

// What a mod has one of the computer's police do: race/patrol.hpp.
enum class PoliceDuty : std::uint8_t {
    NONE,     // no mod has told them anything: they wait until somebody has passed, and then are after everybody
    WAITING,  // at the roadside, whoever passes
    PATROL,   // rides along calmly, after nobody
    CHASE,    // after one rider
};
constexpr int POLICE_DUTY_COUNT = 4;

enum class SirenChoice : std::uint8_t { USUAL, ON, OFF };
constexpr int SIREN_CHOICE_COUNT = 3;

// How a chase of the police ends.
enum class ChaseEnd : std::uint8_t {
    GAVE_UP,     // it took too long
    CAUGHT,      // the police have them
    CRASHED,     // the police themselves
    LOST,        // whom they chased has finished, is out of the race or has left it, or the police car is left behind or ahead
    CALLED_OFF,  // by a mod
};
constexpr int CHASE_END_COUNT = 5;

// Of the police, see race/police.hpp.
struct PoliceState {
    float chase_time = 0;      // seconds since they set off from the roadside
    float siren_time = 0;      // so long a player's siren still sounds
    bool is_siren_on = false;  // as the last step told it

    // --- Only by a mod's word ---
    PoliceDuty duty = PoliceDuty::NONE;
    RiderId chased;                             // in a CHASE
    ChaseEnd last_end = ChaseEnd::CALLED_OFF;   // of the last one
    bool patrols = false;                       // after a chase, or a crash, they go back to that
    bool patrols_backward = false;              // against the race's direction
    float patrol_speed = 0;                     // metres a second; 0: as usual
    SirenChoice siren = SirenChoice::USUAL;
    bool is_called = false;                     // to come to the road there, as soon as there is room
    float call_dist = 0;                        // metres along the track
};

// Where he is beside the path. While he is off it nobody knows, and he is looked for now and then.
struct PathPos {
    float off_since = -1;   // race time when he lost the path; below 0: he is on it
    float off_ridden = 0;   // the bike's odometer then
    int seg = 0;
    float t = 0;            // on that segment
    float offset = 0;       // how far he is to the right of the riders' line
    Vec2f normal;           // of that line, to the left
    int node = 0;           // as RacerInfo::node, but he may have been found further on
    float road_offset = 0;  // to the right of the middle of the road
    Vec2f normal_ahead;     // as `normal`, where a rider of the computer will be in a moment
    bool at_end = false;    // on the last segment: no more bends for them to brake for
    float way_angle = 0;    // off the track: which way it goes on, from where he looks; for the arrow
};

enum class RacePhase : std::uint8_t {
    COUNTDOWN,
    RACING,
    OVER,  // the results are shown while the bikes roll out
};
constexpr int RACE_PHASE_COUNT = 3;

struct TrackPos {
    RiderId rider;
    float dist = 0;  // how far he got, laps included
};

// What a mod wants for a rider. The next step does it.
enum class StateOrder : std::uint8_t {
    NONE,
    PUT_BACK,  // on the road, as after a crash; stays until there is room
    FINISH,    // where they are
    BUST,
};
constexpr int STATE_ORDER_COUNT = 4;

// Where a mod wants a rider to join.
struct JoinPlace {
    bool is_set = false;
    Vec3f pos;          // on the ground; z only decides which one, where a road crosses another
    float heading = 0;  // radians
    float speed = 0;
};

// Something that comes again and again along the track, by how far the leading player is.
struct SpawnPlan {
    float step = 0;       // metres between two
    float next = NO_GAP;  // how far they ride until the next one comes; NO_GAP: none comes any more
    bool operator==(const SpawnPlan&) const = default;
};

// How long the phase runs already is in World: phase_seconds and phase_steps.
struct RaceState {
    RacePhase phase = RacePhase::COUNTDOWN;
    bool is_set_up = false;         // the riders stand on the grid
    bool ends_phase = false;        // the next step begins the next phase
    float clock = 0;                // seconds, runs from the countdown on
    float time = 0;                 // seconds since the start
    bool is_over = false;           // nobody can win any more; the phase ends a little later
    float over_time = 0;            // seconds since then
    float last_finish_time = -1;    // on the clock; -1: nobody has finished yet

    std::vector<TrackPos> order;    // all riders of the race, the first in front
    int front = 0;                  // the first who is still in the race (a number in order)
    int leader = 0;                 // the first player who is; for races without a finish see RR_raceTick
    float mean_player = 0;          // the average number in order of the players who are
    int best_score = 0;             // at the beginning of this step
    PowerUp everybodys_power = PowerUp::NONE;  // RaceRules::everybodys_power, or more by the mode
    std::vector<PickupPlace> pickups;  // on the road now, the oldest first
    std::vector<Obstacle> obstacles;   // that the computer's riders know of, by distance; see chooseObstacles
    int most_pickups = 0;           // at a time; those that are taken come back only by pickup_plan
    SpawnPlan pickup_plan;
    SpawnPlan police_plan;          // on bikes; the cars are in vehicle_plan
    SpawnPlan people_plan;
    SpawnPlan vehicle_plan;
    Random vehicle_random;          // who they are, with RaceRules::has_planned_vehicles
    int people_spawned = 0;         // so far; the next one's number
    bool has_finish_people = false;  // those of ModeRules::people_at_finish have come
    std::vector<VehicleId> traffic;  // all vehicles, the furthest along the track first
    int vehicles_spawned = 0;       // so far; the next one's number
    int objects_spawned = 0;        // the same for World::objects
    float police_car_share = 0;     // of the vehicles that come
    bool can_put_back = false;      // one rider a step: whoever moves the riders sets it before each step
};
