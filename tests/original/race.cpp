#include "race.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include "game/core/angles.hpp"
#include "original_constants.hpp"

namespace {

// Only draws or sounds, so the races go faster without them. RR_instNearView decides whether something is
// near enough to a camera for sparks and dust, which take numbers from the race's random row; here nothing
// ever is, as our game doesn't let the race depend on who looks.
// The water that a landing wheel throws up (RR_hitDebrisAdd) takes numbers wherever the camera is, and so
// do the sounds that are picked at random (RR_racerSoundReady: is it time for another one?), a cow's and a
// horse's among them, and those of blows. The spray and the sparks of a weapon that stuns are particles, which take numbers, too.
constexpr const char* LEFT_OUT[] = {"RR_worldDraw",    "RR_shadowsDraw",  "RR_raceHudRender",  "RR_emitterDraw",
                                    "RR_instNearView", "RR_hitDebrisAdd", "RR_racerSoundReady", "RR_sfxCowHit", "RR_sfxHorseHit",
                                    "RR_sfxAttackSwing", "RR_sfxRiderStruck", "RR_sfxBikeStruck", "RR_sfxWheelJam", "RR_sfxPlayerCopShout", "RR_sfxCopShout", "RR_sfxTraffic", "RR_sfxPropStruck", "RR_sfxBikeHitProp",
                                    "RR_spraycanEffectNew", "RR_tazerEffectNew"};

constexpr int MAX_LOADING_FRAMES = 3000;

int originalMode(GameMode mode) {
    switch (mode) {
        case GameMode::ONE_LAP: return original::GAME_MODE_1_LAP;
        case GameMode::THREE_LAPS: return original::GAME_MODE_3_LAPS;
        case GameMode::SEVEN_LAPS: return original::GAME_MODE_7_LAPS;
        case GameMode::PED_HUNT: return original::GAME_MODE_PED_HUNT;
        case GameMode::DEATHMATCH: return original::GAME_MODE_DEATHMATCH;
        case GameMode::TAG: return original::GAME_MODE_TAG;
        case GameMode::COP: return original::GAME_MODE_COP;
        default: return original::GAME_MODE_THRASH;
    }
}

}  // namespace

OriginalRace::OriginalRace(const OriginalGame& game, RaceSetup setup)
    : m_setup(std::move(setup)), m_console(game.program, game.rom_path), m_memory(m_console, game) {
    Cpu& cpu = m_console.cpu;
    m_random.seed = m_setup.seed;
    for (const char* name : LEFT_OUT) {
        const std::string_view text = name;
        if (m_setup.has_sounds && (text.starts_with("RR_sfx") || text == "RR_racerSoundReady")) {
            continue;
        }
        cpu.setHook(game.program.address(name), [&cpu] { cpu.returnFromHook(0); });
    }
    for (const std::string& name : m_setup.left_out) {
        cpu.setHook(game.program.address(name), [&cpu] { cpu.returnFromHook(0); });
    }
    cpu.setProbe(game.program.address("RR_gameFrame"), [&cpu] { cpu.stop(); });
    // The first thing in a frame after it has worked out how long it is.
    cpu.setProbe(game.program.address("RR_gameStateTick"), [this] {
        const StepLength length = makeStepLength(1.0f / static_cast<float>(m_setup.frames_per_second));
        Cpu& machine = m_console.cpu;
        machine.writeFloat(m_memory.global("g_frame_dt"), length.seconds);
        machine.writeFloat(m_memory.global("g_frame_dt_sq"), length.seconds_sq);
        machine.writeFloat(m_memory.global("g_frame_rate"), length.rate);
        machine.writeFloat(m_memory.global("g_frame_vblanks"), length.seconds * 60);
    });
    cpu.write16(m_memory.global("s_variable_frame_rate"), 0);
}

