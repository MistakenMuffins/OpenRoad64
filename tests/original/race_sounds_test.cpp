// Compares what is asked for in a race, sound by sound, with the original's machine code: which one, how loud, how high, how
// important, how much later, and what stops.
//
//   - Calls: every function of sfx.hpp some hundred times, in races where nearly everything is changed at random before each
//     call: places, speeds, engines, surfaces, moves, weapons, characters, bikes. Both have the same random numbers. Every bit
//     has to be the same.
//   - Races: ours gets the original's race before each frame, does that step, and RaceSounds has its events. The original's
//     sounds have a row of random numbers of their own here, so the races are those that ours rides.
//
// Allowed in the races, because the original works out its sounds in the middle of a step, and we at its end:
// - A sound of somebody else can be up to MOST_VOLUME louder or quieter: they, or the player, have moved by one step.
// - So one that is hardly loud enough to be heard at all may be missing on one side, and any of the others' in a step in which
//   somebody is put back on the road: at its end they are elsewhere.
// - How much a tire slides is worked out in the middle of a step: the original hears it at once, ours at its end. So skids are
//   one step late, and one in some hundred that is over within that step isn't heard: at most 1 in 2 * RARE of all, and 2 in RARE in one race.
// - A vehicle that has to brake or can go again does so at the end of a step, where ours hears it already, the original in the
//   next one. So its sound may begin one step earlier: at most in one step of RARE.
// - In a step in which a policeman shouts, another sound of the same kind: the random numbers are taken in another order.
// Never compared: what a policeman shouts who isn't one (the original asks for a sound that it doesn't have, ours for none).
// People and policemen on bikes are in the races, too. In the calls all sounds that are ours on purpose are off: variety, and what the switches of the original's bugs do.
//
//     race_sounds_test [calls|races]
#include <algorithm>
#include <atomic>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../check_test.hpp"
#include "assets/ride_tuning.hpp"
#include "calls.hpp"
#include "game/core/float_mode.hpp"
#include "game/physics/bike_controls.hpp"
#include "game/race/race.hpp"
#include "game/race/race_step.hpp"
#include "game/traffic/traffic.hpp"
#include "layout.hpp"
#include "lively_driver.hpp"
#include "original_constants.hpp"
#include "race_sound/engine_sfx.hpp"
#include "race_sound/race_sounds.hpp"

namespace {

constexpr int THREADS = 8;
constexpr int FIRST_HANDLE = 1000;  // songs have others
constexpr int RARE = 50;  // one in so many
constexpr int NO_NUMBER = -1;       // for a sound: stop all
constexpr int SLOTS_OF_POLICE = 0;  // the first racer has them

struct Asked {
    enum class What { PLAY, LATER, VOLUME, PITCH, STOP, STOP_ALL } what;
    int sound = NO_NUMBER;
    int volume = 0;
    float pitch = 0;
    int importance = 0;
    float delay = 0;
    int handle = 0;
    std::uint32_t frame = 0;
    bool is_lasting = false;  // asked for by RR_bikeSoundsUpdate
};

std::string describe(const Asked& asked) {
    constexpr const char* NAMES[] = {"play", "later", "volume", "pitch", "stop", "stop all"};
    const std::string name = asked.sound == NO_NUMBER ? "" : baseId(static_cast<SoundNumber>(asked.sound)).text();
    return std::format("{} {} volume {} pitch {} importance {} delay {:.3f}", NAMES[static_cast<int>(asked.what)], name, asked.volume, asked.pitch, asked.importance, asked.delay);
}

// Stands in for the music library and for our mixer: remembers what is asked for, and what plays by then.
class Voices {
public:
    int play(int sound, int volume, int importance, std::uint32_t frame) {
        const int handle = FIRST_HANDLE + m_count++;
        m_playing[handle] = {sound, importance, frame};
        add({.what = Asked::What::PLAY, .sound = sound, .volume = volume, .importance = importance, .handle = handle, .frame = frame});
        return handle;
    }
    void later(int sound, int volume, float pitch, int importance, float delay, std::uint32_t frame) {
        add({.what = sound == NO_NUMBER ? Asked::What::STOP_ALL : Asked::What::LATER, .sound = sound, .volume = sound == NO_NUMBER ? 0 : volume, .pitch = pitch,
             .importance = sound == NO_NUMBER ? 0 : importance, .delay = delay, .frame = frame});
    }
    void change(Asked::What what, int handle, int volume, float pitch, std::uint32_t frame) {
        if (!isPlaying(handle, frame)) {
            return;
        }
        const auto found = m_playing.find(handle);
        // What is set right after the start belongs to it.
        const bool is_start = !asked.empty() && asked.back().what == Asked::What::PLAY && asked.back().handle == handle;
        if (is_start && what == Asked::What::VOLUME) {
            asked.back().volume = volume;
        } else if (is_start && what == Asked::What::PITCH) {
            asked.back().pitch = pitch;
        } else {
            add({.what = what, .sound = found->second.sound, .volume = volume, .pitch = pitch, .importance = found->second.importance, .handle = handle, .frame = frame});
        }
        if (what == Asked::What::STOP) {
            m_playing.erase(found);
        }
    }
    void stopAll(std::uint32_t frame) {
        m_playing.clear();
        add({.what = Asked::What::STOP_ALL, .frame = frame});
    }
    // Recordings are over after a second here. Those with a loop go on.
    bool isPlaying(int handle, std::uint32_t frame) const {
        constexpr std::uint32_t LENGTH = 30;
        const auto found = m_playing.find(handle);
        if (found == m_playing.end()) {
            return false;
        }
        const int sound = found->second.sound;
        const bool has_loop = sound == SOUND_SKID || sound == SOUND_SLIDE || sound == SOUND_SLIDE_OFF_ROAD || (sound >= SOUND_ENGINE_1_RUN && sound <= SOUND_ENGINE_0_IDLE);
        return has_loop || frame <= found->second.frame + LENGTH;
    }
    void endOne(int number) {
        if (!m_playing.empty()) {
            m_playing.erase(std::next(m_playing.begin(), number % static_cast<int>(m_playing.size())));
        }
    }
    std::vector<int> playing() const {
        std::vector<int> handles;
        for (const auto& [handle, voice] : m_playing) {
            handles.push_back(handle);
        }
        return handles;
    }

    std::vector<Asked> asked;
    bool is_lasting = false;

private:
    struct Voice {
        int sound;
        int importance;
        std::uint32_t frame;
    };
    void add(Asked now) {
        now.is_lasting = is_lasting;
        asked.push_back(now);
    }
    std::map<int, Voice> m_playing;
    int m_count = 0;
};

class Recorder : public SoundPlayer {
public:
    SoundId play(SoundNumber sound, const PlayOptions& options) override {
        const int volume = static_cast<int>(options.volume);
        if (options.delay > 0) {
            voices.later(sound, volume, options.pitch, options.importance, static_cast<float>(options.delay), frame());
            return SoundId(1);
        }
        const int handle = voices.play(sound, volume, options.importance, frame());
        if (options.pitch != 0) {
            voices.change(Asked::What::PITCH, handle, 0, options.pitch, frame());
        }
        return SoundId(static_cast<std::uint64_t>(handle));
    }
    bool isPlaying(SoundId id) const override { return voices.isPlaying(numberOf(id), frame()); }
    void stop(SoundId id) override { voices.change(Asked::What::STOP, numberOf(id), 0, 0, frame()); }
    void stopEffects(double delay) override { delay > 0 ? voices.later(NO_NUMBER, 0, 0, 0, static_cast<float>(delay), frame()) : voices.stopAll(frame()); }
    void setVolume(SoundId id, float volume) override { voices.change(Asked::What::VOLUME, numberOf(id), static_cast<int>(volume), 0, frame()); }
    void setPitch(SoundId id, float semitones) override { voices.change(Asked::What::PITCH, numberOf(id), 0, semitones, frame()); }
    void setPlace(SoundId, const std::optional<Vec3f>&) override {}

