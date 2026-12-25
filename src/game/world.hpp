// The race itself. Everything that decides a race is in one World, which is passed to the functions
// that need it. Nothing here knows about networks, windows or the time of day outside the game, so
// a player's PC can re-run a few steps, and a test can run two races side by side.
//
// So that a copy of the World is the whole race, also for save states later:
//   - whatever carries over from one step to the next is in here, never in a global or a static;
//   - things refer to each other by ID, never by pointer;
//   - random numbers that change the race come from World::random. Sounds and particles have their own.
#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/slot_list.hpp"
#include "core/text_id.hpp"
#include "game/core/random.hpp"
#include "game/core/vec.hpp"
#include "game/original_bugs.hpp"
#include "game/physics/bike.hpp"
#include "game/physics/rider_body.hpp"
#include "game/physics/tuning.hpp"
#include "game/placed_object.hpp"
#include "game/race/gang.hpp"
#include "game/race/grudges.hpp"
#include "game/race/standing.hpp"
#include "game/rider_id.hpp"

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

struct TrackKind {
    std::string name_key;
    std::shared_ptr<const TrackPath> path = nullptr;  // from buildTrackPath; without it nobody finds his way
};

struct Content {
    ContentList<BikeKind> bikes;
    ContentList<TrackKind> tracks;
    RideTuning ride_tuning;
};

// --- The race ---

enum class RiderControl : std::uint8_t { PLAYER, COMPUTER };
enum class Weather : std::uint8_t { CLEAR, RAIN, SNOW };

// How many there are, for checking what comes from other PCs. Scripts need the names of new values too.
constexpr int RIDER_CONTROL_COUNT = 2;
constexpr int WEATHER_COUNT = 3;

// What a rider can hold down. The original's buttons, except the throttle.
enum class RideButton : std::uint8_t {
    BRAKE,
    WHEELIE,
    TAUNT,  // also: stay down longer after a crash
    NEXT_WEAPON,
    PUNCH,
    BACKHAND,  // with PUNCH: the weapon goes into the front wheel of the other bike
    KICK,
};
constexpr int RIDE_BUTTON_COUNT = 7;

// Some of them at once.
class RideButtons {
public:
    constexpr RideButtons() = default;  // none
    constexpr RideButtons(std::initializer_list<RideButton> buttons) {
        for (const RideButton button : buttons) {
            set(button, true);
        }
    }
    // From another PC, which may have sent anything.
    static constexpr RideButtons fromBits(std::uint8_t bits) {
        RideButtons buttons;
        buttons.m_bits = bits & ALL;
        return buttons;
    }

    constexpr bool has(RideButton button) const { return (m_bits & bitOf(button)) != 0; }
    constexpr void set(RideButton button, bool is_held) {
        m_bits = static_cast<std::uint8_t>(is_held ? m_bits | bitOf(button) : m_bits & ~bitOf(button));
    }
    constexpr std::uint8_t bits() const { return m_bits; }
    constexpr RideButtons operator&(RideButtons other) const { return fromBits(m_bits & other.m_bits); }  // in both
    constexpr RideButtons operator^(RideButtons other) const { return fromBits(m_bits ^ other.m_bits); }  // in one of them
    constexpr bool operator==(const RideButtons&) const = default;

private:
    static constexpr std::uint8_t ALL = (1 << RIDE_BUTTON_COUNT) - 1;
    static constexpr std::uint8_t bitOf(RideButton button) { return static_cast<std::uint8_t>(1 << static_cast<int>(button)); }

    std::uint8_t m_bits = 0;
};

// What a player does in one step, from any device or over the network.
// `steer` and `pitch` count like the N64's stick: up to 5 is nothing, from 55 on it is full, and the
// stick itself went to about 80. Whoever reads a gamepad makes 80 of its full way.
struct RiderInput {
    std::int8_t steer = 0;      // -127 left to 127 right
    std::int8_t pitch = 0;      // -127 stick pulled down to 127 up; turns the bike in the air
    std::uint8_t throttle = 0;  // 255 is full, which was all that the N64's button could do
    RideButtons buttons = {};
    bool operator==(const RiderInput&) const = default;
};

// What may still be controlled when a rider doesn't just race: see bike_controls.hpp.
enum class ControlsFilter : std::uint8_t { NONE, NO_CONTROLS, AT_START, ROLL_OUT, WAIT_FOR_LEADER };

// How he looks. The bike decides whether he sits as on a sports bike or a cruiser.
struct RiderFigure {
    bool is_woman = false;
    int skin = 0;  // the clothes, 0 to 67: see UploadedAssets::skins. race_view/figures.hpp has the original's
    bool operator==(const RiderFigure&) const = default;
};

struct Rider {
    std::string name;
    TextId bike;
    RiderFigure figure;
    RiderControl control = RiderControl::COMPUTER;
    std::uint32_t player = 0;  // online: whose rider he is, also while the computer rides for him; 0: nobody's
    std::uint32_t finish_step = 0;  // 0 while still racing
    std::uint32_t place = 0;        // from 1
    int finish_pose = -1;           // how he celebrates, 0 to 5; -1: not at all
    bool is_out = false;            // of the race: busted or wrecked
    std::uint32_t score = 0;
    int order = 0;  // how many are ahead of him now, the police included
    bool is_active = true;  // false: a policeman who isn't out yet; nothing moves or touches him

    // The real ride. Everybody has a body from the start, but it only counts off the bike.
    Bike machine;  // `bike` is the name of its kind
    RiderBody body;
    RideButtons buttons_before;  // what the player held in the last step
    ControlsFilter controls_filter = ControlsFilter::NONE;
    RacerInfo info;  // how he stands in the race
    PathPos path;    // and where he is beside the track's path
    Gang gang = Gang::UNKNOWN;
    Weapon first_weapon = Weapon::NONE;  // that he brings to the race; NONE: what the level and the mode give everybody
    Deeds deeds;     // what he did to the others
    Random random;   // his own row, see RaceRules::has_own_randoms
};

// The sky can change the race, such as a wet road, so the host decides it for everyone.
struct Sky {
    Weather weather = Weather::CLEAR;
    float sun_height = 45;  // degrees above the horizon
    bool operator==(const Sky&) const = default;
};

// A value that a mod shares with all players, named "my_mod:laps_left".
using SharedValue = std::variant<bool, double, std::string>;

// What a script or the host asked for. It waits for the end of the step, because whoever asked may
// still be using the race.
struct RaceRequest {
    std::optional<TextId> change_to;  // a track; nothing: leave the race
};

// How fast steering, throttle and heading follow the player. In the original they go a fixed part of the way in each step,
// so the more steps, the quicker. QUICK: as with 60 steps a second at any rate. All else stays the original's.
enum class Handling : std::uint8_t { ORIGINAL, QUICK };
constexpr int HANDLING_COUNT = 2;

enum class GameMode : std::uint8_t { THRASH, ONE_LAP, THREE_LAPS, SEVEN_LAPS, PED_HUNT, DEATHMATCH, TAG, COP };
constexpr int GAME_MODE_COUNT = 8;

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
    SlotList<Rider> riders;
    RaceState race;
    std::vector<PlacedObject> placed_objects;
    Sky sky;
    std::map<TextId, SharedValue> shared_values;
    std::optional<RaceRequest> request;
    Random random;
};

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
