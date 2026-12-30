// The race itself. Everything that decides a race is in one World, which is passed to the functions
// that need it. Nothing here knows about networks, windows or the time of day outside the game, so
// a player's PC can re-run a few steps, and a test can run two races side by side.
//
// So that a copy of the World is the whole race, also for save states later:
//   - whatever carries over from one step to the next is in here, never in a global or a static;
//   - things refer to each other by ID, never by pointer;
//   - random numbers that change the race come from World::random. Sounds and particles have their own.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/slot_list.hpp"
#include "core/text_id.hpp"
#include "game/attachments.hpp"
#include "game/seat.hpp"
#include "game/cues.hpp"
#include "game/gestures.hpp"
#include "game/core/random.hpp"
#include "game/core/vec.hpp"
#include "game/object_lights.hpp"
#include "game/things/moving_object.hpp"
#include "game/things/thing_pieces.hpp"
#include "game/original_bugs.hpp"
#include "game/people/person.hpp"
#include "game/physics/bike.hpp"
#include "game/physics/rider_body.hpp"
#include "game/physics/tuning.hpp"
#include "game/placed_object.hpp"
#include "game/race/gang.hpp"
#include "game/race/grudges.hpp"
#include "game/race/standing.hpp"
#include "game/mod_buttons.hpp"
#include "game/ride_buttons.hpp"
#include "game/rider_id.hpp"
#include "game/riders/cpu_state.hpp"
#include "game/riders/figure.hpp"
#include "game/riders/orders.hpp"
#include "game/riders/styles.hpp"
#include "game/traffic/vehicle.hpp"
#include "game/zones.hpp"

// Both are sent to every player.
constexpr std::size_t MAX_RIDER_NAME = 64;          // bytes
constexpr std::size_t MAX_SHARED_TEXT = 16 * 1024;  // bytes in one shared value

// --- What there is to ride: filled by the base game and the mods before a race ---

struct BikeKind {
    std::string name_key;  // for langText()
    BikeTuning tuning = {};
    TextId looks_like = {};  // the kind whose model it has; nothing: its own
};

struct TrackPath;  // race/track_path.hpp
class RoadMap;     // race/road_map.hpp

struct TrackKind {
    std::string name_key;
    std::shared_ptr<const TrackPath> path = nullptr;  // from buildTrackPath; without it nobody finds his way
};

// A value that a mod shares with all players, named "my_mod:laps_left".
using SharedValue = std::variant<bool, double, std::string>;

struct Content {
    ContentList<BikeKind> bikes;
    ContentList<TrackKind> tracks;
    std::shared_ptr<const RoadMap> road_map;  // all roads of the world, for free cars. Null: they know of none
    RideTuning ride_tuning;
    RiderTables riders;
    std::vector<VehicleModel> vehicles;  // in the original's order, from which it picks by chance
    ContentList<AddedVehicle> added_vehicles;  // of mods, for addVehicle()
    // How large the game's own models are, the same on every PC. Null: nobody knows.
    std::shared_ptr<const std::map<TextId, ModelBox>> model_boxes;
    std::shared_ptr<const std::map<TextId, std::vector<ThingPiece>>> model_pieces;  // of the same ones: see thing_pieces.hpp
    const WorldMap* map = nullptr;       // the world itself, for scripts that ask about it. It has to stay. Null: they can't
    Attachments attachments;             // only looks
    Gestures gestures;                   // the same
    ContentList<RiderModel> rider_models;  // the same
    ContentList<RiderVoice> rider_voices;  // only sounds
    ObjectLights object_lights;          // the same
    // What this PC knows of the lights that things have without a mod's word, for scripts that ask where they are. Null: nothing.
    std::shared_ptr<const ObjectLights> model_lights;
    std::shared_ptr<const std::map<TextId, float>> vehicle_fronts;  // Assets::vehicle_fronts
    ObjectLights file_lights;            // in the models that mods add vehicles and attachments of
    std::set<TextId> ignore_light;       // bikes and models that are always as bright as by day; the same
    std::shared_ptr<const RoadThings> things;  // null: a world without any
    std::uint32_t added_world = 0;             // WorldMap::added: online everybody has to have the same
    std::map<TextId, SharedValue> mod_options;  // "my_mod:laps": what the mods' options are set to that change the race
    std::vector<TextId> mod_inputs;             // "my_mod:horn": the buttons that they have added, see mod_buttons.hpp
};

// --- The race ---

enum class RiderControl : std::uint8_t { PLAYER, COMPUTER };

// How many there are, for checking what comes from other PCs. Scripts need the names of new values too.
constexpr int RIDER_CONTROL_COUNT = 2;