    Voices voices;
    const RaceSfx* sfx = nullptr;
    // The sounds' random numbers when the first of a frame was asked for. The player's come first, so before those of the police.
    mutable u32 seed_at_frame = 0;

private:
    static int numberOf(SoundId id) { return static_cast<int>(static_cast<std::uint64_t>(id)); }
    std::uint32_t frame() const {
        if (sfx == nullptr) {
            return 0;
        }
        if (sfx->frame != m_frame) {
            m_frame = sfx->frame;
            seed_at_frame = sfx->picker.random().seed;
        }
        return sfx->frame;
    }
    mutable std::uint32_t m_frame = 0;
};

// The original's calls of its music library.
class OriginalVoices {
public:
    OriginalVoices(Console& console, GameMemory& memory) : m_cpu(console.cpu), m_frame_count(memory.global("g_frame_count")), m_clock(memory.global("g_clock")) {
        const auto hook = [&](const char* name, std::function<u32()> function) {
            m_cpu.setHook(memory.global(name), [this, function = std::move(function)] { m_cpu.returnFromHook(function()); });
        };
        hook("MusStartEffect2", [this] {
            if (m_is_due) {
                return 0u;  // it was asked for before
            }
            const int sound = static_cast<s32>(m_cpu.arg(0));
            if (sound < 0) {
                return ~0u;  // a policeman's shout from somebody who isn't one: only in our calls
            }
            return static_cast<u32>(voices.play(sound, static_cast<s32>(m_cpu.arg(1)), importanceOf(m_cpu.arg(4)), frame()));
        });
        hook("MusHandleSetVolume", [this] { voices.change(Asked::What::VOLUME, static_cast<s32>(m_cpu.arg(0)), static_cast<s32>(m_cpu.arg(1)), 0, frame()); return 1u; });
        hook("MusHandleSetFreqOffset", [this] { voices.change(Asked::What::PITCH, static_cast<s32>(m_cpu.arg(0)), 0, std::bit_cast<f32>(m_cpu.arg(1)), frame()); return 1u; });
        hook("MusHandleStop", [this] { voices.change(Asked::What::STOP, static_cast<s32>(m_cpu.arg(0)), 0, 0, frame()); return 1u; });
        hook("MusHandleAsk", [this] {
            const int handle = static_cast<s32>(m_cpu.arg(0));
            return voices.isPlaying(handle, frame()) || (handle >= 0 && handle < FIRST_HANDLE) ? 1u : 0u;  // a song plays for ever
        });
        hook("MusStop", [this] {
            constexpr u32 EFFECTS = 1;
            if ((m_cpu.arg(0) & EFFECTS) != 0 && !m_is_due) {
                voices.stopAll(frame());
            }
            return 1u;
        });
        m_cpu.setProbe(memory.global("RR_soundEventInsert"), [this] {
            const u32 event = m_cpu.arg(0);
            const int sound = static_cast<s32>(m_cpu.read32(event + at::SoundEvent::sound.offset));
            voices.later(sound < 0 ? NO_NUMBER : sound, static_cast<s32>(m_cpu.read32(event + at::SoundEvent::vol.offset)), m_cpu.readFloat(event + at::SoundEvent::freq.offset),
                         importanceOf(m_cpu.read32(event + at::SoundEvent::priority.offset)), m_cpu.readFloat(event + at::SoundEvent::time.offset) - clock(), frame());
        });
        const u32 run = memory.global("RR_soundEventRun");
        m_cpu.setWrapper(run, [this, &console, run] {
            m_is_due = true;
            console.runWrapped(run);
            m_is_due = false;
        });
    }

    u32 frame() { return m_cpu.read32(m_frame_count); }
    float clock() { return m_cpu.readFloat(m_clock); }
    void setFrame(u32 frame) { m_cpu.write32(m_frame_count, frame); }
    void setClock(float clock) { m_cpu.writeFloat(m_clock, clock); }

    Voices voices;

private:
    static int importanceOf(u32 priority) { return static_cast<s32>(priority) == SOUND_PRIORITY_OTHER ? IMPORTANCE_OTHERS : IMPORTANCE_PLAYER; }

