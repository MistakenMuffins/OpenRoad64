// Whole races, not single calls: ours against the original's, all bikes and riders, every bit after every frame.
//
//   - Frames: before each RR_raceUpdate of the standard races ours gets the original's race, and both do that step.
//   - Rides: ours gets the original's race once, on the grid, and then both ride on by themselves to the finish. The
//     player has a lively driver, and in most races somebody is thrown up every few seconds, the same way in both.
//     Every ten seconds all bikes are as good as new again in both, or most riders would be out before the finish. The
//     computer's riders ride and fight by themselves in both.
//
// Nothing of the race is switched off in the original. As in all these races, sparks, splashes and sounds take no random
// numbers (race.cpp). Not compared: OF_THE_DRAWING. In the rides both forget the triangles of
// cells that the original has thrown out of its memory (forgetLostTriangles).
//
//   - Hits: rides without pushes, where every hit of a computer rider on something that stands there is compared, and counted by
//     why they didn't ride round it. That is how the original's riders crash; it isn't a bug.
//
//     whole_ride_test [frames|rides|hits] [RIDE]
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#include "../road_input.hpp"
#include "calls.hpp"
#include "game/core/float_mode.hpp"
#include "game/people/people.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/bike_controls.hpp"
#include "game/physics/bike_step.hpp"
#include "game/physics/rider_step.hpp"
#include "game/race/put_back.hpp"
#include "game/race/race.hpp"
#include "game/race/race_step.hpp"
#include "game/race/racer_info.hpp"
#include "game/riders/cpu_attack.hpp"
#include "game/riders/cpu_drive.hpp"
#include "game/traffic/traffic.hpp"
#include "original_buttons.hpp"
#include "original_constants.hpp"
#include "scenery_hits.hpp"

namespace {

// RR_ridersAnimate and RR_wheelsAnimate, which draw, change these for bikes in sight; no physics looks at them.
constexpr const char* OF_THE_DRAWING[] = {" anim_lean", " crash_anim_timer", "].theta"};

// Looks on while the original runs a frame, and does the same with ours.
class Follower {
public:
    explicit Follower(OriginalRace& race) : m_race(race), m_memory(race.memory()), m_cpu(race.console().cpu), copy(race.memory().makeCopy()) {
    }

    // A vehicle that has stopped driving stays where it is until its model is out of sight, and others that touch it still
    // give and take speed. A person whom nothing can hit any more goes on walking so long, and takes random numbers. Ours
    // doesn't know what is in sight: there they are gone at once, so here too.
    void takeThoseWhoLeave() {
        takeWhenGone("RR_trafficUpdate", "g_traffic_insts", at::Traffic::is_driving.offset, vehicles_in_sight);
        takeWhenGone("RR_propUpdate", "g_prop_insts", at::Prop::can_be_hit.offset, people_in_sight);
    }
    void takeWhenGone(const char* update, const char* insts, u32 is_there, int& in_sight) {
        wrap(update, [this, insts = m_memory.global(insts), is_there, &in_sight](u32 address) {
            const u32 thing = m_cpu.arg(0);
            m_race.console().runWrapped(address);
            if (m_cpu.read16(thing + is_there) != 0) {
                return;
            }
            for (u32 inst = m_cpu.read32(insts); inst != 0; inst = m_cpu.read32(inst + at::Inst::next.offset)) {
                if (m_cpu.read32(inst + at::Inst::owner.offset) == thing) {
                    const u32 flags = m_cpu.read32(inst + at::Inst::model.offset) + at::Node::flags.offset;
                    if ((m_cpu.read16(flags) & NODE_FLAG_HIDDEN) == 0) {
                        m_cpu.write16(flags, static_cast<u16>(m_cpu.read16(flags) | NODE_FLAG_HIDDEN));
                        in_sight++;
                    }
                }
            }
        });
    }

    void beginFrame() {
        for (u32 view = 0; view < m_can_load.size(); view++) {
            m_can_load[view] = m_cpu.read16(m_memory.global("g_cells_load_ran") + 2 * view) == 0;
        }
    }
    // To make room for the ground of a player who is put back, the original throws out other cells, in the middle of the step.
    // Whoever stands there is gone at once.
    void watchLoading() {
        probe("RR_worldLoadAround", [this] {
            m_is_loaded.resize(m_memory.game().map.cells.size());
            for (std::size_t i = 0; i < m_is_loaded.size(); i++) {
                m_is_loaded[i] = m_memory.isCellLoaded(i);
            }
        });
        // It calls this between throwing out and loading, and nobody else does.
        probe("RR_cellTexturesFree", [this] {
            for (std::size_t i = 0; i < m_is_loaded.size(); i++) {
                if (m_is_loaded[i] && !m_memory.isCellLoaded(i)) {
                    m_dropped.push_back(i);
                }
            }
        });
    }
    void beginUpdate() {
        m_dropped.clear();
        noteMap();
    }
    // The cells that the original has now; those that it loads for somebody who is put back come later.
    void noteMap() {
        m_map = &m_memory.map();
        m_was_loaded.resize(m_map->cells.size());
        m_was_thrown_out.resize(m_map->cells.size());
        for (std::size_t i = 0; i < m_map->cells.size(); i++) {
            m_was_thrown_out[i] = m_was_thrown_out[i] || (m_was_loaded[i] && !m_map->cells[i].exists);
            m_was_loaded[i] = m_map->cells[i].exists;
        }
    }

