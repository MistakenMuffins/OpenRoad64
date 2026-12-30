// The sounds of a race, one function each, as in the decomp's src/audio/sfx.c, sound_event.c and sound_util.c: which one of
// several, how loud, how high, how often at most, and what stops when. tests/original/race_sounds_test.cpp compares them with
// the original's machine code.
//
//     RaceSfx sfx(player, seed);
//     sfx.world = &world;                   // before each call: the race as it is now
//     sfx.listeners = {the first player's rider, ...};
//     RR_sfxCrash(sfx, rider, impulse);
//
// They look at the race, but change nothing in it, and have random numbers of their own. RaceSounds (race_sounds.hpp) decides
// when to call them.
//
// The volumes are worked out here, by the original's rules. What isn't a listener's own also gets its place, so that it comes
// from there; the original has everything in the middle.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <variant>
#include <vector>

#include "audio/sound_lists.hpp"
#include "audio/sound_player.hpp"
#include "game/core/enum_array.hpp"
#include "game/physics/ride.hpp"
#include "game/world.hpp"

// What each rider has one sound of at a time.
enum class SfxKind : std::uint8_t {
    // These last as long as they are asked for in each step.
    ENGINE,
    SKID,
    SCRAPE,
    ROLL,
    // Of these there is one in so many seconds.
    CRASH,
    LAND,
    PROP,  // a person beside the road
    BIKES,
    RIDER,
    SHOUT,  // of a player who is the police
    CRY,    // in a mod's voice
};
constexpr std::size_t SFX_KIND_COUNT = 11;
constexpr std::size_t LASTING_SFX_COUNT = 4;

struct SfxSlot {
    SoundId handle = NO_SOUND;
    std::optional<SoundNumber> sound;
    float time = -1;          // on RaceSfx::clock, when it began
    std::uint32_t frame = 0;  // the last one in which it was wanted
};

struct VehicleSfx {
    SoundId handle = NO_SOUND;  // its engine, or in the traffic its siren
    std::optional<SoundNumber> sound;
    bool has_passed = false;  // that is heard once
    std::uint32_t frame = 0;  // the last one in which the vehicle was there

    // Only what mods do needs these: a horn, and what a free one has besides its engine.
    SoundId horn = NO_SOUND;
    SoundId siren = NO_SOUND;
    SoundId skid = NO_SOUND;
    float crash_time = -1;  // on RaceSfx::clock
    float throttle = 0;     // follows the pedal: an engine takes a moment
    bool was_free = false;  // a step ago
};

// Of a rider who isn't a listener.
struct OtherEngine {
    float level = 0;  // from 0 to 1: fades in and out as others are nearer
    bool has_passed = false;  // that is heard once
};

// Whose sound it is: the sound moves with them.
using SfxSource = std::variant<std::monostate, RiderId, VehicleId>;

struct RaceSfx {
    RaceSfx(SoundPlayer& sound_player, std::uint32_t seed) : player(&sound_player), picker(seed) { picker.useAdded(sound_player.added()); }

    // --- What the functions look at ---
    SoundPlayer* player;  // never null
    const World* world = nullptr;
    std::vector<RiderId> listeners;  // the players' riders at this PC, or whom they watch
    OriginalBugs bugs = OriginalBugs::defaults(BugScope::LOOK_ONLY);
    bool varies = false;  // sounds that come again and again are each a little different; off: as in the original
    float clock = 100;    // g_clock: seconds. Not from 0, as some things wait for a while after the last time
    std::uint32_t frame = 0;  // g_frame_count: here it counts steps
    float phase_seconds = 0;  // g_state_time

    // --- What goes on from one step to the next ---
    SoundPicker picker;
    std::map<std::uint64_t, EnumArray<SfxSlot, SfxKind, SFX_KIND_COUNT>> riders;  // by keyOf()
    std::map<std::uint64_t, VehicleSfx> vehicles;
    std::map<std::uint64_t, OtherEngine> other_engines;  // of the riders near by
    SfxSlot siren;       // one for all police bikes: the loudest
    SfxSlot cop_shout;   // and one policeman at a time
    float siren_volume = 0;
    // Who makes the sounds that play now, for their places.
    struct Playing {
        SoundId id;
        SfxSource source;
    };
    std::vector<Playing> playing;

    template <typename T>
    static std::uint64_t keyOf(Id<T> id) { return std::uint64_t(id.generation) << 32 | id.index; }
    EnumArray<SfxSlot, SfxKind, SFX_KIND_COUNT>& slotsOf(RiderId rider) { return riders[keyOf(rider)]; }
    bool isListener(RiderId rider) const;
};

// --- Lasting sounds, called in each step as long as they are to go on. False: nothing is to be heard ---

