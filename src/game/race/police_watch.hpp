// What scripts hear of the police: somebody passes one of them, and their chases begin and end. Of the computer's on bikes and of
// police cars alike.
#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "game/race/standing.hpp"
#include "game/rider_id.hpp"
#include "game/vehicle_id.hpp"

struct World;

enum class PoliceEventKind : std::uint8_t { SIGHT, CHASE_START, CHASE_END };

struct PoliceEvent {
    PoliceEventKind kind = PoliceEventKind::SIGHT;
    RiderId cop;    // or
    VehicleId car;
    RiderId rider;  // who passes, or whom they chase
    ChaseEnd end = ChaseEnd::CALLED_OFF;
};

// Only for whoever runs the scripts, once after each step. It compares the World with how it was, so each comes once, whether the
// race or a script has begun or ended a chase.
class PoliceWatch {
public:
    void startRace();
    std::vector<PoliceEvent> step(const World& world);

private:
    // How near somebody has come to one of them.
    struct Meeting {
        float nearest = 0;
        bool has_passed = false;
    };
    // One of them, by the slots of the riders.
    struct Known {
        RiderId cop;
        VehicleId car;
        RiderId chased;
        std::map<std::uint32_t, std::pair<RiderId, Meeting>> meetings;
    };
    void look(const World& world, Known& known, std::vector<PoliceEvent>& events) const;

    std::map<std::uint32_t, Known> m_cops, m_cars;  // by slot
};