    // The original keeps the addresses of the triangles under everybody, also when it has thrown out that cell; then it
    // stands on whatever is there now. It only happens to those out of sight. Both forget such triangles.
    void forgetLostTriangles() {
        const auto forget = [&](u32 address, GroundTriangle& ours) {
            const GroundTriangle original = m_memory.triangleAt(address);
            if (original.cell != ours.cell || original.corners != ours.corners) {
                m_cpu.write32(address, 0);
                ours = {};
                triangles_lost++;
            }
        };
        const auto forget_all = [&](u32 address, auto& points) {
            for (GroundPoint& point : points) {
                forget(address + at::Obj::tri.offset, point.now.triangle);
                forget(address + at::Obj::prev_tri.offset, point.before.triangle);
                address += at::Obj::SIZE;
            }
        };
        for (auto [id, rider] : copy.world.riders) {
            const u32 racer = m_memory.racerAddress(static_cast<int>(id.index));
            forget_all(m_cpu.read32(racer + at::Racer::bike.offset) + at::Bike::obj.offset, rider.machine.obj);
            forget_all(m_cpu.read32(racer + at::Racer::rider.offset) + at::Rider::obj.offset, rider.body.obj);
        }
        for (auto [id, vehicle] : copy.world.vehicles) {
            if (const u32 address = m_memory.vehicleAddress(copy.world, id)) {
                forget_all(address + at::Traffic::obj.offset, vehicle.obj);
            }
        }
        for (auto [id, person] : copy.world.people) {
            if (const u32 address = m_memory.personAddress(copy.world, id)) {
                forget_all(address + at::Prop::obj.offset, person.obj.values);
            }
        }
    }

    void readRace() {
        m_memory.read(copy);
        // The original keeps room for more.
        for (std::size_t i = copy.world.race.order.size(); i < GameMemory::MAX_RACERS; i++) {
            copy.world.riders.remove({static_cast<u32>(i), 1});
        }
    }

    // The whole frame.
    void step(std::vector<RideEvent>& events) {
        const World before = copy.world;
        const std::size_t catch_up_events = stepOn(*m_map, events, {});
        for (std::size_t i = 0; i < events.size(); i++) {
            const RideEvent event = events[i];
            const bool is_player = copy.world.riders.find(event.rider)->control == RiderControl::PLAYER;
            if (event.kind == RideEventKind::PUT_BACK && is_player && m_can_load[event.rider.index] && !isLoadedAt(event.place)) {
                copy.world = before;
                events.clear();
                stepOn(*m_map, events, Loading{.rider = event.rider, .place = event.place, .is_catch_up = i < catch_up_events});
                break;
            }
        }
    }
    // Only what RR_raceUpdate does.
    void updateOnly(std::vector<RideEvent>& events) {
        const ConsoleFloats float_mode;
        Ride ride(copy.world, *m_map, m_memory.stepLength(), events);
        collideAndPush(ride);
        driveAll(ride);
        moveRiders(ride);
        movePeople(ride);
        moveTraffic(ride);
    }

    std::vector<Difference> compare() {
        noteMap();
        std::vector<Difference> differences = m_memory.compare(copy);
        std::erase_if(differences, [&](const Difference& difference) {
            if (std::ranges::any_of(OF_THE_DRAWING, [&](const char* member) { return difference.member.ends_with(member); }) || isLeftOver(difference)) {
                return true;
            }
            // The original has thrown that cell out of its memory since: its address there means nothing any more, or
            // something in another cell.
            const bool is_gone = difference.member.ends_with("tri") && difference.ours.starts_with("cell ") &&
                                 m_was_thrown_out[std::stoul(difference.ours.substr(5))];
            triangles_gone += is_gone ? 1 : 0;
            return is_gone;
        });
        return differences;
    }

    // A new person gets the memory of one who has left, and the original doesn't clear all of it. Where the balls of the
    // body are is worked out before it is next needed, and what is under the head once they are off their feet.
    bool isLeftOver(const Difference& difference) const {
        constexpr std::string_view PERSON = "person ";
        if (!difference.member.starts_with(PERSON)) {
            return false;
        }
        const int number = std::atoi(difference.member.c_str() + PERSON.size());
        const auto has = [&](const char* part) { return difference.member.find(part) != std::string::npos; };
        for (const auto [id, person] : copy.world.people) {
            if (person.number == number) {
                return (!person.body.spheres_ready && (has(" body.prev.p[") || has(" body.cur.p["))) ||
                       (person.isUpright() && (has(" obj[1].x") || has(" obj[1].y") || has(" obj[1].z")));
            }
        }
        return false;
    }

    void wrap(const char* name, std::function<void(u32)> function) {
        const u32 address = m_memory.global(name);
        m_cpu.setWrapper(address, [address, function = std::move(function)] { function(address); });
    }
    void probe(const char* name, std::function<void()> function) { m_cpu.setProbe(m_memory.global(name), std::move(function)); }

    int vehicles_in_sight = 0;  // when they stopped driving
    int people_in_sight = 0;
    int triangles_gone = 0;     // not compared
    int triangles_lost = 0;

private:
    // For a player who is put back the original waits until the ground there is loaded, unless it has loaded some for
    // his view in this frame already. That is in the middle of the step.
    struct Loading {
        RiderId rider;
        Vec3f place;
        bool is_catch_up = false;  // RR_racerCatchUp, before the bikes move
    };

    int cellColumn(float metres) const {
        return static_cast<int>(std::floor(metres * GROUND_UNITS_PER_METRE / static_cast<float>(m_map->cell_size) + static_cast<float>(m_map->width) / 2));
    }
    bool isLoadedAt(const Vec3f& place) const { return m_map->cell(cellColumn(place.x), cellColumn(place.y)).exists; }

    // The cell there and those around it, as RR_worldLoadAround does, and without those that it throws out.
    void load(WorldMap& map, const Vec3f& place) const {
        for (const std::size_t cell : m_dropped) {
            map.cells[cell].exists = false;
        }
        for (int x = cellColumn(place.x) - 1; x <= cellColumn(place.x) + 1; x++) {
            for (int y = cellColumn(place.y) - 1; y <= cellColumn(place.y) + 1; y++) {
                const std::size_t number = static_cast<std::size_t>(x * map.width + y);
                map.cells.at(number).exists = m_memory.game().map.cells.at(number).exists;
            }
        }
    }