    Cpu& m_cpu;
    u32 m_frame_count, m_clock;
    bool m_is_due = false;
};

std::mutex s_printing;

void forEachAtOnce(std::size_t count, const std::function<void(std::size_t)>& work) {
    std::atomic<std::size_t> next = 0;
    std::vector<std::jthread> threads;
    for (std::size_t i = 0; i < std::min<std::size_t>(count, THREADS); i++) {
        threads.emplace_back([&] {
            for (std::size_t number = next++; number < count; number = next++) {
                work(number);
            }
        });
    }
}

// The original keeps a rider's looks beside what we compare in other tests.
void readFigures(Cpu& cpu, const GameMemory& memory, World& world) {
    for (auto [id, rider] : world.riders) {
        rider.figure = originalFigure(static_cast<int>(cpu.read32(memory.racerAddress(static_cast<int>(id.index)) + at::Racer::skin.offset)));
    }
}

// --- Calls ---

struct Scene {
    Rider* a = nullptr;
    Rider* b = nullptr;
    u32 bike_a = 0, bike_b = 0, rider_a = 0, rider_b = 0;
    float hit = 0;
    AttackMove move = AttackMove::NONE;  // of a
    Weapon weapon = Weapon::NONE;
    u32 traffic = 0;
    VehicleId vehicle;
};

struct SfxCheck {
    const char* function;
    std::function<void(Console&, const Scene&)> original;
    std::function<void(RaceSfx&, const Scene&)> ours;
};

template <typename Function>
SfxCheck withHit(const char* name, Function function) {
    return {name, [name](Console& console, const Scene& scene) { console.callInt(name, scene.bike_a, scene.hit); }, [function](RaceSfx& sfx, const Scene& scene) { function(sfx, *scene.a, scene.hit); }};
}
template <typename Function>
SfxCheck withBike(const char* name, Function function) {
    return {name, [name](Console& console, const Scene& scene) { console.callInt(name, scene.bike_a); }, [function](RaceSfx& sfx, const Scene& scene) { function(sfx, *scene.a); }};
}
SfxCheck withNothing(const char* name, void (*function)(RaceSfx&)) {
    return {name, [name](Console& console, const Scene&) { console.callInt(name); }, [function](RaceSfx& sfx, const Scene&) { function(sfx); }};
}

const std::vector<SfxCheck>& sfxChecks() {
    static const std::vector<SfxCheck> CHECKS = {
        withHit("RR_sfxCrash", RR_sfxCrash),
        withHit("RR_sfxCrashWall", RR_sfxCrash),
        withHit("RR_sfxCrashScenery", RR_sfxCrash),
        withHit("RR_sfxWheelsLand", [](RaceSfx& sfx, const Rider& rider, float hit) { RR_sfxWheelsLand(sfx, rider, hit, rider.machine.obj[BikePoint::BODY].now.surface); }),
        withHit("RR_sfxBikeHitGround", [](RaceSfx& sfx, const Rider& rider, float hit) { RR_sfxBikeHitGround(sfx, rider, hit, rider.machine.obj[BikePoint::BODY].now.surface); }),
        withHit("RR_sfxCowHit", RR_sfxCowHit),
        withHit("RR_sfxHorseHit", RR_sfxHorseHit),
        {"RR_sfxBikesBump", [](Console& console, const Scene& scene) { console.callInt("RR_sfxBikesBump", scene.bike_a, scene.bike_b, scene.hit); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxBikesBump(sfx, *scene.a, *scene.b, scene.hit); }},
        {"RR_sfxBikeHitProp", [](Console& console, const Scene& scene) { console.callInt("RR_sfxBikeHitProp", scene.bike_a, 0u, scene.hit); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxBikeHitProp(sfx, *scene.a, scene.hit); }},
        {"RR_sfxWheelJam", [](Console& console, const Scene& scene) { console.callInt("RR_sfxWheelJam", scene.bike_a, scene.bike_b); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxWheelJam(sfx, *scene.a, *scene.b); }},
        {"RR_sfxRiderImpact", [](Console& console, const Scene& scene) { console.callInt("RR_sfxRiderImpact", scene.rider_a, scene.hit); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxRiderImpact(sfx, *scene.a, scene.hit); }},
        {"RR_sfxWeaponSelect", [](Console& console, const Scene& scene) { console.callInt("RR_sfxWeaponSelect", static_cast<s32>(scene.weapon)); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxWeaponSelect(sfx, scene.weapon); }},
        {"RR_sfxWeaponGet", [](Console& console, const Scene& scene) { console.callInt("RR_sfxWeaponGet", static_cast<s32>(scene.weapon) % 3, scene.rider_a); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxWeaponGet(sfx, static_cast<WeaponGet>(static_cast<int>(scene.weapon) % 3), *scene.a); }},
        {"RR_sfxAttackSwing", [](Console& console, const Scene& scene) { console.callInt("RR_sfxAttackSwing", scene.rider_a); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxAttackSwing(sfx, *scene.a, scene.move, scene.weapon); }},
        {"RR_sfxRiderStruck", [](Console& console, const Scene& scene) { console.callInt("RR_sfxRiderStruck", scene.rider_a, scene.rider_b); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxRiderStruck(sfx, *scene.a, *scene.b, scene.move, scene.b->body.health <= 0); }},
        {"RR_sfxBikeStruck", [](Console& console, const Scene& scene) { console.callInt("RR_sfxBikeStruck", scene.rider_a, scene.bike_b); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxBikeStruck(sfx, *scene.a, *scene.b); }},
        {"RR_sfxPropStruck", [](Console& console, const Scene& scene) { console.callInt("RR_sfxPropStruck", scene.rider_a, 0u); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxPropStruck(sfx, *scene.a); }},
        {"RR_sfxPlayerCopShout", [](Console& console, const Scene& scene) { console.callInt("RR_sfxPlayerCopShout", scene.rider_a); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxPlayerCopShout(sfx, *scene.a); }},
        withBike("RR_sfxCopShout", RR_sfxCopShout),
        withBike("RR_sfxSiren", RR_sfxSiren),
        withBike("RR_sfxEngine", RR_sfxEngine),
        withBike("RR_sfxSkid", RR_sfxSkid),
        withBike("RR_sfxRoll", RR_sfxRoll),
        withBike("RR_sfxScrape", RR_sfxScrape),
        withBike("RR_bikeSoundsUpdate",
                 [](RaceSfx& sfx, const Rider& rider) {
                     RR_bikeSoundsUpdate(sfx, rider);
                     if (rider.machine.racer.index == SLOTS_OF_POLICE) {
                         stopUnwantedSiren(sfx);
                     }
                 }),
        {"RR_sfxTraffic", [](Console& console, const Scene& scene) { if (scene.traffic != 0) { console.callInt("RR_sfxTraffic", scene.traffic); } },
         [](RaceSfx& sfx, const Scene& scene) { if (scene.traffic != 0) { RR_sfxTraffic(sfx, scene.vehicle, *sfx.world->vehicles.find(scene.vehicle)); } }},
        withNothing("RR_sfxNotice", RR_sfxNotice),
        withNothing("RR_sfxRaceWon", RR_sfxRaceWon),
        withNothing("RR_sfxRaceQualified", RR_sfxRaceQualified),
        withNothing("RR_sfxRaceLost", RR_sfxRaceLost),
        {"RR_sfxBusted", [](Console& console, const Scene& scene) { console.callInt("RR_sfxBusted", static_cast<s32>(scene.weapon) % 3); },
         [](RaceSfx& sfx, const Scene& scene) { RR_sfxBusted(sfx, static_cast<CopPicture>(static_cast<int>(scene.weapon) % 3)); }},
        withNothing("RR_sfxWrecked", RR_sfxWrecked),
        withNothing("RR_sfxGameOver", RR_sfxGameOver),
        withNothing("RR_sfxStatBatteries", RR_sfxStatBatteries),
        withNothing("RR_sfxStatAccidents", RR_sfxStatAccidents),
        withNothing("RR_sfxStatHitAndRuns", RR_sfxStatHitAndRuns),
        withNothing("RR_sfxStatResisted", RR_sfxStatResisted),
        withNothing("RR_sfxStatAssaulted", RR_sfxStatAssaulted),
        withNothing("RR_sfxStatMostWanted", RR_sfxStatMostWanted),
        withNothing("RR_sfxStatPunchingBag", RR_sfxStatPunchingBag),
        withNothing("RR_sfxStatWeapons", RR_sfxStatWeapons),
        withNothing("RR_sfxStatCageRattler", RR_sfxStatCageRattler),
        withNothing("RR_sfxStatLightningRod", RR_sfxStatLightningRod),
    };
    return CHECKS;
}

struct SfxTally {
    int calls = 0, heard = 0, different = 0;
};

class CallComparer {
public:
    CallComparer(OriginalRace& race, u32 seed) : m_console(race.console()), m_cpu(m_console.cpu), m_memory(race.memory()), m_original(m_console, m_memory), m_copy(m_memory.makeCopy()), m_sfx(m_recorder, seed) {
        m_random.seed = seed;
        m_recorder.sfx = &m_sfx;
        m_original.setClock(m_sfx.clock);
        m_original.setFrame(0);
        for (int racer = 0; racer < GameMemory::MAX_RACERS; racer++) {
            if (m_memory.isRacing(racer)) {
                m_racers.push_back(racer);
            }
            if (const u32 bike = bikeOf(racer)) {
                m_console.callInt("RR_bikeSoundsReset", bike);
            }
        }
        m_sfx.frame = 10;
        m_cpu.writeFloat(m_memory.global("s_player_shout_time"), -1000);
        m_cpu.write32(m_memory.global("s_rand_seed"), seed);
        m_sfx.picker = SoundPicker(seed);
    }