// What the menus would leave behind.
void OriginalRace::setUpRace() {
    Cpu& cpu = m_console.cpu;
    const int level = static_cast<int>(m_setup.level);
    const u32 race = m_memory.global("g_race_setup");
    const u32 races_of_level = cpu.read32(m_memory.global("g_level_races") + 4 * static_cast<u32>(std::min(level, 4)));
    for (u32 i = 0; i < at::RaceSetup::SIZE; i++) {
        cpu.write8(race + i, cpu.read8(races_of_level + i));
    }
    cpu.write32(race + at::RaceSetup::level.offset, static_cast<u32>(level));
    cpu.write32(race + at::RaceSetup::mode.offset, originalMode(m_setup.mode));
    cpu.write16(race + at::RaceSetup::track.offset, static_cast<u16>(m_setup.track));
    cpu.writeFloat(race + at::RaceSetup::cops_per_km.offset, m_setup.police > 0 ? 1.0f : 0.0f);
    cpu.writeFloat(race + at::RaceSetup::traffic_per_km.offset, m_setup.traffic_per_km);
    cpu.writeFloat(race + at::RaceSetup::peds_per_km.offset, m_setup.people_per_km);
    const auto set = [&](const char* name, int value) { cpu.write32(m_memory.global(name), static_cast<u32>(value)); };
    set("g_race_track", m_setup.track);
    set("g_track_index", m_setup.track);
    set("g_game_mode", originalMode(m_setup.mode));
    set("g_cur_level", level);
    set("g_noncop_count", m_setup.riders);
    set("g_cop_count", m_setup.police);
    set("g_split_screen", 0);
    set("g_picked_bikes", m_setup.bike);
    set("g_racer_bikes", m_setup.bike);
    set("s_rand_seed", static_cast<int>(m_setup.seed));
    if (m_setup.multi_players > 0) {
        // The single race's countdown begins with RR_raceSetupMulti. That one takes the players from the controllers.
        constexpr u32 JUMP = 0x08000000, NOTHING = 0;
        const u32 single = m_memory.global("RR_raceSetupSingle");
        cpu.write32(single, JUMP | (m_memory.global("RR_raceSetupMulti") & 0x0FFFFFFF) >> 2);
        cpu.write32(single + 4, NOTHING);
        set("g_player_count", m_setup.multi_players);
        for (u32 i = 0; i < static_cast<u32>(m_setup.multi_players); i++) {
            cpu.write16(m_memory.global("g_pad_playing") + 2 * i, 1);
            cpu.write32(m_memory.global("g_racer_bikes") + 4 * i, static_cast<u32>(m_setup.bike));
        }
    }
    m_console.callInt("RR_stateRequest", original::GAME_STATE_SINGLE_LOAD);
}

void OriginalRace::start() {
    Cpu& cpu = m_console.cpu;
    const u32 state_at = m_memory.global("g_state");
    m_console.boot();
    bool is_requested = false;
    for (int i = 0; i < MAX_LOADING_FRAMES; i++) {
        runFrame();
        const int state = static_cast<int>(cpu.read32(state_at));
        if (!is_requested && state == original::GAME_STATE_TITLE) {
            setUpRace();
            is_requested = true;
        }
        if (state == original::GAME_STATE_SINGLE_COUNTDOWN) {
            m_console.controller = {};
            return;
        }
        // "Press A to go on", once it is loaded.
        m_console.controller.buttons = state == original::GAME_STATE_SINGLE_LOAD && i % 4 == 0 ? Controller::A : 0;
    }
    throw Fault(std::format("the race didn't begin: game state {}", cpu.read32(state_at)));
}

bool OriginalRace::step() {
    if (m_setup.driver == Driver::WILD) {
        throwAround();
    } else if (m_setup.driver == Driver::VISITOR) {
        visit();
    } else if (m_setup.driver == Driver::DAWDLER) {
        burnTires();
    }
    m_console.controller = drive ? drive() : autopilot();
    m_frame++;
    runFrame();
    const u32 state = m_console.cpu.read32(m_memory.global("g_state"));
    const bool is_racing = state == original::GAME_STATE_SINGLE_COUNTDOWN || state == original::GAME_STATE_SINGLE_RACE ||
                           (m_setup.shows_results && state == original::GAME_STATE_SINGLE_FINISH);
    return is_racing && static_cast<float>(m_frame) < (m_setup.seconds + 3) * static_cast<float>(m_setup.frames_per_second);
}

float OriginalRace::raceSeconds() { return static_cast<float>(m_frame) / static_cast<float>(m_setup.frames_per_second); }