    void driveAll(Ride& ride) {
        for (auto [id, rider] : ride.world.riders) {
            if (rider.is_active) {
                driveRider(ride, rider, rider.control == RiderControl::PLAYER ? playerInput(rider) : RiderInput{});
            }
        }
    }

    // As moveRiders, but with ground that comes when he is put back.
    void moveAndLoad(Ride& ride, WorldMap& map, const Loading& loading) {
        ride.world.race.can_put_back = true;
        for (auto [id, rider] : ride.world.riders) {
            if (!rider.is_active) {
                continue;
            }
            RR_bikeUpdate(ride, rider.machine);
            if (id == loading.rider) {
                load(map, loading.place);
                RR_racerPutBack(ride, rider, RR_racerPutBackDist(ride, rider), 0, false);
            } else {
                RR_racerCheckRespawn(ride, rider);
            }
            RR_riderUpdate(ride, rider);
        }
        countDazes(ride);
    }

    // Gives how many events there were before the bikes moved.
    std::size_t stepOn(const WorldMap& start_map, std::vector<RideEvent>& events, const std::optional<Loading>& loading) {
        const ConsoleFloats float_mode;
        std::optional<WorldMap> loaded_map;
        if (loading) {
            loaded_map = start_map;
            if (loading->is_catch_up) {
                load(*loaded_map, loading->place);
            }
        }
        Ride ride(copy.world, loaded_map ? *loaded_map : start_map, m_memory.stepLength(), events);
        beginRaceStep(ride);
        collideAndPush(ride);
        const std::size_t catch_up_events = events.size();
        driveAll(ride);
        if (loading && !loading->is_catch_up) {
            moveAndLoad(ride, *loaded_map, *loading);
        } else {
            moveRiders(ride);
        }
        // Not leaveFarTraffic or leaveFarPeople: the original's leave where it has no ground loaded, and there isn't any here either.
        movePeople(ride);
        moveTraffic(ride);
        endRaceStep(ride);
        copy.world.step++;  // the original counts at the end of a frame
        return catch_up_events;
    }

    u32 seed() { return m_cpu.read32(m_memory.global("s_rand_seed")); }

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

    OriginalRace& m_race;
    GameMemory& m_memory;
    Cpu& m_cpu;
    const WorldMap* m_map = nullptr;
    std::array<bool, MAX_PLAYERS> m_can_load{};
    std::vector<bool> m_is_loaded;       // before RR_worldLoadAround
    std::vector<std::size_t> m_dropped;  // by it, in this step
    std::vector<bool> m_was_loaded;
    std::vector<bool> m_was_thrown_out;

public:
    RaceCopy copy;
};

void print(const std::vector<Difference>& differences) {
    constexpr std::size_t MOST_SHOWN = 14;
    for (std::size_t i = 0; i < std::min(differences.size(), MOST_SHOWN); i++) {
        std::printf("      %s: original %s, ours %s\n", differences[i].member.c_str(), differences[i].original.c_str(), differences[i].ours.c_str());
    }
}

std::mutex s_printing;

// --- Frames ---

bool compareFrames(const OriginalGame& game, RaceSetup setup) {
    constexpr int MOST_SHOWN = 2;
    OriginalRace race(game, setup);
    Follower follower(race);
    int frames = 0, different = 0;
    bool is_in_update = false;
    // Not a wrapper: it can wait until something is loaded.
    follower.probe("RR_raceUpdate", [&] {
        follower.beginFrame();
        follower.noteMap();
        follower.readRace();
        is_in_update = true;
    });
    follower.probe("RR_racePost", [&] {
        if (!is_in_update) {
            return;
        }
        is_in_update = false;
        std::vector<RideEvent> events;
        follower.updateOnly(events);
        const std::vector<Difference> differences = follower.compare();
        frames++;
        if (!differences.empty() && different++ < MOST_SHOWN) {
            const std::scoped_lock lock(s_printing);
            std::printf("    \"%s\" after %.2f s: %zu members differ\n", setup.name.c_str(), race.raceSeconds(), differences.size());
            print(differences);
        }
    });
    race.start();
    while (race.step()) {
    }
    const std::scoped_lock lock(s_printing);
    std::printf("  frames of \"%s\": %d, %d with differences\n", setup.name.c_str(), frames, different);
    return different == 0 && frames > 0;
}

// --- Rides ---

struct RideSetup {
    RaceSetup race;
    int players = 1;           // all with the same controller
    float push_seconds = 0;    // so often somebody is thrown; 0: never
    bool is_brawl = false;     // everybody gets new weapons all the time, and the player rides at the others
    bool is_tough = false;     // the player's bike doesn't break: in Cop Mode one crash would be the end
    int least_seconds = 20;    // a shorter ride says too little
    bool needs_chase = false;  // police cars must chase somebody although there is no other traffic
};

struct RideCount {
    int crashes = 0, put_back = 0, thrown_off = 0, finished = 0, hunting = 0, blows = 0, kicked = 0, jammed = 0, stolen = 0, dazed = 0, picked_up = 0, computer_thrown = 0;
    std::size_t most_vehicles = 0;  // at once; the original has room for 20
    int people_run_over = 0, people_struck = 0;
    int police_came = 0, busted = 0, police_blows = 0;
    std::set<std::pair<u32, int>> computer_hits, player_hits, not_avoided;  // who, and the vehicle's number
    std::set<int> chasing;  // police cars, by their numbers
};

// Whether it is one of those that this computer rider is meant to run into: RR_cpuAvoidTraffic.
bool isNotAvoided(const World& world, const Rider& rider, const Vehicle& vehicle) {
    const DriveStyle* const drive = world.content.riders.drive_styles.find(rider.character.drive);
    return rider.control == RiderControl::COMPUTER && drive != nullptr && vehicle.number % drive->ignored_traffic == static_cast<int>(rider.machine.racer.index) + 8;
}

// Full of ideas, but along the road most of the time. Looks at our race, which is the original's too.
class LivelyDriver {
public:
    LivelyDriver(u32 seed, bool is_brawler) : m_is_brawler(is_brawler) { m_random.seed = seed; }