    void run(int rounds, std::vector<SfxTally>& tallies) {
        const std::vector<SfxCheck>& checks = sfxChecks();
        for (int round = 0; round < rounds; round++) {
            for (std::size_t i = 0; i < checks.size(); i++) {
                compareOne(checks[i], tallies[i]);
            }
        }
    }

private:
    int chosen(int count) { return RR_randI(m_random, count); }
    float between(float from, float to) { return from + RR_randF(m_random, to - from); }
    u32 bikeOf(int racer) { return m_cpu.read32(m_memory.racerAddress(racer) + at::Racer::bike.offset); }
    u32 riderOf(int racer) { return m_cpu.read32(m_memory.racerAddress(racer) + at::Racer::rider.offset); }

    void place(u32 body, float x, float y) {
        m_cpu.writeFloat(body + at::Body::pos.offset, x);
        m_cpu.writeFloat(body + at::Body::pos.offset + 4, y);
        for (const u32 at : {at::Body::vel.offset, at::Body::vel.offset + 4}) {
            m_cpu.writeFloat(body + at, between(-50, 50));
        }
        m_cpu.writeFloat(body + at::Body::speed.offset, chosen(8) == 0 ? 0 : between(0, 60));
    }

    void changeRacer(int racer, float x, float y) {
        constexpr int BIKES[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 23, 24, 25, 26, 27, 28, 29, 30, 31, 27, 28, 29, 30, 31};
        const u32 at = m_memory.racerAddress(racer), bike = bikeOf(racer), rider = riderOf(racer);
        place(bike + at::Bike::body.offset, x, y);
        place(rider + at::Rider::body.offset, x + between(-5, 5), y + between(-5, 5));
        // Not every time, or no sound would ever go on.
        if (chosen(4) == 0) {
            m_cpu.write32(bike + at::Bike::kind.offset, static_cast<u32>(BIKES[chosen(std::size(BIKES))]));
            const u32 skin = static_cast<u32>(chosen(3) == 0 ? 40 + chosen(5) : chosen(45));
            m_cpu.write32(at + at::Racer::skin.offset, skin);
            m_cpu.write32(rider + at::Rider::character.offset, skin);
            m_cpu.write16(bike + at::Bike::obj.offset + 2 * at::Obj::SIZE + at::Obj::surface.offset, static_cast<u16>(1 + chosen(14)));
            m_cpu.write16(bike + at::Bike::tumbling.offset, static_cast<u16>(chosen(3) == 0));
            m_cpu.write32(bike + at::Bike::state.offset, static_cast<u32>(chosen(2) == 0 ? original::BIKE_STATE_RIDING : chosen(14)));
        }
        m_cpu.writeFloat(bike + at::Bike::airborne_timer.offset, chosen(2) == 0 ? 0 : between(0, 0.3f));
        m_cpu.writeFloat(bike + at::Bike::rpm.offset, chosen(3) == 0 ? between(900, 1300) : between(1000, 12000));
        m_cpu.writeFloat(bike + at::Bike::avg_rpm.offset, between(900, 12000));
        m_cpu.writeFloat(bike + at::Bike::desired_rpm.offset, chosen(3) == 0 ? 1000 : between(1000, 12000));
        for (u32 wheel = 0; wheel < 2; wheel++) {
            m_cpu.writeFloat(bike + at::Bike::wheel.offset + wheel * at::BikeWheel::SIZE + at::BikeWheel::sliding_fract.offset, chosen(3) == 0 ? 0 : between(0, 1.1f));
        }
        m_cpu.writeFloat(rider + at::Rider::health.offset, chosen(3) == 0 ? 0 : between(1, 100));
        m_cpu.write32(rider + at::Rider::weapon.offset, static_cast<u32>(1 + chosen(WEAPON_COUNT - 1)));
        m_cpu.write32(rider + at::Rider::move.offset, moveAddress(rider, 1 + chosen(ATTACK_MOVE_COUNT - 1)));
        if (const u32 cpu_state = m_cpu.read32(at + at::Racer::cpu.offset)) {
            const bool is_player = m_cpu.read16(at + at::Racer::is_cpu.offset) == 0;  // they are after nobody
            const int target = m_racers[static_cast<std::size_t>(chosen(static_cast<int>(m_racers.size())))];
            m_cpu.write32(cpu_state + at::CpuState::near_target.offset, chosen(4) == 0 || is_player ? 0 : m_memory.racerAddress(target));
        }
    }

    u32 moveAddress(u32 rider, int move) {
        return m_memory.global("g_attack_moves") + (m_cpu.read32(rider + at::Rider::kind.offset) * ATTACK_MOVE_COUNT + static_cast<u32>(move)) * at::AttackMove::SIZE;
    }

    Scene change() {
        const u32 first = riderOf(0) + at::Rider::body.offset + at::Body::pos.offset;
        const float x = m_cpu.readFloat(first), y = m_cpu.readFloat(first + 4);
        const auto away = [&] { return chosen(3) == 0 ? between(-3, 3) : between(-100, 100); };
        // Two players on one screen every other time.
        const bool has_two = chosen(2) == 0;
        m_cpu.write32(m_memory.racerAddress(1) + at::Racer::view.offset, has_two ? 1 : ~0u);
        m_cpu.write16(m_memory.racerAddress(1) + at::Racer::is_cpu.offset, has_two ? 0 : 1);
        const int a = m_racers[static_cast<std::size_t>(chosen(4) == 0 ? 0 : chosen(static_cast<int>(m_racers.size())))];
        int b = a;
        while (b == a) {
            b = m_racers[static_cast<std::size_t>(chosen(static_cast<int>(m_racers.size())))];
        }
        for (const int racer : {0, 1}) {
            m_cpu.write32(m_cpu.read32(m_memory.racerAddress(racer) + at::Racer::cpu.offset) + at::CpuState::near_target.offset, 0);
        }
        changeRacer(a, x + away(), y + away());
        changeRacer(b, x + away(), y + away());
        const std::vector<u32> vehicles = m_memory.vehicleAddresses();
        if (vehicles.empty()) {
            throw std::runtime_error("no vehicles");
        }
        Scene scene;
        if (!vehicles.empty()) {
            scene.traffic = vehicles[static_cast<std::size_t>(chosen(static_cast<int>(vehicles.size())))];
            place(scene.traffic + at::Traffic::body.offset, x + away(), y + away());
            m_cpu.write32(scene.traffic + at::Traffic::drive_mode.offset, static_cast<u32>(1 + chosen(4)));
            if (chosen(4) == 0) {
                m_cpu.write32(scene.traffic + at::Traffic::kind.offset, static_cast<u32>(1 + chosen(5)));
            }
        }
        // Time goes on, now and then for long, and sounds end.
        const float seconds = chosen(3) == 0 ? 0 : chosen(10) == 0 ? between(1, 30) : between(0, 0.4f);
        const u32 frames = static_cast<u32>(chosen(3));
        m_sfx.clock += seconds;
        m_sfx.frame += frames;
        m_original.setClock(m_sfx.clock);
        m_original.setFrame(m_sfx.frame);
        m_sfx.phase_seconds = chosen(4) == 0 ? between(0, 1.2f) : 20;
        m_cpu.writeFloat(m_memory.global("g_state_time"), m_sfx.phase_seconds);
        if (chosen(6) == 0) {
            const int number = chosen(1000);
            m_original.voices.endOne(number);
            m_recorder.voices.endOne(number);
        }

        m_memory.read(m_copy);
        readFigures(m_cpu, m_memory, m_copy.world);
        for (const int racer : {a, b}) {
            Rider& rider = riderAt(racer);
            rider.machine.obj[BikePoint::BODY].now.surface = static_cast<Surface>(m_cpu.read16(bikeOf(racer) + at::Bike::obj.offset + 2 * at::Obj::SIZE + at::Obj::surface.offset));
        }
        // The original has one time of a shout for its only player who is the police.
        const float shout_time = m_cpu.readFloat(m_memory.global("s_player_shout_time"));
        for (auto [id, rider] : m_copy.world.riders) {
            m_sfx.slotsOf(id)[SfxKind::SHOUT].time = shout_time;
            rider.police.siren_time = shout_time < m_sfx.clock - 5 ? 0.0f : 1.0f;
        }
        m_sfx.world = &m_copy.world;
        m_sfx.listeners = {{0, 1}};
        if (has_two) {
            m_sfx.listeners.push_back({1, 1});
        }
        scene.a = &riderAt(a);
        scene.b = &riderAt(b);
        scene.bike_a = bikeOf(a);
        scene.bike_b = bikeOf(b);
        scene.rider_a = riderOf(a);
        scene.rider_b = riderOf(b);
        constexpr float HITS[] = {250, 700, 2500, 20000};
        scene.hit = between(0, HITS[chosen(4)]);
        scene.move = scene.a->body.attack.timing;
        scene.weapon = scene.a->body.attack.weapon;
        if (scene.traffic != 0) {
            scene.vehicle = m_memory.vehicleAt(m_copy.world, scene.traffic);
            VehicleSfx& sounds = m_sfx.vehicles[RaceSfx::keyOf(scene.vehicle)];
            if (chosen(5) == 0) {
                // It may be heard once more.
                sounds.has_passed = false;
                m_copy.world.vehicles.find(scene.vehicle)->pass_dist_sq = 60 * 60;
                m_cpu.writeFloat(scene.traffic + at::Traffic::pass_dist_sq.offset, 60 * 60);
            }
            if (!m_known_vehicles.contains(scene.traffic)) {
                m_known_vehicles.insert(scene.traffic);
                m_cpu.write32(scene.traffic + at::Traffic::engine_sound.offset, ~0u);
                m_cpu.write32(scene.traffic + at::Traffic::engine_sound_id.offset, ~0u);
            }
        }
        return scene;
    }

