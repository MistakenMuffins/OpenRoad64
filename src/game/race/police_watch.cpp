#include "game/race/police_watch.hpp"

#include <utility>

#include "game/race/patrol.hpp"
#include "game/race/police.hpp"
#include "game/traffic/traffic.hpp"
#include "game/world.hpp"

namespace {

// Of a chase that isn't one any more.
ChaseEnd howEnded(const World& world, RiderId chased, const Rider* cop, const Vehicle* car, bool is_car) {
    if (cop != nullptr && !isComputersPolice(*cop)) {
        return ChaseEnd::CALLED_OFF;  // a player has taken over
    }
    if (cop != nullptr && cop->police.duty != PoliceDuty::NONE) {
        return cop->police.last_end;
    }
    if (car != nullptr && car->chase != CarChase::USUAL) {
        return car->last_end;
    }
    if (car != nullptr && car->is_free) {
        return ChaseEnd::CALLED_OFF;  // a mod has taken it over
    }
    // The usual ones: nobody writes it down for them.
    if (cop == nullptr && car == nullptr) {
        return is_car ? ChaseEnd::LOST : ChaseEnd::CALLED_OFF;  // the police cars that are far from every player leave
    }
    if (cop != nullptr && !cop->is_active) {
        return ChaseEnd::CALLED_OFF;
    }
    if (cop != nullptr && cop->machine.tumbling) {
        return ChaseEnd::CRASHED;
    }
    const Rider* const rider = world.riders.find(chased);
    if (rider == nullptr || !rider->info.racing) {
        return rider != nullptr && rider->info.busted ? ChaseEnd::CAUGHT : ChaseEnd::LOST;
    }
    const bool has_given_up = cop != nullptr ? cop->controls_filter == ControlsFilter::NO_CONTROLS : !(car->chase_time > 0);
    return has_given_up ? ChaseEnd::GAVE_UP : ChaseEnd::LOST;
}

}  // namespace

void PoliceWatch::startRace() {
    m_cops.clear();
    m_cars.clear();
}

std::vector<PoliceEvent> PoliceWatch::step(const World& world) {
    std::vector<PoliceEvent> events;
    // Those who have left the World end their chases too, before another one gets their slot.
    const auto lookAtOld = [&](std::map<std::uint32_t, Known>& all, const auto& is_there) {
        for (auto entry = all.begin(); entry != all.end();) {
            if (is_there(entry->second)) {
                ++entry;
                continue;
            }
            look(world, entry->second, events);
            entry = all.erase(entry);
        }
    };
    lookAtOld(m_cops, [&](const Known& known) { return world.riders.find(known.cop) != nullptr; });
    lookAtOld(m_cars, [&](const Known& known) { return world.vehicles.find(known.car) != nullptr; });
    for (const auto [id, rider] : world.riders) {
        // Whom a player has taken over ends the chase, if there was one, and is forgotten.
        const auto before = m_cops.find(id.index);
        if (!isComputersPolice(rider)) {
            if (before != m_cops.end()) {
                look(world, before->second, events);
                m_cops.erase(before);
            }
        } else {
            Known& known = m_cops[id.index];
            known.cop = id;
            look(world, known, events);
        }
    }
    for (const auto [id, vehicle] : world.vehicles) {
        if (vehicle.kind == VehicleKind::POLICE_CAR) {
            Known& known = m_cars[id.index];
            known.car = id;
            look(world, known, events);
        }
    }
    return events;
}

void PoliceWatch::look(const World& world, Known& known, std::vector<PoliceEvent>& events) const {
    constexpr float NEAR = 30;       // metres
    constexpr float AWAY = 60;       // then it counts as another meeting
    constexpr float FURTHER = 1;     // than the nearest: they have passed
    const Rider* const cop = world.riders.find(known.cop);
    const Vehicle* const car = world.vehicles.find(known.car);
    const auto tell = [&](PoliceEventKind kind, RiderId rider, ChaseEnd end = {}) { events.push_back({kind, known.cop, known.car, rider, end}); };

    // The usual ones are after whoever is the first, and that isn't another chase each time.
    const RiderId now = cop != nullptr ? chasedBy(world, *cop) : car != nullptr ? chasedBy(world, *car) : RiderId();
    const bool is_usual = cop != nullptr ? cop->police.duty == PoliceDuty::NONE : car != nullptr && car->chase == CarChase::USUAL;
    const Rider* const before = world.riders.find(known.chased);
    const bool is_the_same = known.chased == now || (is_usual && now && before != nullptr && before->info.racing);
    if (!is_the_same) {
        if (known.chased) {
            tell(PoliceEventKind::CHASE_END, known.chased, now ? (before != nullptr && before->info.busted ? ChaseEnd::CAUGHT : ChaseEnd::CALLED_OFF) : howEnded(world, known.chased, cop, car, static_cast<bool>(known.car)));
        }
        if (now) {
            tell(PoliceEventKind::CHASE_START, now);
        }
        known.chased = now;
    }

    const bool can_see = car != nullptr || (cop != nullptr && isComputersPolice(*cop) && isOnRoad(*cop));
    if (!can_see) {
        known.meetings.clear();
        return;
    }
    const Vec3f& place = car != nullptr ? car->body.pos : cop->machine.body.pos;
    for (const auto [id, rider] : world.riders) {
        const float distance = RR_vec3Distance(rider.body.body.pos, place);
        if (!rider.info.racing || !(distance < AWAY)) {
            known.meetings.erase(id.index);
            continue;
        }
        const auto [entry, is_new] = known.meetings.try_emplace(id.index, id, Meeting{distance});
        auto& [who, meeting] = entry->second;
        if (who != id) {
            entry->second = {id, Meeting{distance}};
        }
        if (distance < meeting.nearest) {
            meeting.nearest = distance;
        } else if (!meeting.has_passed && meeting.nearest < NEAR && distance > meeting.nearest + FURTHER) {
            meeting.has_passed = true;
            // Whom they are after they know already.
            if (id != known.chased && !(is_usual && known.chased)) {
                tell(PoliceEventKind::SIGHT, id);
            }
        }
    }
}