    Controller drive(const World& world, int frame, int frames_per_second) {
        if (frame >= m_next_change) {
            const auto chance = [&](int percent) { return RR_randI(m_random, 100) < percent; };
            m_next_change = frame + frames_per_second * (1 + RR_randI(m_random, 4));
            m_offset = chance(70) ? RR_randF(m_random, 10) - 5 : RR_randF(m_random, 60) - 30;
            m_stunt = chance(15) ? Controller::A : chance(12) ? Controller::B : 0;
            m_stick_y = static_cast<s8>(chance(30) ? RR_randI(m_random, 160) - 80 : 0);
        }
        if (frame >= m_next_blow) {
            constexpr u16 BLOWS[] = {RACE_BUTTON_PUNCH, RACE_BUTTON_BACKHAND, RACE_BUTTON_KICK, RACE_BUTTON_PUNCH | RACE_BUTTON_BACKHAND, RACE_BUTTON_TAUNT, RACE_BUTTON_NEXT_WEAPON, 0};
            m_blow = m_blow != 0 ? u16(0) : BLOWS[RR_randI(m_random, 7)];
            m_next_blow = frame + 1 + RR_randI(m_random, frames_per_second / 2);
        }
        const Rider& self = *world.riders.find({0, 1});
        const Rider* const nearest = world.riders.find(self.body.nearest);
        const bool is_after_him = m_is_brawler && nearest != nullptr && self.body.nearest_distance < 40;
        RiderInput input = roadInput(world, self, is_after_him ? nearest->path.road_offset + (m_offset > 0 ? 0.8f : -0.8f) : m_offset);
        if (is_after_him && self.info.ahead != self.body.nearest && self.body.nearest_distance > 2) {
            input.throttle = 0;  // let him come
        }
        Controller controller;
        controller.stick_x = input.steer;
        controller.stick_y = m_stick_y;
        controller.buttons = static_cast<u16>(m_stunt | m_blow | (input.throttle != 0 ? Controller::Z : 0) | (input.buttons.has(RideButton::BRAKE) ? Controller::R : 0));
        return controller;
    }

private:
    bool m_is_brawler;
    Random m_random;
    int m_next_change = 0;
    float m_offset = 0;
    int m_next_blow = 0;
    u16 m_blow = 0;
    u16 m_stunt = 0;
    s8 m_stick_y = 0;
};

// The same push for a bike in both races.
void push(OriginalRace& race, World& world, Random& random, int riders) {
    const u32 number = static_cast<u32>(RR_randI(random, riders));
    Rider& rider = *world.riders.find({number, 1});
    Cpu& cpu = race.console().cpu;
    const u32 body = cpu.read32(race.memory().racerAddress(static_cast<int>(number)) + at::Racer::bike.offset) + at::Bike::body.offset;
    rider.machine.body.vel.z = 3 + RR_randF(random, 7);
    cpu.writeFloat(body + at::Body::vel.offset + 8, rider.machine.body.vel.z);
    float* const spin[] = {&rider.machine.body.ang_mom.x, &rider.machine.body.ang_mom.y, &rider.machine.body.ang_mom.z};
    for (u32 i = 0; i < 3; i++) {
        *spin[i] += RR_randF(random, 120) - 60;
        cpu.writeFloat(body + at::Body::ang_mom.offset + 4 * i, *spin[i]);
    }
}

// The same new weapon in the hand of everybody in both races.
void arm(OriginalRace& race, World& world, Random& random) {
    Cpu& cpu = race.console().cpu;
    for (auto [id, rider] : world.riders) {
        if (rider.body.attack.attacking) {
            continue;
        }
        const u32 racer = race.memory().racerAddress(static_cast<int>(id.index));
        const int weapon = 1 + RR_randI(random, WEAPON_COUNT - 1);
        const u8 count = weapon == static_cast<int>(Weapon::HANDS) ? 0 : 1;
        rider.body.attack.selected = static_cast<Weapon>(weapon);
        rider.machine.weapon_count.values[weapon] = count;
        cpu.write32(cpu.read32(racer + at::Racer::rider.offset) + at::Rider::weapon_selected.offset, static_cast<u32>(weapon));
        cpu.write16(cpu.read32(racer + at::Racer::bike.offset) + at::Bike::weapon_count.offset + 2 * static_cast<u32>(weapon), count);
    }
}

bool compareRide(const OriginalGame& game, RideSetup setup, std::vector<SceneryHit>* all_hits = nullptr) {
    const int frames_per_second = setup.race.frames_per_second;
    OriginalRace race(game, setup.race);
    Cpu& cpu = race.console().cpu;
    GameMemory& memory = race.memory();
    int frame = 0;
    Follower follower(race);
    follower.takeThoseWhoLeave();
    follower.watchLoading();
    follower.probe("RR_raceGridSetup", [&] {
        constexpr u32 PORT = 0x4, VIEW = 0x8, UPDATE = 0x108;
        cpu.write32(memory.global("g_player_count"), static_cast<u32>(setup.players));
        if (setup.players > 1 && setup.race.multi_players == 0) {
            constexpr u32 EXTRA = 3;  // as RR_raceSetupMulti
            cpu.write32(memory.global("g_pickup_extra"), EXTRA);
            cpu.write32(memory.global("g_pickup_max"), cpu.read32(memory.global("g_pickup_max")) + EXTRA);
        }
        if (setup.race.multi_players > 0) {
            // It gives the first four a view each, and whoever has one takes a random number when they fall. The menus would
            // have set how many there are.
            for (int i = setup.players; i < MAX_PLAYERS; i++) {
                cpu.write32(memory.racerAddress(i) + VIEW, static_cast<u32>(-1));
            }
        }
        for (int i = 1; i < setup.players; i++) {
            cpu.write16(memory.racerAddress(i) + at::Racer::is_cpu.offset, 0);
            cpu.write32(memory.racerAddress(i) + PORT, 0);
            cpu.write32(memory.racerAddress(i) + VIEW, static_cast<u32>(i));  // his fall draws a camera
            cpu.write32(memory.racerAddress(i) + UPDATE, memory.global("RR_racerFollowPath"));
        }
    });
    follower.probe("RR_raceTick", [&] { follower.beginFrame(); });
    bool is_riding = false;
    // The time that somebody is stunned or blinded is counted where the figures are posed. With one view that is after
    // the step, with several while the first is drawn, before the next step. That comes to the
    // same, but not at the end of a frame, where we compare: so here the original does it as with one.
    bool is_in_step = false;
    follower.probe("RR_racePost", [&] { is_in_step = false; });
    follower.wrap("RR_ridersAnimate", [&](u32 address) {
        const u32 view_at = memory.global("g_view_current");
        const u32 view = cpu.read32(view_at);
        if (setup.players > 1) {
            cpu.write32(view_at, is_in_step ? 0 : 1);
        }
        race.console().runWrapped(address);
        cpu.write32(view_at, view);
    });
    follower.probe("RR_raceUpdate", [&] {
        is_in_step = true;
        follower.beginUpdate();
        if (is_riding) {
            follower.forgetLostTriangles();
        }
    });
    follower.wrap("RR_cameraSetupSingle", [&](u32 address) {
        race.console().runWrapped(address);
        if (setup.players > 1) {
            cpu.write32(memory.global("g_split_screen"), 2);  // four views: ground is loaded around each player
        }
    });
    std::optional<SceneryHits> hits;
    if (all_hits != nullptr) {
        hits.emplace(race);
    }
    race.start();
    World& world = follower.copy.world;
    LivelyDriver driver(setup.race.seed, setup.is_brawl);
    Random random{setup.race.seed * 31};
    RideCount count;
    std::array<int, 14> frames_in_state{};
    bool is_same = true;
    follower.beginFrame();
    race.step();  // the first RR_raceTick of all: until then the original's order isn't set up
    follower.readRace();
    is_riding = true;
    world.bugs = OriginalBugs::defaults(BugScope::IN_RACE);
    if (setup.is_tough) {
        constexpr float TOUGH = 100000;
        world.riders.find({0, 1})->machine.max_health = TOUGH;
        cpu.writeFloat(cpu.read32(memory.racerAddress(0) + at::Racer::bike.offset) + at::Bike::max_health.offset, TOUGH);
    }
    race.drive = [&] { return driver.drive(world, frame, frames_per_second); };
    for (;; frame++) {
        const int push_frames = static_cast<int>(setup.push_seconds * static_cast<float>(frames_per_second));
        if (push_frames != 0 && frame > 5 * frames_per_second && frame % push_frames == 0) {
            push(race, world, random, setup.race.riders);
        }
        // Nobody is out of the race for good: with full health again every ten seconds he can ride to the finish.
        if (frame % (10 * frames_per_second) == 0) {
            for (const auto [id, rider] : world.riders) {
                rider.machine.health = rider.machine.max_health;
                cpu.writeFloat(cpu.read32(memory.racerAddress(static_cast<int>(id.index)) + at::Racer::bike.offset) + at::Bike::health.offset, rider.machine.health);
            }
        }
        if (setup.is_brawl && frame % frames_per_second == 0) {
            arm(race, world, random);
        }
        if (!race.step()) {
            break;
        }
        std::vector<RideEvent> events;
        const World before = hits ? world : World();
        follower.step(events);
        if (hits && !hits->addStep(before, events, static_cast<float>(frame) / static_cast<float>(frames_per_second))) {
            const std::scoped_lock lock(s_printing);
            std::printf("    \"%s\" frame %d: not the same hits\n", setup.race.name.c_str(), frame);
            is_same = false;
        }
        for (const RideEvent& event : events) {
            const bool is_computer = world.riders.find(event.rider) != nullptr && world.riders.find(event.rider)->control == RiderControl::COMPUTER;
            count.computer_thrown += event.kind == RideEventKind::RIDER_THROWN_OFF && is_computer ? 1 : 0;
            count.crashes += event.kind == RideEventKind::CRASH ? 1 : 0;
            count.put_back += event.kind == RideEventKind::PUT_BACK ? 1 : 0;
            count.thrown_off += event.kind == RideEventKind::RIDER_THROWN_OFF ? 1 : 0;
            count.finished += event.kind == RideEventKind::FINISH ? 1 : 0;
            count.blows += event.kind == RideEventKind::BLOW ? 1 : 0;
            count.kicked += event.kind == RideEventKind::BIKE_KICKED ? 1 : 0;
            count.jammed += event.kind == RideEventKind::WHEEL_JAMMED ? 1 : 0;
            count.stolen += event.kind == RideEventKind::WEAPON_STOLEN ? 1 : 0;
            count.dazed += event.kind == RideEventKind::STUNNED || event.kind == RideEventKind::BLINDED ? 1 : 0;
            count.picked_up += event.kind == RideEventKind::PICKED_UP ? 1 : 0;
            count.police_came += event.kind == RideEventKind::COP_COMES ? 1 : 0;
            count.busted += event.kind == RideEventKind::BUSTED ? 1 : 0;
            count.police_blows += event.kind == RideEventKind::BLOW && world.riders.find(event.rider)->info.is_cop ? 1 : 0;
            count.people_run_over += event.kind == RideEventKind::PERSON_RUN_OVER ? 1 : 0;
            count.people_struck += event.kind == RideEventKind::PERSON_KNOCKED_DOWN ? 1 : 0;
            const Vehicle* const vehicle = world.vehicles.find(event.vehicle);
            if (event.kind == RideEventKind::HIT_VEHICLE && vehicle != nullptr) {
                const Rider& rider = *world.riders.find(event.rider);
                const std::pair hit = {event.rider.index, vehicle->number};
                (rider.control == RiderControl::COMPUTER ? count.computer_hits : count.player_hits).insert(hit);
                if (isNotAvoided(world, rider, *vehicle)) {
                    count.not_avoided.insert(hit);
                }
            }
        }
        count.most_vehicles = std::max(count.most_vehicles, world.vehicles.size());
        for (const auto [id, vehicle] : world.vehicles) {
            if (vehicle.mode == DriveMode::OVERTAKE) {
                count.chasing.insert(vehicle.number);
            }
        }
        for (const auto [id, rider] : world.riders) {
            frames_in_state[static_cast<std::size_t>(rider.machine.state)] += rider.is_active ? 1 : 0;
            count.hunting += wantsToHit(rider.cpu, rider.cpu.main_target) || wantsToHit(rider.cpu, rider.cpu.near_target) ? 1 : 0;
        }
        const std::vector<Difference> differences = follower.compare();
        if (!differences.empty()) {
            const std::scoped_lock lock(s_printing);
            std::printf("    \"%s\" parts after %.2f s: %zu members differ\n", setup.race.name.c_str(), static_cast<float>(frame) / static_cast<float>(frames_per_second),
                        differences.size());
            print(differences);
            is_same = false;
            break;
        }
    }
    const std::scoped_lock lock(s_printing);
    std::printf("  ride \"%s\", %d riders, %d of them players: %s for %.1f s (%d frames); %d thrown off, %d crashes that somebody is to blame for, %d put back, %d finished; %d times somebody wanted to hit another, %d blows, %d bikes kicked, %d wheels jammed, %d weapons stolen, %d dazed, %d things picked up; %d vehicles came, at most %zu at once, %zu police cars chased, players hit %zu, computer riders %zu, %zu of them not avoided, %d left in sight; %d people came, %d run over, %d struck, %d left in sight; %d triangles lost, %d not compared; frames by state:",
                setup.race.name.c_str(), setup.race.riders, setup.players, is_same ? "the same to its end" : "the same only", static_cast<float>(frame) / static_cast<float>(frames_per_second),
                frame, count.thrown_off, count.crashes, count.put_back, count.finished, count.hunting, count.blows, count.kicked, count.jammed, count.stolen, count.dazed, count.picked_up, world.race.vehicles_spawned, count.most_vehicles, count.chasing.size(), count.player_hits.size(), count.computer_hits.size(), count.not_avoided.size(), follower.vehicles_in_sight, world.race.people_spawned, count.people_run_over, count.people_struck, follower.people_in_sight, follower.triangles_lost, follower.triangles_gone);
    for (const int frames : frames_in_state) {
        std::printf(" %d", frames);
    }
    std::printf("; %d of the computer's thrown off; police came to the roadside %d times, struck %d blows, %d busted\n", count.computer_thrown, count.police_came, count.police_blows, count.busted);
    if (hits) {
        *all_hits = hits->hits();
    }
    const bool lacks_chase = (setup.needs_chase || (setup.race.police > 0 && setup.race.traffic_per_km > 0)) && count.chasing.empty();
    if (lacks_chase) {
        std::printf("    no police car chased anybody, so this ride says nothing about them\n");
    }
    const bool lacks_police = setup.race.police > 0 && count.police_came == 0;
    if (lacks_police) {
        std::printf("    no police came on a bike, so this ride says nothing about them\n");
    }
    return is_same && !lacks_chase && !lacks_police && frame > setup.least_seconds * frames_per_second;
}

// Several at once.
template <typename Setup, typename Function>
bool runAll(const std::vector<Setup>& setups, Function function) {
    constexpr unsigned AT_ONCE = 5;
    std::atomic<std::size_t> next = 0;
    std::atomic<bool> are_right = true;
    std::vector<std::jthread> threads;
    for (unsigned i = 0; i < AT_ONCE; i++) {
        threads.emplace_back([&] {
            for (std::size_t number = next++; number < setups.size(); number = next++) {
                try {
                    if (!function(setups[number])) {
                        are_right = false;
                    }
                } catch (const std::exception& stopped) {
                    const std::scoped_lock lock(s_printing);
                    std::printf("  number %zu stopped: %s\n", number, stopped.what());
                    are_right = false;
                }
            }
        });
    }
    threads.clear();
    return are_right;
}

std::vector<RideSetup> rides() {
    constexpr float LONG = 400;  // seconds: to the finish
    return {
        {{.name = "level 1", .track = 0, .level = RaceLevel::LEVEL_1, .bike = 0, .police = 0, .traffic_per_km = 9, .people_per_km = 3, .seed = 1, .seconds = LONG}},
        {{.name = "level 2, 25 frames", .track = 5, .level = RaceLevel::LEVEL_2, .bike = 3, .police = 0, .traffic_per_km = 1.5f, .people_per_km = 1, .seed = 2, .seconds = LONG, .frames_per_second = 25}},
        {{.name = "level 3, cruiser, 20 frames", .track = 17, .level = RaceLevel::LEVEL_3, .bike = 17, .police = 0, .traffic_per_km = 5, .people_per_km = 2.5f, .seed = 3, .seconds = LONG, .frames_per_second = 20}},
        {{.name = "level 4, thrown", .track = 21, .level = RaceLevel::LEVEL_4, .bike = 14, .police = 0, .traffic_per_km = 9, .people_per_km = 3, .seed = 4, .seconds = LONG}, 1, 1.5f},
        {{.name = "level 5, thrown", .track = 11, .level = RaceLevel::LEVEL_5, .bike = 9, .police = 0, .traffic_per_km = 1.5f, .people_per_km = 1, .seed = 5, .seconds = LONG}, 1, 3},
        {{.name = "scooters, 60 frames", .track = 30, .level = RaceLevel::SCOOTER, .bike = 23, .police = 0, .traffic_per_km = 5, .people_per_km = 2.5f, .seed = 6, .seconds = LONG, .frames_per_second = 60}, 1, 4},
        {{.name = "insanity, thrown", .track = 35, .level = RaceLevel::INSANITY, .bike = 25, .police = 0, .traffic_per_km = 9, .people_per_km = 3, .seed = 7, .seconds = LONG}, 1, 2},
        {{.name = "three laps", .track = 38, .level = RaceLevel::LEVEL_2, .mode = GameMode::THREE_LAPS, .bike = 4, .police = 0, .seed = 8, .seconds = LONG}, 1, 5},
        {{.name = "four players", .track = 14, .level = RaceLevel::LEVEL_3, .bike = 12, .police = 0, .traffic_per_km = 2, .people_per_km = 3, .seed = 9, .seconds = LONG}, 4, 4},
        {{.name = "alone", .track = 13, .level = RaceLevel::LEVEL_1, .bike = 2, .riders = 1, .police = 0, .traffic_per_km = 9, .people_per_km = 1, .seed = 10, .seconds = LONG}, 1, 6},
        {{.name = "brawl", .track = 9, .level = RaceLevel::LEVEL_2, .bike = 5, .police = 0, .traffic_per_km = 1.5f, .people_per_km = 3, .seed = 11, .seconds = LONG}, 1, 0, true},
        {{.name = "brawl of four", .track = 25, .level = RaceLevel::LEVEL_1, .bike = 16, .police = 0, .traffic_per_km = 2, .people_per_km = 2.5f, .seed = 12, .seconds = LONG, .frames_per_second = 25}, 4, 0, true},
        {{.name = "deathmatch", .track = 41, .level = RaceLevel::LEVEL_3, .mode = GameMode::DEATHMATCH, .bike = 8, .police = 0, .traffic_per_km = 2, .people_per_km = 3, .seed = 13, .seconds = 200}, 4, 0, true},
        {{.name = "tag", .track = 40, .level = RaceLevel::LEVEL_4, .mode = GameMode::TAG, .bike = 18, .police = 0, .traffic_per_km = 2, .people_per_km = 3, .seed = 14, .seconds = 200}, 4, 0, true},
        // Police cars that chase only come where there are police. Without other traffic all vehicles are police cars.
        {{.name = "police cars and others", .track = 17, .level = RaceLevel::LEVEL_4, .bike = 9, .police = 2, .traffic_per_km = 1.5f, .people_per_km = 3, .seed = 15, .seconds = LONG}},
        {{.name = "only police cars", .track = 21, .level = RaceLevel::LEVEL_3, .bike = 12, .police = 2, .seed = 16, .seconds = LONG}, 1, 5, false, false, 20, true},
        // Police on bikes: three, who come again further on when they have crashed.
        {{.name = "police", .track = 3, .level = RaceLevel::LEVEL_2, .bike = 5, .police = 3, .people_per_km = 1, .seed = 21, .seconds = LONG}},
        {{.name = "police, thrown", .track = 23, .level = RaceLevel::LEVEL_5, .bike = 9, .riders = 7, .police = 3, .seed = 22, .seconds = LONG, .frames_per_second = 25}, 1, 1.5f},
        {{.name = "brawl with police", .track = 15, .level = RaceLevel::LEVEL_1, .bike = 1, .police = 3, .seed = 23, .seconds = LONG}, 1, 0, true},
        // The player is the police.
        {{.name = "cop mode", .track = 31, .level = RaceLevel::COP, .mode = GameMode::COP, .bike = 31, .police = 1, .seed = 24, .seconds = LONG}, 1, 0, true, true},
        {{.name = "cop mode with police", .track = 7, .level = RaceLevel::COP, .mode = GameMode::COP, .bike = 31, .police = 3, .people_per_km = 1, .seed = 27, .seconds = LONG}, 1, 4, true, true},
        {{.name = "cop mode until a crash", .track = 15, .level = RaceLevel::COP, .mode = GameMode::COP, .bike = 31, .riders = 7, .police = 1, .seed = 26, .seconds = LONG}, 1, 0, false, false, 10},
        // More than there is room for, so that some don't come: vehicles, and people.
        {{.name = "too many vehicles", .track = 35, .level = RaceLevel::LEVEL_2, .bike = 3, .police = 0, .traffic_per_km = 60, .people_per_km = 60, .seed = 17, .seconds = LONG}},
        // With the original's setup for several players, which puts people near the start.
        {{.name = "ped hunt", .track = 9, .level = RaceLevel::LEVEL_1, .mode = GameMode::PED_HUNT, .bike = 6, .police = 0, .people_per_km = 6, .seed = 18, .seconds = LONG, .multi_players = 2}, 2},
        {{.name = "ped hunt, thrown", .track = 0, .level = RaceLevel::LEVEL_1, .mode = GameMode::PED_HUNT, .bike = 15, .riders = 7, .police = 0, .people_per_km = 6, .seed = 19, .seconds = LONG, .multi_players = 2}, 2, 4},
        {{.name = "ped hunt with traffic", .track = 17, .level = RaceLevel::LEVEL_3, .mode = GameMode::PED_HUNT, .bike = 9, .riders = 4, .police = 0, .traffic_per_km = 9, .people_per_km = 12, .seed = 20, .seconds = LONG, .multi_players = 2}, 2},
    };
}

// --- Hits ---

// Tracks of all kinds: short ones, the longest with too many obstacles, paths over 10 km, circuits over several laps.
std::vector<RideSetup> hitRides(const OriginalGame& game) {
    constexpr int BIKES[] = {0, 3, 17, 14, 9, 4, 12, 2, 5, 16};
    std::vector<RideSetup> setups;
    for (int track = 0; track < static_cast<int>(game.content.tracks.size()); track++) {
        const TrackKind* const kind = game.content.tracks.find(baseId(AssetKind::TRACK, track));
        if (kind == nullptr || !kind->path) {
            continue;
        }
        const bool is_circuit = kind->path->start != 0;
        const bool is_long = kind->path->path_length > 10000;
        if (!is_circuit && !is_long && track % 4 != 0) {
            continue;
        }
        const auto number = static_cast<u32>(setups.size());
        setups.push_back({{.name = std::format("track {}, {:.1f} km{}", track, kind->path->path_length / 1000, is_circuit ? ", three laps" : ""), .track = track,
                           .level = static_cast<RaceLevel>(number % 5), .mode = is_circuit ? GameMode::THREE_LAPS : GameMode::THRASH, .bike = BIKES[number % std::size(BIKES)],
                           .police = 0, .seed = 100 + number, .seconds = 700, .frames_per_second = 25}});
    }
    return setups;
}

bool compareHits(const OriginalGame& game, const std::vector<RideSetup>& setups) {
    std::vector<std::vector<SceneryHit>> hits(setups.size());
    std::vector<std::size_t> numbers;
    for (std::size_t i = 0; i < setups.size(); i++) {
        numbers.push_back(i);
    }
    const bool is_right = runAll(numbers, [&](std::size_t i) { return compareRide(game, setups[i], &hits[i]); });
    const auto print_counts = [](const char* what, const HitSummary::Counts& counts) {
        std::printf("    %-46s", what);
        for (const int count : counts) {
            std::printf(" %6d", count);
        }
        std::printf("\n");
    };
    const auto print_all = [&](const std::string& name, const HitSummary& sum) {
        std::printf("  %s: %d hits, %d of them hard, %d in later rounds, %d before they had wanted to ride anywhere; and %d by bikes without a rider\n", name.c_str(), sum.all, sum.hard,
                    sum.later_rounds, sum.at_start, sum.without_rider);
        print_counts("", sum.by_reason);
        print_counts("off the road already", sum.off_road);
        print_counts("a target set where they wanted to ride", sum.after_target);
        print_counts("touched by somebody within 2 s", sum.touched);
        print_counts("sliding, in the air or on one wheel", sum.tumbling);
        print_counts("two or more hit the same within 3 s", sum.together_by_reason);
        std::printf("    together: %d times, up to %d riders, %d times with a target; %d times a rider hit another thing within 3 s\n", sum.together, sum.most_together, sum.together_after_target,
                    sum.several_things);
    };
    std::printf("The columns:");
    for (const char* const reason : HIT_REASONS) {
        std::printf(" [%s]", reason);
    }
    std::printf("\n");
    std::vector<SceneryHit> all;
    float later = 0;  // so that no two races are at the same time
    for (std::size_t i = 0; i < setups.size(); i++) {
        print_all(setups[i].race.name, summarize(hits[i]));
        for (SceneryHit hit : hits[i]) {
            hit.seconds += later;
            all.push_back(hit);
        }
        later += 10000;
    }
    const HitSummary sum = summarize(all);
    print_all("all races", sum);
    for (const auto& [kind, counts] : sum.by_kind) {
        const ObjectKind& known = game.map.object_kinds[static_cast<std::size_t>(kind)];
        print_counts(std::format("{} {}", kind, known.model.text()).c_str(), counts);
    }
    return is_right;
}

}  // namespace