    Rider& riderAt(int racer) { return *m_copy.world.riders.find({static_cast<u32>(racer), 1}); }

    void compareOne(const SfxCheck& check, SfxTally& tally) {
        const Scene scene = change();
        m_original.voices.asked.clear();
        m_recorder.voices.asked.clear();
        check.original(m_console, scene);
        // There is room for five that wait.
        m_console.callInt("RR_soundEventPoolInit");
        m_cpu.write32(m_memory.global("g_sound_events"), 0);
        {
            const ConsoleFloats float_mode;
            check.ours(m_sfx, scene);
        }
        const std::vector<Asked>& theirs = m_original.voices.asked;
        const std::vector<Asked>& ours = m_recorder.voices.asked;
        const auto is_same = [](const Asked& a, const Asked& b) {
            constexpr float CLOCK_ROUNDING = 0.002f;
            return a.what == b.what && a.sound == b.sound && a.volume == b.volume && std::bit_cast<u32>(a.pitch + 0.0f) == std::bit_cast<u32>(b.pitch + 0.0f) &&
                   a.importance == b.importance && std::abs(a.delay - b.delay) < CLOCK_ROUNDING && a.handle == b.handle;
        };
        const u32 seed = m_cpu.read32(m_memory.global("s_rand_seed"));
        const bool is_right = std::ranges::equal(theirs, ours, is_same) && seed == m_sfx.picker.random().seed && m_original.voices.playing() == m_recorder.voices.playing();
        tally.calls++;
        tally.heard += theirs.empty() ? 0 : 1;
        if (is_right) {
            return;
        }
        if (tally.different++ < 2) {
            const std::scoped_lock lock(s_printing);
            std::printf("    %s, hit %.1f:%s\n", check.function, scene.hit, seed == m_sfx.picker.random().seed ? "" : " (other random numbers)");
            for (const Asked& asked : theirs) {
                std::printf("      original %s\n", describe(asked).c_str());
            }
            for (const Asked& asked : ours) {
                std::printf("      ours     %s\n", describe(asked).c_str());
            }
        }
        m_sfx.picker.random().seed = seed;
    }

    Console& m_console;
    Cpu& m_cpu;
    GameMemory& m_memory;
    OriginalVoices m_original;
    RaceCopy m_copy;
    Recorder m_recorder;
    RaceSfx m_sfx;
    Random m_random;  // only for the changes
    std::vector<int> m_racers;
    std::set<u32> m_known_vehicles;
};

bool testCalls(const OriginalGame& game) {
    constexpr int ROUNDS = 1000;
    constexpr int SCENES = 8;
    std::vector<SfxTally> total(sfxChecks().size());
    std::mutex adding;
    std::atomic<bool> are_right = true;
    forEachAtOnce(SCENES, [&](std::size_t number) {
        try {
            RaceSetup setup{.name = "calls", .track = static_cast<int>(number) * 4, .police = 3, .traffic_per_km = 14, .people_per_km = 60, .seed = static_cast<u32>(number + 1), .seconds = 60};
            setup.has_sounds = true;
            OriginalRace race(game, setup);
            race.start();
            constexpr std::size_t WANTED_VEHICLES = 2;
            while (race.memory().vehicleAddresses().size() < WANTED_VEHICLES && race.step()) {
            }
            std::vector<SfxTally> tallies(total.size());
            CallComparer(race, setup.seed * 77).run(ROUNDS, tallies);
            const std::scoped_lock lock(adding);
            for (std::size_t i = 0; i < total.size(); i++) {
                total[i].calls += tallies[i].calls;
                total[i].heard += tallies[i].heard;
                total[i].different += tallies[i].different;
            }
        } catch (const std::exception& stopped) {
            const std::scoped_lock lock(s_printing);
            std::printf("  calls %zu stopped: %s\n", number, stopped.what());
            are_right = false;
        }
    });
    for (std::size_t i = 0; i < total.size(); i++) {
        std::printf("  %-24s %6d calls, %6d with a sound, %d differences\n", sfxChecks()[i].function, total[i].calls, total[i].heard, total[i].different);
        are_right = are_right && total[i].different == 0 && total[i].heard > 0;
    }
    return are_right;
}

// --- Races ---

// All that take random numbers or ask for a sound by themselves.
constexpr const char* SOUND_FUNCTIONS[] = {
    "RR_sfxWeaponSelect", "RR_sfxPlayerCopShout", "RR_sfxWeaponGet", "RR_sfxAttackSwing", "RR_sfxRiderStruck", "RR_sfxPropStruck", "RR_sfxBikeStruck", "RR_sfxRiderImpact",
    "RR_sfxWheelsLand", "RR_sfxBikeHitGround", "RR_sfxBikesBump", "RR_sfxCowHit", "RR_sfxHorseHit", "RR_sfxWheelJam", "RR_sfxBikeHitProp", "RR_sfxCrash", "RR_sfxScrape", "RR_sfxTraffic",
    "RR_bikeSoundsUpdate",
};

struct RaceTally {
    int frames = 0, frames_after = 0 /* the finish */, asked = 0, different = 0, too_quiet = 0, skids = 0, skids_different = 0, vehicles_different = 0;
    int most_volume = 0;                  // the greatest difference
    std::map<std::string, int> heard;     // how often each kind began
    std::set<int> sounds;
};

std::string kindOf(int sound) {
    std::string name = baseId(static_cast<SoundNumber>(sound)).text();
    while (!name.empty() && (std::isdigit(static_cast<unsigned char>(name.back())) != 0 || name.back() == '_')) {
        name.pop_back();
    }
    return name;
}

class RaceComparer {
public:
    RaceComparer(const OriginalGame& game, RaceSetup setup, bool is_visitor)
        : m_race(game, setup), m_memory(m_race.memory()), m_cpu(m_race.console().cpu), m_original(m_race.console(), m_memory), m_copy(m_memory.makeCopy()),
          m_sounds(m_recorder, setup.seed + 100), m_driver(setup.seed, true), m_name(setup.name), m_is_visitor(is_visitor) {
        m_sound_seed = setup.seed + 100;
        m_random.seed = setup.seed * 31;
        m_recorder.sfx = &m_sounds.sfx();
        const u32 seed_at = m_memory.global("s_rand_seed");
        for (const char* const name : SOUND_FUNCTIONS) {
            const u32 address = m_memory.global(name);
            const bool is_lasting = std::string_view(name) == "RR_bikeSoundsUpdate";
            m_cpu.setWrapper(address, [this, address, seed_at, is_lasting] {
                const u32 races = m_cpu.read32(seed_at);
                if (m_depth++ == 0) {
                    m_cpu.write32(seed_at, m_sound_seed);
                    m_original.voices.is_lasting = is_lasting;
                }
                m_race.console().runWrapped(address);
                if (--m_depth == 0) {
                    m_sound_seed = m_cpu.read32(seed_at);
                    m_cpu.write32(seed_at, races);
                    m_original.voices.is_lasting = false;
                }
            });
        }
        m_cpu.setProbe(m_memory.global("RR_raceUpdate"), [this] { beginFrame(); });
        for (const char* const after_step : {"RR_racePost", "RR_raceResultsPost"}) {
            m_cpu.setProbe(m_memory.global(after_step), [this] { doStep(); });
        }
        m_race.drive = [this] { return m_is_over ? Controller{} : m_driver.drive(m_copy.world, m_frame, m_race.setup().frames_per_second); };
    }