// What a player does in one step, from any device or over the network.
// `steer` and `pitch` count like the N64's stick: up to 5 is nothing, from 55 on it is full, and the
// stick itself went to about 80. Whoever reads a gamepad makes 80 of its full way.
struct RiderInput {
    std::int8_t steer = 0;      // -127 left to 127 right
    std::int8_t pitch = 0;      // -127 stick pulled down to 127 up; turns the bike in the air
    std::uint8_t throttle = 0;  // 255 is full, which was all that the N64's button could do
    RideButtons buttons = {};
    ModButtons mod_buttons = {};
    bool operator==(const RiderInput&) const = default;
};

struct HeldSticks {
    std::int8_t steer = 0, pitch = 0;
    std::uint8_t throttle = 0;
};

// What may still be controlled when a rider doesn't just race: see bike_controls.hpp.
enum class ControlsFilter : std::uint8_t { NONE, NO_CONTROLS, AT_START, ROLL_OUT, WAIT_FOR_LEADER };

struct Rider {
    std::string name;
    TextId bike;
    RiderFigure figure;
    TextId model;                     // of Content::rider_models, in the place of his figure's; empty: that one. Only looks
    TextId voice;                     // of Content::rider_voices; empty: his figure's. Only sounds
    std::vector<TextId> attachments;  // kinds of Content::attachments, each once. Only looks
    Gesture gesture;             // the movement of a mod that he makes. Only looks
    bool has_lights = true;           // his bike's lamps are on. They are only seen when it is dark
    LightRules lights;                // what a mod has told some kinds of them besides
    PieceMask hidden_pieces = 0;      // of his bike's model, by a mod. Only looks
    RiderControl control = RiderControl::COMPUTER;
    std::uint32_t player = 0;  // online: whose rider he is, also while the computer rides for him; 0: nobody's
    std::uint32_t finish_step = 0;  // 0 while still racing
    std::uint32_t place = 0;        // from 1
    int finish_pose = -1;           // how he celebrates, 0 to 5; -1: not at all
    bool is_out = false;            // of the race: busted or wrecked
    std::uint32_t score = 0;
    int score_place = 0;  // from 0, by points; of several with as many, whoever had them first comes first
    int people_hit = 0;  // people on foot whom they knocked down or ran over in this race
    // For the Big Game's combat bonus: who of another gang lost all health to their blows or crashed because of them, and police
    // whom their blows knocked out.
    int rivals_downed = 0;
    int police_knocked_out = 0;
    int order = 0;  // how many are ahead of him now, the police included
    bool is_active = true;  // false: a policeman who isn't out yet; nothing moves or touches him

    // The real ride. Everybody has a body from the start, but it only counts off the bike.
    Bike machine;  // `bike` is the name of its kind
    RiderBody body;
    RideButtons buttons_before;  // what the player held in the last step
    ModButtons mod_buttons, mod_buttons_before;  // what he holds in this step, and in the one before. Only mods look at them
    HeldSticks held;  // and how far his stick and his throttle are, as in RiderInput. A player's, and only for mods too
    ControlsFilter controls_filter = ControlsFilter::NONE;
    RacerInfo info;  // how he stands in the race
    PoliceState police;
    PathPos path;    // and where he is beside the track's path
    Gang gang = Gang::UNKNOWN;  // a player's comes from the bike
    Weapon first_weapon = Weapon::NONE;  // that they bring to the race; NONE: what the level and the mode give everybody
    EnumArray<std::uint8_t, Weapon, WEAPON_COUNT> first_weapons;  // how many of each they bring besides
    Deeds deeds;     // what they did to the others
    Random random;   // his own row, see RaceRules::has_own_randoms
    RiderCharacter character;
    CpuState cpu;    // while the computer rides for him
    RiderOrders orders;  // what mods want him to do then

    // --- Only by a mod's word ---
    bool is_beside_race = false;  // rides along without a place, a finish or points
    JoinPlace join_place;         // for the step in which they join
    StateOrder wish = StateOrder::NONE;
    Seat seat;                    // what they sit in instead of on the bike (things/seats.hpp)
};

// A player's, also while the computer rides for them.
inline bool isSomebodys(const Rider& rider) { return rider.control == RiderControl::PLAYER || rider.player != 0; }

