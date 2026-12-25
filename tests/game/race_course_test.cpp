// A race with more riders than the original has room for, some of whom come late or leave: on a made-up straight
// road, along which the riders are simply moved.
#include "game/race/race.hpp"

#include <algorithm>
#include <memory>

#include "../check_test.hpp"
#include "game/core/float_mode.hpp"
#include "game/race/put_back.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"

namespace {

constexpr float NORTH = 1.5707964f;

// 2 km to the north, with the start at 100 m and the finish at 1900 m.
WorldMap makeWorld() {
    WorldMap map;
    for (int i = 0; i <= 100; i++) {
        RoadNode node;
        node.type = i % 2 == 0 ? RoadNodeType::POINT : RoadNodeType::CONTROL_POINT;
        node.y = static_cast<float>(i) * 20;
        map.roads.nodes.push_back(node);
    }
    map.roads.ends = {0, 100};
    return map;
}

class Race {
public:
    explicit Race(const OriginalBugs& bugs = OriginalBugs::defaults(BugScope::IN_RACE)) {
        Track track;
        track.start = {0, 100, NORTH};
        track.finish = {0, 1900, NORTH};
        TrackKind kind;
        kind.path = buildTrackPath(track, {m_map, world.content.ride_tuning.surfaces});
        expect(kind.path != nullptr, "the path of a straight road");
        world.content.tracks.add(TRACK, kind);
        world.content.bikes.add(BIKE, {});
        startRace(world, TRACK);
        world.bugs = bugs;
    }

    RiderId add(RiderControl control) { return addRider(world, "Rider", BIKE, control); }
    Rider& rider(RiderId id) { return *world.riders.find(id); }

    // Everybody who may ride does, each at his own speed.
    void step() {
        const ConsoleFloats float_mode;
        std::vector<RideEvent> now;
        Ride ride(world, m_map, makeStepLength(RaceRules{}.stepSeconds()), now);
        beginRaceStep(ride);
        world.race.can_put_back = true;
        for (auto [id, rider] : world.riders) {
            if (!rider.machine.engine_off) {
                const float dist = (30 - 0.5f * static_cast<float>(id.index)) * RaceRules{}.stepSeconds();
                rider.machine.body.pos.y += dist;
                rider.body.body.pos.y += dist;
                rider.machine.odometer += dist;
            }
            if (!rider.info.finished) {
                RR_racerFollowPath(ride, rider);
            }
        }
        endRaceStep(ride);
        events.insert(events.end(), now.begin(), now.end());
    }
    void run(float seconds) {
        for (float time = 0; time < seconds; time += RaceRules{}.stepSeconds()) {
            step();
        }
    }
    bool putBack(RiderId id) {
        const ConsoleFloats float_mode;
        std::vector<RideEvent> now;
        Ride ride(world, m_map, makeStepLength(RaceRules{}.stepSeconds()), now);
        world.race.can_put_back = true;
        return RR_racerPutBack(ride, rider(id), 0, 0, false);
    }
    bool isOrderRight() {
        for (std::size_t i = 0; i < world.race.order.size(); i++) {
            const Rider* const rider = world.riders.find(world.race.order[i].rider);
            if (rider == nullptr || rider->order != static_cast<int>(i)) {
                return false;
            }
        }
        return world.race.order.size() == static_cast<std::size_t>(world.riders.size());
    }
    int count(RideEventKind kind) const { return static_cast<int>(std::ranges::count(events, kind, &RideEvent::kind)); }