int main(int argc, char** argv) {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        std::puts("whole_ride_test skipped: no ROM");
        return 0;
    }
    const std::string part = argc > 1 ? argv[1] : "";
    bool is_right = true;
    if (part == "hits") {
        std::vector<RideSetup> all = hitRides(*game);
        if (argc > 2) {
            all = {all.at(static_cast<std::size_t>(std::atoi(argv[2])))};
        }
        is_right = compareHits(*game, all);
        std::printf("whole_ride_test hits %s\n", is_right ? "passed" : "FAILED");
        return is_right ? 0 : 1;
    }
    if (part != "rides") {
        std::vector<RaceSetup> races(standardRaces().begin(), standardRaces().end());
        for (std::size_t i = 0; i < races.size(); i += 2) {
            races[i].traffic_per_km = 9;
        }
        races.push_back({.name = "circuit", .track = 38, .level = RaceLevel::LEVEL_2, .mode = GameMode::THREE_LAPS, .bike = 4, .driver = Driver::WILD, .seed = 9});
        is_right = runAll(races, [&](const RaceSetup& race) { return compareFrames(*game, race); }) && is_right;
    }
    if (part != "frames") {
        std::vector<RideSetup> all = rides();
        if (argc > 2) {
            all = {all.at(static_cast<std::size_t>(std::atoi(argv[2])))};
        }
        is_right = runAll(all, [&](const RideSetup& ride) { return compareRide(*game, ride); }) && is_right;
    }
    std::printf("whole_ride_test %s\n", is_right ? "passed" : "FAILED");
    return is_right ? 0 : 1;
}
