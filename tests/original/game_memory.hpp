// The original's race in the interpreter's RAM, as our World and back.
//
// The members are matched up in one place, game_memory.cpp: there is one function for each struct, and it
// serves to read, to write and to compare. Who adds a member to our types adds one line there and one in
// layout.inc.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "assets/assets.hpp"
#include "console.hpp"
#include "game/physics/ride.hpp"
#include "layout.hpp"

// What every race of a test shares: it takes a moment to load.
struct OriginalGame {
    Program program;
    std::string rom_path;
    WorldMap map;     // without what is only drawn
    Content content;  // the bikes, the tracks and all tuning
};
// Throws std::runtime_error if a file is missing.
std::shared_ptr<const OriginalGame> loadOriginalGame(const std::string& elf_path, const std::string& names_path, const std::string& rom_path);

struct Difference {
    std::string member;  // "racer 3 bike.wheel[0].omega"
    std::string original;
    std::string ours;
};

class Exchange;  // game_memory.cpp

// The original's race as our World. Reading and comparing all of it takes long, so it remembers what the
// two sides looked like when they were last known to be the same: a racer who has the same bytes on both
// sides since then still is.
class RaceCopy {
public:
    World world;

private:
    friend class GameMemory;
    struct Known {
        bool is_same = false;
        std::vector<u8> original;  // his Bike and Rider in RAM
        Bike machine;
        RiderBody body;
    };
    std::vector<Known> m_known;
    int m_map_version = 0;
    u32 m_obstacles = 0;  // the original's first
    u32 m_track = ~0u;  // the original's number of World::track
};

class GameMemory {
public:
    static constexpr int MAX_RACERS = 14;

    GameMemory(Console& console, const OriginalGame& game);

    // --- The whole race ---

    // A race with all 14 riders, of which only those in the original's race mean anything. RiderId number
    // i is g_racers[i].
    RaceCopy makeCopy() const;
    void read(RaceCopy& copy);
    // What was found of the ground isn't written, except that nothing was found.
    void write(RaceCopy& copy);
    std::vector<Difference> compare(RaceCopy& copy);
    StepLength stepLength();
    // Everything of the world map that the original has loaded right now. In the original there is no
    // ground elsewhere.
    const WorldMap& map();
    bool isCellLoaded(std::size_t cell) const;  // now, by its place in the map

    // --- Single things, by their address ---

    // Nobody for 0 and for whatever isn't in g_racers.
    RiderId riderAt(u32 racer_address) const;
    RiderId riderOfBike(u32 bike_address);
    RiderId riderOfBody(u32 rider_address);  // of a Rider
    // The original keeps vehicles by their address, ours is the one with the same number. Nobody for 0 and for one that has
    // left the race.
    VehicleId vehicleAt(const World& world, u32 traffic_address) const;
    u32 vehicleAddress(const World& world, VehicleId id) const;  // 0 if the original has none like that
    std::vector<u32> vehicleAddresses() const { return ownersOf(m_traffic.insts); }  // all in the race, the oldest first
    PersonId personAt(const World& world, u32 prop_address) const;  // the same for people
    u32 personAddress(const World& world, PersonId id) const;
    std::vector<u32> personAddresses() const { return ownersOf(m_people.insts); }
    u32 racerAddress(int racer) const { return m_racers + static_cast<u32>(racer) * at::Racer::SIZE; }
    bool isRacing(int racer);
    // The member of a rider in the race that is at that address in the original, or null.
    Vec3f* findVec3(World& world, u32 address);
    float* findNumber(World& world, u32 address);
    void readBody(u32 address, Body& body);
    void writeBody(u32 address, Body& body);
    std::vector<Difference> compareBody(u32 address, Body& body, const std::string& name);
    void readPoint(u32 address, GroundPoint& point);
    void writePoint(u32 address, GroundPoint& point);
    std::vector<Difference> comparePoint(u32 address, GroundPoint& point, const std::string& name);

    u32 global(const char* name) const { return m_game.program.address(name); }
    Console& console() { return m_console; }
    const OriginalGame& game() const { return m_game; }
    // From the first of its three pointers. None if the original has thrown out that cell since: then it
    // reads whatever is there now, if it still looks.
    GroundTriangle triangleAt(u32 address);
    // Whether the original has the ground there. COMING: it is about to load it, but hasn't yet.
    enum class GroundState { MISSING, COMING, LOADED };
    GroundState groundAt(const Vec3f& place) const;

private:
    friend class Exchange;

    // A corner of the ground in RAM.
    struct Corner {
        std::int32_t cell = GroundTriangle::NO_CELL;
        std::uint32_t number = 0;
        u32 data = 0;  // the address that the cell had
    };
    void addCorners(int cell, u32 data);
    void findScenery();
    void readPlacedObjects(World& world);  // the signs; what lies there to be picked up comes later
    template <typename T>
    T* findMember(World& world, u32 address);
    void exchangeRace(Exchange& exchange, RaceCopy& copy);
    void exchangePickups(Exchange& exchange, RaceState& race);
    void exchangePlans(Exchange& exchange, World& world);
    std::vector<u32> ownersOf(u32 insts) const;
    void exchangePeople(Exchange& exchange, World& world);
    void exchangeTraffic(Exchange& exchange, World& world);
    void exchangeStanding(Exchange& exchange, RaceCopy& copy);
    void exchangeCharacter(Exchange& exchange, World& world, ::Rider& rider, u32 racer);
    void exchangeNextAttack(Exchange& exchange, AttackMove& ours);
    void exchangeCpu(Exchange& exchange, const World& world, ::Rider& rider, u32 number);
    void readObstacles(RaceCopy& copy);
    ControlsFilter filterAt(u32 function) const;
    bool isKnownSame(const RaceCopy& copy, int racer, u32 bike, u32 body);
    void setKnownSame(RaceCopy& copy, int racer, u32 bike, u32 body);

    Console& m_console;
    const OriginalGame& m_game;
    WorldMap m_map;
    std::vector<u32> m_cell_data;   // address of each cell's file; 0: not loaded
    std::vector<u32> m_scenery_data;  // the same for its scenery, which comes from a file of its own
    std::vector<Corner> m_corners;  // by address / 8
    int m_map_version = 0;          // counts the changes of m_cell_data
    u32 m_racers;
    u32 m_scenery_cells, m_object_insts;
    u32 m_grid_cells, m_rand_seed, m_speed_class, m_game_mode, m_attack_moves, m_damage_x2_all, m_damage_x4_all, m_most_pickups, m_frame_dt, m_frame_dt_sq, m_frame_rate, m_state_time, m_state_frames;
    struct StandingAddresses {
        u32 way_angle, race_order, race, score_order, clock, last_finish_time, can_put_back;
        u32 track_index, racer_count, player_count, state, state_next;
    } m_standing;
    struct CpuAddresses {
        u32 frame_count, attacks, stuck_checks, smooth_speed, smooth_accel, next_obstacle, obstacles;
        u32 profiles, drive_styles, fight_styles, pace_styles;
    } m_riders;
    struct TrafficAddresses {
        u32 insts, order, count, spawned, police_share, race_setup;
        u32 pickup_plan, police_plan, people_plan, vehicle_plan;
    } m_traffic;
    struct PeopleAddresses {
        u32 insts, spawned, finish_events;
    } m_people;
    std::vector<u32> m_obstacles;  // the address of each of TrackPath::obstacles
};