// Each part by itself, from 0 (none) to 1, in any mix: fog with rain, or only lightning. It is only seen: bikes
// ride as in the original, also on a wet road.
struct Weather {
    float rain = 0;
    float snow = 0;
    float fog = 0;         // the same everywhere
    float fog_clouds = 0;  // patches of it to ride through
    float clouds = 0;
    float darkness = 0;
    float wind = 0;
    float lightning = 0;  // how often
    float wet_road = 0;
    float heat = 0;  // of the air over the ground: far away the picture shimmers, and roads seem wet
    bool operator==(const Weather&) const = default;
};
// By their names for scripts.
inline constexpr std::pair<const char*, float Weather::*> WEATHER_PARTS[] = {
    {"rain", &Weather::rain},     {"snow", &Weather::snow},         {"fog", &Weather::fog},   {"fog_clouds", &Weather::fog_clouds},
    {"clouds", &Weather::clouds}, {"darkness", &Weather::darkness}, {"wind", &Weather::wind}, {"lightning", &Weather::lightning},
    {"wet_road", &Weather::wet_road}, {"heat", &Weather::heat}};
inline bool isWhole(const Weather& weather) {
    return std::ranges::all_of(WEATHER_PARTS, [&](const auto& part) { return weather.*part.second >= 0 && weather.*part.second <= 1; });
}
constexpr float LONGEST_DAY = 1440;  // minutes

// The host decides it for everyone.
struct Sky {
    Weather weather;  // clear
    float sun_height = 45;  // degrees above the horizon
    float day_minutes = 0;  // how long a day with its night takes in the race; 0: the sun stands still
    bool sun_rises = false;  // it is before noon
    float weather_minutes = 0;  // after so many another of weatherKinds() comes; 0: it stays
    std::uint32_t weather_seed = 0;  // which ones
    bool operator==(const Sky&) const = default;
};

// The switches for the lights of everything but the riders' bikes. They are on, but only seen when it is dark, so they come
// and go with the light by themselves. A mod can switch them off. A single thing can have LightRules of its own.
struct RoadLights {
    bool vehicles = true;
    bool street_lamps = true;  // and whatever else stands beside the roads, but for the signals
    bool windows = true;       // of the buildings
    bool operator==(const RoadLights&) const = default;
};

// What a script or the host asked for. It waits for the end of the step, because whoever asked may
// still be using the race.
struct RaceRequest {
    std::optional<TextId> change_to;  // a track; nothing: leave the race
};

// How fast steering, throttle and heading follow the player. In the original they go a fixed part of the way in each step,
// so the more steps, the quicker. QUICK: as with 60 steps a second at any rate. All else stays the original's.
enum class Handling : std::uint8_t { ORIGINAL, QUICK };
constexpr int HANDLING_COUNT = 2;

enum class GameMode : std::uint8_t { THRASH, ONE_LAP, THREE_LAPS, SEVEN_LAPS, PED_HUNT, DEATHMATCH, TAG, COP, FREE_ROAM };
constexpr int GAME_MODE_COUNT = 9;

// Whom the computer brings to a race. The original's single races: 4, 7 or 10 of them ("few", "some", "lots").
struct ComputerRiders {
    int count = 0;
    float skill = 0.5f;  // how good most of them are: from 0, the original's "easiest", to 1, its "toughest"
    float aggression = 1;  // how much more often than in the original they hit and kick; see AGGRESSIONS
    bool operator==(const ComputerRiders&) const = default;
};
constexpr int MOST_COMPUTER_RIDERS = 200;
constexpr float FIERCEST = 10;

// What one can choose for them. Only the usual one is the original's.
struct Aggression {
    const char* name_key;
    float factor;
};
inline constexpr Aggression AGGRESSIONS[] = {{"race.aggression.peaceful", 0}, {"race.aggression.calm", 0.5f}, {"race.aggression.usual", 1}, {"race.aggression.angry", 2}, {"race.aggression.furious", 4}};

// The police that the computer brings. The first two are the race's choice: the original's are in settings/race_choices.hpp. The others
// are its own numbers. How hard somebody chases is in who they are: RiderCharacter.
struct PoliceRules {
    int most_riders = 0;      // on the road at once; without any only the cars come
    float per_km = 0;         // how many come in a race for each kilometre of the track, and so many more vehicles
    float ahead = 333;        // so many metres before the leading player they wait
    float back_after = 5;     // so many seconds after a crash the same one can come again
    float chase_seconds = 0;  // then they give up; 0: never
    int most_cars = 3;        // that chase, at once
    float car_share = 0.25f;  // so many police cars there are for each of per_km
    float car_chase_seconds = 60;
    float car_speed = 50;     // as they chase
    bool operator==(const PoliceRules&) const = default;
};
constexpr int MOST_POLICE_RIDERS = 50;