    World world;
    std::vector<RideEvent> events;

private:
    static inline const TextId TRACK = *TextId::parse("base:road");
    static inline const TextId BIKE = *TextId::parse("base:bike");
    const WorldMap m_map = makeWorld();
};

void testWholeRace() {
    constexpr int RIDERS = 40;
    Race race;
    std::vector<RiderId> riders;
    for (int i = 0; i < RIDERS; i++) {
        riders.push_back(race.add(i < 3 ? RiderControl::PLAYER : RiderControl::COMPUTER));
    }
    race.step();
    expect(race.world.race.phase == RacePhase::COUNTDOWN && race.isOrderRight(), "40 riders on the grid");
    bool are_apart = true;
    for (const RiderId a : riders) {
        for (const RiderId b : riders) {
            const Vec3f gap = RR_vec3Sub(race.rider(a).machine.body.pos, race.rider(b).machine.body.pos);
            are_apart = are_apart && (a == b || RR_vec3Length(gap) > 2);
        }
    }
    expect(are_apart, "each in a place of his own");
    race.step();
    expect(countdownSign(race.world) == CountdownSign::THREE, "3 ...");
    const RiderId early = race.add(RiderControl::PLAYER);
    race.run(1);
    expect(countdownSign(race.world) == CountdownSign::TWO, "2 ...");
    expect(race.isOrderRight() && race.rider(early).machine.engine_off && race.rider(early).machine.body.pos.y < 20, "who joins in the countdown stands behind the others");
    race.run(2);
    expect(race.world.race.phase == RacePhase::RACING && countdownSign(race.world) == CountdownSign::GO, "go");

    race.run(10);
    // The original's grid has the first five at the back and the sixth in front.
    expect(race.rider(riders[5]).order == 0 && race.rider(riders[5]).place == 1, "who began in front is still the first");
    expect(race.isOrderRight() && race.rider(riders[39]).place > 30, "and the slowest far behind");

    // One leaves, another comes.
    race.world.riders.remove(riders[5]);
    const RiderId late = race.add(RiderControl::PLAYER);
    const Vec3f last_place = race.rider(race.world.race.order.back().rider).machine.body.pos;
    race.step();
    expect(race.isOrderRight(), "the order without the one and with the other");
    const Vec3f gap = RR_vec3Sub(race.rider(late).machine.body.pos, last_place);
    expect(RR_vec3Length(gap) < 6 && RR_vec3Length(gap) > 2, "who comes late rides beside the last one");
    expect(race.rider(late).info.racing && !race.rider(late).machine.engine_off, "and may ride at once");

    race.run(300);
    expect(race.world.race.phase == RacePhase::OVER, "the race ends");
    expect(race.count(RideEventKind::FINISH) == RIDERS + 1 && finishedCount(race.world) == RIDERS + 1, "all are in");
    std::vector<std::uint32_t> places;
    for (const auto [id, rider] : race.world.riders) {
        places.push_back(rider.place);
    }
    std::ranges::sort(places);
    bool is_each_once = true;
    for (std::size_t i = 0; i < places.size(); i++) {
        is_each_once = is_each_once && places[i] == i + 1;
    }
    expect(is_each_once, "each place is there once");

    const World copy = race.world;
    race.run(1);
    expect(copy.race.phase == RacePhase::OVER && copy.riders.size() == race.world.riders.size(), "nothing more happens");
}

void testEverybodyLeaves() {
    Race race;
    const RiderId only = race.add(RiderControl::PLAYER);
    race.run(4);
    race.world.riders.remove(only);
    race.run(1);
    expect(race.world.race.order.empty(), "a race without anybody");
    const RiderId next = race.add(RiderControl::PLAYER);
    race.step();
    expect(race.isOrderRight() && race.rider(next).info.racing == true, "and somebody comes again");
}

// Somebody is right behind the place where the first one is put down.
void testRoomBehind() {
    for (const bool is_kept : {true, false}) {
        OriginalBugs bugs = OriginalBugs::defaults(BugScope::IN_RACE);
        bugs.set(OriginalBug::PUT_BACK_BEFORE_OTHERS, is_kept);
        Race race(bugs);
        const RiderId first = race.add(RiderControl::PLAYER);
        const RiderId second = race.add(RiderControl::COMPUTER);
        race.run(8);
        Bike& other = race.rider(second).machine;
        other.body.speed = 60;
        race.rider(first).machine.crash_timer = 5.5f;
        expect(race.putBack(first) == is_kept, is_kept ? "the original puts one down in front of another" : "without the bug he waits until there is room");
    }
}

}  // namespace

int main() {
    testWholeRace();
    testEverybodyLeaves();
    testRoomBehind();
    return finishTest("race_course_test");
}