bool RR_sfxEngine(RaceSfx& sfx, const Rider& rider);
// Not in the original: the engines of all others together, once in each step.
void sfxOtherEngines(RaceSfx& sfx);
bool RR_sfxSkid(RaceSfx& sfx, const Rider& rider);
bool RR_sfxRoll(RaceSfx& sfx, const Rider& rider);
bool RR_sfxScrape(RaceSfx& sfx, const Rider& rider);
void RR_sfxSiren(RaceSfx& sfx, const Rider& rider);
bool RR_sfxTraffic(RaceSfx& sfx, VehicleId id, const Vehicle& vehicle);
// The same for a free one: engine, siren and tires.
void sfxFreeCar(RaceSfx& sfx, VehicleId id, const Vehicle& vehicle);
// A free one hits something, another vehicle or the ground: VEHICLE_HIT_THING, VEHICLES_CRASH or VEHICLE_LANDS. What a rider hits is
// heard by RR_sfxCrash, as in the traffic.
void sfxVehicleCrash(RaceSfx& sfx, const RideEvent& event);
// Of any vehicle, as long as it honks.
void sfxHorn(RaceSfx& sfx, VehicleId id, const Vehicle& vehicle);
void stopVehicle(RaceSfx& sfx, VehicleSfx& sounds);
// All of a rider's, once in each step.
void RR_bikeSoundsUpdate(RaceSfx& sfx, const Rider& rider);
// The second half of that: stops what nobody has asked for since the step before the last.
void stopUnwanted(RaceSfx& sfx, EnumArray<SfxSlot, SfxKind, SFX_KIND_COUNT>& slots);
void stopUnwantedSiren(RaceSfx& sfx);

// --- Crashes and bumps. hit: how hard ---

bool RR_sfxCrash(RaceSfx& sfx, const Rider& rider, float hit);  // also RR_sfxCrashWall and RR_sfxCrashScenery, which are the same
// ground: under the middle of the bike when it happened; water has sounds of its own.
void RR_sfxWheelsLand(RaceSfx& sfx, const Rider& rider, float hit, Surface ground);
void RR_sfxBikeHitGround(RaceSfx& sfx, const Rider& rider, float hit, Surface ground);
void RR_sfxBikesBump(RaceSfx& sfx, const Rider& a, const Rider& b, float hit);
bool RR_sfxBikeHitProp(RaceSfx& sfx, const Rider& rider, float hit);  // a person beside the road
void RR_sfxCowHit(RaceSfx& sfx, const Rider& rider, float hit);
void RR_sfxHorseHit(RaceSfx& sfx, const Rider& rider, float hit);
void RR_sfxWheelJam(RaceSfx& sfx, const Rider& attacker, const Rider& victim);
void RR_sfxRiderImpact(RaceSfx& sfx, const Rider& rider, float hit);  // their body, not the bike

// --- Fights ---

void RR_sfxWeaponSelect(RaceSfx& sfx, Weapon weapon);
enum class WeaponGet { FOUND, UNUSED, STOLEN };
void RR_sfxWeaponGet(RaceSfx& sfx, WeaponGet kind, const Rider& rider);
void RR_sfxAttackSwing(RaceSfx& sfx, const Rider& rider, AttackMove move, Weapon weapon);
void RR_sfxRiderStruck(RaceSfx& sfx, const Rider& attacker, const Rider& rider, AttackMove move, bool knocks_out);
void RR_sfxBikeStruck(RaceSfx& sfx, const Rider& attacker, const Rider& rider);
void RR_sfxPropStruck(RaceSfx& sfx, const Rider& attacker);  // a person beside the road

// --- Police ---

void RR_sfxPlayerCopShout(RaceSfx& sfx, const Rider& rider);
void RR_sfxCopShout(RaceSfx& sfx, const Rider& rider);
void RR_sfxCopShoutStop(RaceSfx& sfx, const Rider& attacker, const Rider& rider);

// --- The end of the race and the statistics after it: always in the middle ---

enum class CopPicture { NONE, MALE, FEMALE };  // who is shown
void RR_sfxNotice(RaceSfx& sfx);
void RR_sfxRaceWon(RaceSfx& sfx);
void RR_sfxRaceQualified(RaceSfx& sfx);
void RR_sfxRaceLost(RaceSfx& sfx);
void RR_sfxBusted(RaceSfx& sfx, CopPicture kind);
void RR_sfxWrecked(RaceSfx& sfx);
void RR_sfxGameOver(RaceSfx& sfx);
void RR_sfxStatBatteries(RaceSfx& sfx);
void RR_sfxStatAccidents(RaceSfx& sfx);
void RR_sfxStatHitAndRuns(RaceSfx& sfx);
void RR_sfxStatResisted(RaceSfx& sfx);
void RR_sfxStatAssaulted(RaceSfx& sfx);
void RR_sfxStatMostWanted(RaceSfx& sfx);
void RR_sfxStatPunchingBag(RaceSfx& sfx);
void RR_sfxStatWeapons(RaceSfx& sfx);
void RR_sfxStatCageRattler(RaceSfx& sfx);
void RR_sfxStatLightningRod(RaceSfx& sfx);

// Whether the last one of this kind was more than `gap` seconds ago; then its time begins anew.
bool RR_racerSoundReady(RaceSfx& sfx, RiderId rider, SfxKind kind, float gap);