struct RaceRules {
    GameMode mode = GameMode::THRASH;
    RaceLevel level = RaceLevel::LEVEL_1;
    // Races of two and more players: whoever is more than 500 m behind the first of them is brought back near him.
    // Not on circuits. The original always does it.
    bool catches_up = true;
    // The same for the whole race and on every PC. It isn't only a matter of smoothness: much in the original happens once a
    // step, however long that is. The fewer steps, the higher its bikes jump, and the wilder they crash. The N64 had no
    // fixed rate; 25 gives its jumps.
    int steps_per_second = 25;
    Handling handling = Handling::ORIGINAL;
    // Not the original's maths: bikes leave the ground, and tires catch, about as they do with 25 steps a second. For races
    // with 60, where they hardly would.
    bool has_n64_jumps = false;
    // Not the original's maths either: a wheelie that is held too long throws the rider off about as surely as with that
    // many steps a second, if the race has fewer. 0: as the race's own steps do it. See HandlingRates::wheelie_tip.
    int wheelie_steps = 0;
    // Everybody hits as if they had picked that up. In the mode TAG it is QUAD_DAMAGE at least.
    PowerUp everybodys_power = PowerUp::NONE;
    // Online: everybody has his own row of random numbers. A PC that rides ahead of the news from the others then still
    // rolls the same dice for its own riders as the host. In the original all share World::random.
    bool has_own_randoms = false;
    ComputerRiders computer_riders;  // for addComputerRiders()
    // How many come in a race, for each kilometre of the track. The original's choices are in settings/race_choices.hpp.
    float vehicles_per_km = 0;
    float people_per_km = 0;
    PoliceRules police;
    bool traffic_minds_riders = false;  // see MindsRiders. For mods: the original's drives into whoever stands there
    bool has_bananas = true;  // among the things to pick up
    bool is_big_game = false;  // it is one of the Big Game's races; for mods
    // Once every player is wrecked or busted the others ride on, and the players watch them. The original's race ends then.
    bool goes_on_without_players = false;
    // Which vehicles will come, and where, is certain from the beginning, so that a player can see them stand there: plannedVehicles().
    // The original only decides it as each one comes, with numbers from World::random.
    bool has_planned_vehicles = false;
    // World::sky begins with these: by day as in the original, and below 0 it is night.
    float sun_height = 45;
    float day_minutes = 0;
    Weather weather;
    float weather_minutes = 0;
    std::uint32_t weather_seed = 0;

    float stepSeconds() const { return 1.0f / static_cast<float>(steps_per_second); }
};

struct World {
    Content content;
    TextId track;
    RaceRules rules;
    OriginalBugs bugs = OriginalBugs::defaults(BugScope::IN_RACE);  // the host's choice
    bool is_running = false;
    std::uint32_t step = 0;  // steps done since the race began
    // The same for the part of the race that runs now, the countdown or the race itself.
    float phase_seconds = 0;
    std::uint32_t phase_steps = 0;
    // How fast time goes by, for slow motion: the same steps, only sooner or later one after the other. 1 is as usual.
    float time_speed = 1;
    SlotList<Rider> riders;
    SlotList<Vehicle> vehicles;
    SlotList<Person> people;
    RaceState race;
    std::vector<PlacedObject> placed_objects;
    SlotList<MovingObject> objects;  // only from mods
    // What stood beside the roads from the start and is gone for this race, as a mod took it: numbers in RoadThings::standing, the
    // smallest first. Nobody sees it or hits it there any more.
    std::vector<std::uint32_t> taken_things;
    Sky sky;
    RoadLights road_lights;
    Signals signals;
    Cues cues;
    std::map<TextId, SharedValue> shared_values;
    std::optional<RaceRequest> request;
    ScriptZones script_zones;
    Random random;

    // From one step to the next on the clock on the wall. In the race itself it is always rules.stepSeconds().
    float realStepSeconds() const { return rules.stepSeconds() / time_speed; }
};
constexpr float SLOWEST_TIME = 0.05f, FASTEST_TIME = 4;  // World::time_speed

// Starts a race on that track with nobody in it yet. False if there is no such track.
bool startRace(World& world, const TextId& track);

// Adds a rider behind the others. Nobody, if there is no such bike.
RiderId addRider(World& world, const std::string& name, const TextId& bike, RiderControl control);

// His bike's health, 0 to 100, whatever that bike can take: without any left his next crash is his last. Counts from
// the first step on, which gives everybody his bike.
float healthOf(const Rider& rider);
void setHealth(Rider& rider, float health);
void addDamage(Rider& rider, float amount);

// Ends or changes the race if somebody asked for it. Call it between steps. True if it did; every
// RiderId from before is then gone.
bool applyRaceRequest(World& world);