    RaceTally run() {
        m_race.start();
        const int fps = m_race.setup().frames_per_second;
        while (true) {
            if (!m_is_visitor && m_frame > 4 * fps && m_frame % (3 * fps) == 0) {
                push(m_race, m_copy.world, m_random, m_race.setup().riders);
            }
            if (m_is_visitor && m_frame > 4 * fps && m_frame % (2 * fps) == 0) {
                visit(m_frame / (2 * fps) % 2 == 0);
                // As good as new, so that they get to the next animal.
                for (const char* const part : {"bike", "rider"}) {
                    const bool is_bike = std::string_view(part) == "bike";
                    const u32 at = m_cpu.read32(m_memory.racerAddress(0) + (is_bike ? at::Racer::bike.offset : at::Racer::rider.offset));
                    m_cpu.writeFloat(at + (is_bike ? at::Bike::health.offset : at::Rider::health.offset), m_cpu.readFloat(at + (is_bike ? at::Bike::max_health.offset : at::Rider::max_health.offset)));
                }
            }
            if (m_frame % fps == 0 && m_tally.frames > 0) {
                arm(m_race, m_copy.world, m_random);
            }
            if (m_race.setup().shows_results && m_frame == 50 * fps) {
                m_cpu.write16(m_memory.global("g_race") + at::RaceState::is_over.offset, 1);  // all are in the goal
                m_is_over = true;
            }
            m_frame++;
            m_original.voices.asked.clear();
            m_has_step = false;
            const bool goes_on = m_race.step();
            if (m_has_step) {
                compareFrame();
            }
            if (!goes_on) {
                return m_tally;
            }
        }
    }

private:
    // Ours has worked out the lasting sounds for the place before, and those that stop take a while. And the original loads the
    // ground around the new place in the middle of its steps, also under others.
    static constexpr int LASTING_AFTER_VISIT = 4;
    static constexpr int OTHERS_AFTER_VISIT = 15;

    // The player is put before the nearest animal, or something that can be picked up: they hardly ever meet them.
    void visit(bool wants_animal) {
        constexpr int ANIMALS[] = {0x7D, 0x82, 0x83};  // as in race_sounds.cpp
        constexpr float BEFORE = 6;
        constexpr float SPEED = 25;
        const Vec3f& here = m_copy.world.riders.find({0, 1})->machine.body.pos;
        std::optional<Vec3f> nearest;
        const auto consider = [&](const Vec3f& place) {
            const float distance = RR_vec3Distance(place, here);
            if (distance > BEFORE && (!nearest || distance < RR_vec3Distance(*nearest, here))) {
                nearest = place;
            }
        };
        if (wants_animal) {
            for (const WorldCell& cell : m_memory.map().cells) {
                for (const SceneryItem& item : cell.scenery) {
                    if (cell.exists && std::ranges::find(ANIMALS, static_cast<int>(item.kind)) != std::end(ANIMALS)) {
                        consider(item.position);
                    }
                }
            }
        } else {
            for (const PickupPlace& pickup : m_copy.world.race.pickups) {
                consider(pickup.position);
            }
        }
        if (nearest) {
            m_last_visit = m_frame;
            m_cpu.writeFloat(Console::SCRATCH, nearest->x - BEFORE);
            m_cpu.writeFloat(Console::SCRATCH + 4, nearest->y);
            m_race.console().callInt("RR_bikePlace", m_cpu.read32(m_memory.racerAddress(0) + at::Racer::bike.offset), Console::SCRATCH, 0.0f, SPEED);
        }
    }

    void readRace() {
        m_memory.read(m_copy);
        for (std::size_t i = m_copy.world.race.order.size(); i < GameMemory::MAX_RACERS; i++) {
            m_copy.world.riders.remove({static_cast<u32>(i), 1});
        }
        readFigures(m_cpu, m_memory, m_copy.world);
    }

    void beginFrame() {
        m_map = &m_memory.map();
        readRace();
        RaceSfx& sfx = m_sounds.sfx();
        // Each reading gives the vehicles the ids of their places in the original's list, with their numbers as generations.
        std::map<std::uint64_t, VehicleSfx> vehicles;
        for (const auto& [key, vehicle_sfx] : sfx.vehicles) {
            std::uint64_t now = key;
            for (const auto [id, vehicle] : m_copy.world.vehicles) {
                now = id.generation == key >> 32 ? RaceSfx::keyOf(id) : now;
            }
            vehicles[now] = vehicle_sfx;
        }
        sfx.vehicles = vehicles;
        sfx.clock = m_original.clock();
        sfx.frame = m_original.frame();
        if (m_tally.frames == 0) {
            // What the first step begins with; from then on RaceSounds does it after each.
            sfx.world = &m_copy.world;
            sfx.listeners = {{0, 1}};
            sfx.phase_seconds = m_copy.world.phase_seconds;
            const ConsoleFloats float_mode;
            for (const auto [id, rider] : m_copy.world.riders) {
                if (rider.is_active) {
                    RR_bikeSoundsUpdate(sfx, rider);
                }
            }
            m_lasting = std::exchange(m_recorder.voices.asked, {});
        }
    }