// Follows the road at some distance to its right, and changes its mind every few seconds.
Controller OriginalRace::autopilot() {
    Cpu& cpu = m_console.cpu;
    const u32 racer = m_memory.racerAddress(0);
    const u32 path = cpu.read32(racer + at::Racer::path.offset);
    const u32 body = cpu.read32(racer + at::Racer::bike.offset) + at::Bike::body.offset;
    const float heading = cpu.readFloat(body + at::Body::euler.offset + 8);
    const float left_x = cpu.readFloat(path + at::PathPos::normal.offset);
    const float left_y = cpu.readFloat(path + at::PathPos::normal.offset + 4);
    const float offset = cpu.readFloat(path + at::PathPos::offset.offset);
    if (m_frame >= m_next_change) {
        const auto chance = [&](int percent) { return RR_randI(m_random, 100) < percent; };
        m_next_change = m_frame + m_setup.frames_per_second * (1 + RR_randI(m_random, 4));
        m_stunt_buttons = 0;
        m_stunt_stick_y = 0;
        m_wanted_offset = 3;
        if (m_setup.driver == Driver::WILD) {
            m_wanted_offset = chance(50) ? RR_randF(m_random, 12) - 4 : RR_randF(m_random, 80) - 40;
            if (chance(30)) {
                m_stunt_buttons = Controller::A;
                m_stunt_stick_y = -80;
            } else if (chance(25)) {
                m_stunt_buttons = Controller::B;
                m_stunt_stick_y = 80;
            }
        } else if (m_setup.driver == Driver::DAWDLER) {
            m_wanted_offset = RR_randF(m_random, 16) - 8;
            m_stunt_buttons = chance(40) ? Controller::B : chance(50) ? Controller::B | Controller::Z : 0;
        }
    }
    const float to_road = std::clamp((offset - m_wanted_offset) * 0.04f, -1.3f, 1.3f);  // left is positive
    const float wanted_heading = std::atan2(-left_x, left_y) + to_road;
    const float turn = std::remainder(wanted_heading - heading, 2 * PI);
    Controller controller;
    controller.stick_x = static_cast<s8>(std::clamp(-turn * 120, -80.0f, 80.0f));
    controller.stick_y = m_stunt_stick_y;
    controller.buttons = (m_stunt_buttons & Controller::B) != 0 ? m_stunt_buttons : static_cast<u16>(m_stunt_buttons | Controller::Z);
    return controller;
}

// Every few seconds somebody gets a push that the race alone gives only seldom.
void OriginalRace::throwAround() {
    if (m_frame < 4 * m_setup.frames_per_second || m_frame % (2 * m_setup.frames_per_second) != 0) {
        return;
    }
    Cpu& cpu = m_console.cpu;
    const int racer = RR_randI(m_random, 2) == 0 ? 0 : RR_randI(m_random, m_setup.riders);
    if (!m_memory.isRacing(racer)) {
        return;
    }
    const u32 body = cpu.read32(m_memory.racerAddress(racer) + at::Racer::bike.offset) + at::Bike::body.offset;
    const auto push = [&](u32 offset, float most) { cpu.writeFloat(body + offset, cpu.readFloat(body + offset) + RR_randF(m_random, 2 * most) - most); };
    cpu.writeFloat(body + at::Body::vel.offset + 8, 3 + RR_randF(m_random, 9));
    for (u32 i = 0; i < 3; i++) {
        push(at::Body::ang_mom.offset + 4 * i, 60);
    }
}