    void doStep() {
        if (m_map == nullptr) {
            return;
        }
        std::vector<RideEvent> events;
        {
            const ConsoleFloats float_mode;
            Ride ride(m_copy.world, *m_map, m_memory.stepLength(), events);
            collideAndPush(ride);
            for (auto [id, rider] : ride.world.riders) {
                if (rider.is_active) {
                    driveRider(ride, rider, rider.control == RiderControl::PLAYER ? playerInput(rider) : RiderInput{});
                }
            }
            moveRiders(ride);
            moveTraffic(ride);
            m_copy.world.step++;
            const RiderId listener = {0, 1};
            const u32 frame = m_sounds.sfx().frame;
            m_tally.frames_after += m_copy.world.race.phase == RacePhase::OVER;
            m_sounds.tell(m_copy.world, events, {std::span(&listener, 1), OriginalBugs::defaults(BugScope::LOOK_ONLY), false});
            for (Asked& asked : m_recorder.voices.asked) {
                asked.is_lasting = asked.frame != frame;
            }
        }
        m_has_put_back = std::ranges::any_of(events, [](const RideEvent& event) { return event.kind == RideEventKind::PUT_BACK; });
        m_map = nullptr;
        m_has_step = true;
    }

    RiderInput playerInput(Rider& rider) {
        const u16 held = m_cpu.read16(m_memory.global("g_controller_buttons"));
        rider.buttons_before = fromOriginal(held ^ m_cpu.read16(m_memory.global("g_controller_changed")));
        RiderInput input;
        input.steer = static_cast<s8>(m_cpu.read8(m_memory.global("g_stick_x")));
        input.pitch = static_cast<s8>(m_cpu.read8(m_memory.global("g_stick_y")));
        input.throttle = (held & RACE_BUTTON_THROTTLE) != 0 ? 255 : 0;
        input.buttons = fromOriginal(held);
        return input;
    }

    void compareFrame() {
        std::vector<Asked> ours = std::exchange(m_recorder.voices.asked, {});
        const auto isLasting = [](const Asked& asked) { return asked.is_lasting; };
        // Ours works out the lasting ones after the step before.
        const auto split = std::ranges::stable_partition(ours, [&](const Asked& asked) { return !isLasting(asked); });
        std::vector<Asked> later(split.begin(), split.end());
        ours.erase(split.begin(), split.end());
        std::vector<Asked> theirs = m_original.voices.asked;
        const auto their_split = std::ranges::stable_partition(theirs, [&](const Asked& asked) { return !isLasting(asked); });
        std::vector<Asked> their_lasting(their_split.begin(), their_split.end());
        theirs.erase(their_split.begin(), their_split.end());
        // In the original a policeman shouts after those before him in its list have moved and hit somebody. Ours has all lasting
        // sounds first. So in such a frame the random numbers go to others, and another one of the same kind may be heard.
        const bool has_shout = std::ranges::any_of(their_lasting, isShout) && std::ranges::any_of(m_lasting, isShout);
        // How much a tire slides is known at the end of the step in ours. The original looks in the middle of it.
        const auto isSkid = [](const Asked& asked) { return asked.sound == SOUND_SKID; };
        std::vector<Asked> skids = take(m_lasting, isSkid), their_skids = take(their_lasting, isSkid);
        compareSkids(their_skids, skids);
        if (m_frame >= m_last_visit + LASTING_AFTER_VISIT) {
            compare("lasting", their_lasting, m_lasting, m_tally.different, has_shout);
        }
        std::vector<Asked> vehicles = take(ours, isVehicle), their_vehicles = take(theirs, isVehicle);
        compare("vehicles", their_vehicles, vehicles, m_tally.vehicles_different);
        compare("others", theirs, ours, m_tally.different, has_shout);
        m_lasting = later;
        m_tally.frames++;
        // Whoever of the police shouts has taken a number that the original only takes in the next frame.
        m_sound_seed = later.empty() ? m_sounds.sfx().picker.random().seed : m_recorder.seed_at_frame;
    }

    template <typename Is>
    static std::vector<Asked> take(std::vector<Asked>& asked, Is is) {
        std::vector<Asked> taken;
        std::ranges::copy_if(asked, std::back_inserter(taken), is);
        std::erase_if(asked, is);
        return taken;
    }
    static bool isShout(const Asked& asked) {
        return asked.sound != NO_NUMBER && std::ranges::any_of(std::initializer_list{SoundList::SHOUT_COP_MALE, SoundList::SHOUT_COP_FEMALE}, [&](SoundList list) {
                   return std::ranges::find(soundsOf(list), static_cast<SoundNumber>(asked.sound)) != soundsOf(list).end();
               });
    }
    static bool isVehicle(const Asked& asked) {
        constexpr std::string_view NAMES[] = {"sound_car_", "sound_pickup_", "sound_truck_", "sound_police_car_", "sound_ambulance_"};
        const std::string name = asked.sound == NO_NUMBER ? "" : baseId(static_cast<SoundNumber>(asked.sound)).text();
        return std::ranges::any_of(NAMES, [&](std::string_view part) { return name.find(part) != std::string::npos; });
    }

    // Each has to be in the other's this time or the time before.
    void compareSkids(const std::vector<Asked>& theirs, const std::vector<Asked>& ours) {
        const auto has = [&](const std::vector<Asked>& all, const Asked& wanted) {
            return std::ranges::any_of(all, [&](const Asked& asked) {
                const int most = wanted.importance == IMPORTANCE_OTHERS ? mostVolume() : 0;
                return (asked.what == Asked::What::STOP) == (wanted.what == Asked::What::STOP) && asked.importance == wanted.importance && std::abs(asked.volume - wanted.volume) <= most;
            });
        };
        const auto check = [&](const char* whose, const std::vector<Asked>& all, const std::vector<Asked>& now, const std::vector<Asked>& before) {
            for (const Asked& asked : all) {
                if (!has(now, asked) && !has(before, asked) && !isQuiet(asked)) {
                    m_tally.skids_different++;
                    if (m_tally.skids_different <= 5) {
                        const std::scoped_lock lock(s_printing);
                        std::printf("    \"%s\" frame %d, only %s: %s\n", m_name.c_str(), m_frame, whose, describe(asked).c_str());
                    }
                }
            }
        };
        check("ours", ours, theirs, m_their_skids);
        check("the original's", m_their_skids, ours, m_skids);
        m_tally.skids += static_cast<int>(theirs.size());
        m_skids = ours;
        m_their_skids = theirs;
    }

    // How much closer or further away somebody can be after one step.
    int mostVolume() const {
        constexpr int PER_SECOND = 90;  // two that ride at each other
        return 1 + PER_SECOND / m_race.setup().frames_per_second;
    }

    // Somebody who is put back is elsewhere at the end of the step.
    bool isQuiet(const Asked& asked) const {
        return asked.importance == IMPORTANCE_OTHERS && (asked.what == Asked::What::STOP || m_has_put_back || m_frame < m_last_visit + OTHERS_AFTER_VISIT || asked.volume <= VOLUME_LEAST + static_cast<float>(mostVolume()));
    }