// Every few seconds the player is put on the nearest water, or into the air before the nearest wall, just
// high enough that his bike hops over it (RR_bikeHitWall: only from the air or in a wheelie).
void OriginalRace::visit() {
    constexpr int SECONDS_EACH = 4;
    constexpr float BEFORE_WALL = 3;
    constexpr float ABOVE_WALL = 0.5f;
    constexpr float SPEED = 10;
    if (m_frame < 4 * m_setup.frames_per_second || m_frame % (SECONDS_EACH * m_setup.frames_per_second) != 0) {
        return;
    }
    Cpu& cpu = m_console.cpu;
    const bool wants_water = m_frame / (SECONDS_EACH * m_setup.frames_per_second) % 2 == 0;
    const u32 bike = cpu.read32(m_memory.racerAddress(0) + at::Racer::bike.offset);
    const u32 pos = bike + at::Bike::body.offset + at::Body::pos.offset;
    const Vec2f here = {cpu.readFloat(pos), cpu.readFloat(pos + 4)};
    Vec2f nearest;
    float yaw = RR_randF(m_random, 2 * PI);
    float wall_top = 0;
    float nearest_distance = 1e9f;
    const auto consider = [&](const Vec2f& place) {
        // Not always the very same one.
        const float distance = RR_vec2Distance(place, here) + RR_randF(m_random, 40);
        if (distance < nearest_distance) {
            nearest_distance = distance;
            nearest = place;
            return true;
        }
        return false;
    };
    for (const WorldCell& cell : m_memory.map().cells) {
        if (!cell.exists) {
            continue;
        }
        for (const Wall& wall : cell.walls) {
            const Vec2f middle = {(wall.a.x + wall.b.x) * 0.5f, (wall.a.y + wall.b.y) * 0.5f};
            if (!wants_water && consider(middle)) {
                yaw = std::atan2(wall.b.y - wall.a.y, wall.b.x - wall.a.x) + PI / 2;
                nearest = {middle.x - std::cos(yaw) * BEFORE_WALL, middle.y - std::sin(yaw) * BEFORE_WALL};
                wall_top = (wall.a.z + wall.b.z) * 0.5f + wall.height;
            }
        }
        for (const GroundGroup& group : cell.ground_groups) {
            for (u32 i = 0; wants_water && group.surface == Surface::WATER && i < group.triangle_count; i++) {
                Vec2f middle = {cell.middle.x, cell.middle.y};
                for (const u32 corner : cell.ground_triangles[group.first_triangle + i]) {
                    middle.x += static_cast<float>(cell.ground_corners[corner].x) / (3.0f * GROUND_UNITS_PER_METRE);
                    middle.y += static_cast<float>(cell.ground_corners[corner].y) / (3.0f * GROUND_UNITS_PER_METRE);
                }
                consider(middle);
            }
        }
    }
    if (nearest_distance == 1e9f) {
        return;
    }
    cpu.writeFloat(Console::SCRATCH, nearest.x);
    cpu.writeFloat(Console::SCRATCH + 4, nearest.y);
    m_console.callInt("RR_bikePlace", bike, Console::SCRATCH, yaw, SPEED);
    if (!wants_water) {
        cpu.writeFloat(pos + 8, wall_top + ABOVE_WALL);
        cpu.write32(bike + at::Bike::state.offset, original::BIKE_STATE_AIRBORNE);
        cpu.write32(bike + at::Bike::new_state.offset, original::BIKE_STATE_AIRBORNE);
        for (u32 i = 0; i < 2; i++) {
            const u32 wheel = bike + at::Bike::wheel.offset + i * at::BikeWheel::SIZE;
            cpu.write32(wheel + at::BikeWheel::state.offset, original::WHEEL_STATE_AIR);
            cpu.write32(wheel + at::BikeWheel::new_state.offset, original::WHEEL_STATE_AIR);
        }
    }
}

// The original itself hardly ever gets from standing into a burnout (an ORIGINAL BUG in
// RR_bikeForcesStopped), so a player who stands with the brake and the throttle on gets a push: his rear
// wheel spins.
void OriginalRace::burnTires() {
    Cpu& cpu = m_console.cpu;
    const u32 bike = cpu.read32(m_memory.racerAddress(0) + at::Racer::bike.offset);
    const bool is_ready = m_stunt_buttons == (Controller::B | Controller::Z) && cpu.read32(bike + at::Bike::state.offset) == original::BIKE_STATE_STOPPED;
    if (!is_ready || m_frame % m_setup.frames_per_second != 0) {
        return;
    }
    const u32 rear = bike + at::Bike::wheel.offset + at::BikeWheel::SIZE;
    cpu.writeFloat(rear + at::BikeWheel::omega.offset, 60);
    cpu.write32(rear + at::BikeWheel::state.offset, original::WHEEL_STATE_SLIDING);
    cpu.write32(rear + at::BikeWheel::new_state.offset, original::WHEEL_STATE_SLIDING);
    cpu.write32(bike + at::Bike::state.offset, original::BIKE_STATE_BURNOUT);
    cpu.write32(bike + at::Bike::new_state.offset, original::BIKE_STATE_BURNOUT);
}