    void compare(const char* what, const std::vector<Asked>& theirs, const std::vector<Asked>& ours, int& different, bool has_shout = false) {
        const auto is_same = [&](const Asked& a, const Asked& b) {
            constexpr float CLOCK_ROUNDING = 0.002f;
            // The police are as important as the player, but somebody else.
            const int most = a.importance == IMPORTANCE_OTHERS || isShout(a) ? mostVolume() : 0;
            const bool is_same_sound = a.sound == b.sound || (has_shout && (isShout(a) ? isShout(b) : kindOf(a.sound) == kindOf(b.sound)));
            return a.what == b.what && is_same_sound && std::abs(a.volume - b.volume) <= most && a.pitch == b.pitch && a.importance == b.importance &&
                   std::abs(a.delay - b.delay) < CLOCK_ROUNDING;
        };
        std::size_t a = 0, b = 0;
        while (a < theirs.size() || b < ours.size()) {
            if (a < theirs.size() && b < ours.size() && is_same(theirs[a], ours[b])) {
                m_tally.most_volume = std::max(m_tally.most_volume, std::abs(theirs[a].volume - ours[b].volume));
                note(theirs[a]);
                a++;
                b++;
            } else if (a < theirs.size() && isQuiet(theirs[a])) {
                m_tally.too_quiet++;
                a++;
            } else if (b < ours.size() && isQuiet(ours[b])) {
                m_tally.too_quiet++;
                b++;
            } else {
                if (++different <= 3) {
                    const std::scoped_lock lock(s_printing);
                    std::printf("    \"%s\" frame %d, %s%s:\n", m_name.c_str(), m_frame, what, m_sound_seed == m_sounds.sfx().picker.random().seed ? "" : " (other random numbers)");
                    for (const Asked& asked : theirs) {
                        std::printf("      original %s\n", describe(asked).c_str());
                    }
                    for (const Asked& asked : ours) {
                        std::printf("      ours     %s\n", describe(asked).c_str());
                    }
                }
                return;
            }
        }
    }

    void note(const Asked& asked) {
        m_tally.asked++;
        if (asked.what == Asked::What::PLAY || asked.what == Asked::What::LATER) {
            m_tally.heard[kindOf(asked.sound)]++;
            m_tally.sounds.insert(asked.sound);
        }
    }

    OriginalRace m_race;
    GameMemory& m_memory;
    Cpu& m_cpu;
    OriginalVoices m_original;
    RaceCopy m_copy;
    Recorder m_recorder;
    RaceSounds m_sounds;
    LivelyDriver m_driver;
    Random m_random;
    std::string m_name;
    bool m_is_visitor;
    int m_last_visit = -1000;
    const WorldMap* m_map = nullptr;
    std::vector<Asked> m_lasting;  // ours, for the next frame
    std::vector<Asked> m_skids, m_their_skids;  // of the last one
    RaceTally m_tally;
    u32 m_sound_seed = 0;
    int m_depth = 0;
    int m_frame = 0;
    bool m_has_step = false;
    bool m_is_over = false;
    bool m_has_put_back = false;
};

bool testRaces(const OriginalGame& game) {
    // The first ones visit animals.
    constexpr std::size_t VISITORS = 2;
    const std::vector<RaceSetup> setups = {
        {.name = "cows", .track = 1, .level = RaceLevel::LEVEL_1, .bike = 1, .seed = 19, .seconds = 120},
        {.name = "horses", .track = 12, .level = RaceLevel::LEVEL_4, .bike = 9, .seed = 20, .seconds = 300},
        {.name = "brawl", .track = 0, .level = RaceLevel::LEVEL_1, .bike = 0, .seed = 11},
        {.name = "brawl on cruisers", .track = 17, .level = RaceLevel::LEVEL_3, .bike = 17, .seed = 12, .frames_per_second = 20},
        {.name = "in the traffic", .track = 5, .level = RaceLevel::LEVEL_2, .bike = 3, .traffic_per_km = 14, .seed = 13},
        {.name = "fast in the traffic", .track = 11, .level = RaceLevel::LEVEL_5, .bike = 9, .traffic_per_km = 10, .seed = 14},
        {.name = "scooters, 60 steps", .track = 30, .level = RaceLevel::SCOOTER, .bike = 23, .seed = 15, .frames_per_second = 60},
        {.name = "insanity", .track = 35, .level = RaceLevel::INSANITY, .bike = 25, .traffic_per_km = 6, .seed = 16},
        {.name = "in the country", .track = 16, .level = RaceLevel::LEVEL_4, .bike = 14, .traffic_per_km = 4, .seed = 17},
        {.name = "in the hills", .track = 21, .level = RaceLevel::LEVEL_4, .bike = 6, .seed = 18},
        {.name = "chased", .track = 0, .level = RaceLevel::LEVEL_1, .bike = 0, .police = 3, .seed = 22},
        {.name = "chased in the crowd", .track = 5, .level = RaceLevel::LEVEL_2, .bike = 3, .police = 3, .traffic_per_km = 9, .people_per_km = 60, .seed = 23},
        {.name = "among people", .track = 1, .level = RaceLevel::LEVEL_1, .bike = 1, .police = 0, .people_per_km = 120, .seed = 24},
        {.name = "behind the results", .track = 1, .level = RaceLevel::LEVEL_1, .bike = 1, .traffic_per_km = 9, .seed = 21, .shows_results = true},
    };
    std::atomic<bool> are_right = true;
    std::map<std::string, int> heard;
    std::set<int> sounds;
    int skids = 0, skids_different = 0;
    forEachAtOnce(setups.size(), [&](std::size_t number) {
        RaceSetup setup = setups[number];
        const bool is_visitor = number < VISITORS;
        setup.seconds = is_visitor ? setup.seconds : 90;
        setup.has_sounds = true;
        try {
            const RaceTally tally = RaceComparer(game, setup, is_visitor).run();
            const std::scoped_lock lock(s_printing);
            std::printf("  race \"%s\": %d frames, %d after the finish, %d things asked for, %d frames with other sounds; others' volumes differ by %d at most, %d hardly loud enough on one side only; %d times skids, %d different; %d frames with other vehicles\n",
                        setup.name.c_str(), tally.frames, tally.frames_after, tally.asked, tally.different, tally.most_volume, tally.too_quiet, tally.skids, tally.skids_different, tally.vehicles_different);
            for (const auto& [kind, count] : tally.heard) {
                heard[kind] += count;
            }
            sounds.insert(tally.sounds.begin(), tally.sounds.end());
            skids += tally.skids;
            skids_different += tally.skids_different;
            are_right = are_right && tally.different == 0 && tally.skids_different * RARE < 2 * tally.skids && tally.vehicles_different * RARE < tally.frames && tally.frames > 0 &&
                        (!setup.shows_results || tally.frames_after > setup.frames_per_second * 30);
        } catch (const std::exception& stopped) {
            const std::scoped_lock lock(s_printing);
            std::printf("  \"%s\" stopped: %s\n", setup.name.c_str(), stopped.what());
            are_right = false;
        }
    });
    are_right = are_right && skids_different * 2 * RARE < skids;  // in one race there may be too few to say
    std::printf("  %d of %d skids different\n", skids_different, skids);
    std::printf("  heard, %zu different ones:", sounds.size());
    for (const auto& [kind, count] : heard) {
        std::printf(" %s %d", kind.c_str(), count);
    }
    std::printf("\n");
    return are_right;
}

}  // namespace

int main(int count, char** arguments) {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        std::printf("skipped: no ROM\n");
        return 0;
    }
    const std::string part = count > 1 ? arguments[1] : "";
    if (part.empty() || part == "calls") {
        expect(testCalls(*game), "every sound function asks for the same as the original's");
    }
    if (part.empty() || part == "races") {
        expect(testRaces(*game), "in whole races the same is to be heard");
    }
    return finishTest("race_sounds");
}
