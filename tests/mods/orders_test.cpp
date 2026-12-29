// What mods tell the computer's riders, in races on the ROM's tracks: do they do it, with the real physics, and does everybody who
// only has the World get the same race?
//
//     orders_test             all of it
//     orders_test ROM
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "debug/log.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/riders/cpu_rider.hpp"
#include "game/riders/pick.hpp"
#include "mods/race_scripts.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;
constexpr int RIDERS = 13;
constexpr TrackNumber TRACKS[] = {TRACK_BAYSIDE, TRACK_BUMPS_N_JUMPS, TRACK_DOUBLE_EIGHT};

int g_script_errors = 0;

void check(bool is_right, const std::string& what) { expect(is_right, what.c_str()); }

// A race of the computer's riders with a mod, as the host has it: the script runs between two steps.
class Race {
public:
    Race(const Assets& assets, const Content& content, TrackNumber track, const std::string& script, float vehicles_per_km = 0, std::uint32_t seed = 1, std::map<std::string, std::string> files = {}, std::optional<GameMode> mode = {})
        : m_map(assets.world) {
        world.content = content;
        world.random.seed = seed;
        world.rules.level = RaceLevel::LEVEL_3;
        world.rules.steps_per_second = RATE;
        world.rules.computer_riders.count = RIDERS;
        world.rules.vehicles_per_km = vehicles_per_km;
        Mod mod;
        mod.info.id = "test";
        mod.files = std::move(files);
        mod.files["main.lua"] = script;
        std::string error;
        expect(m_scripts->load({mod}, world, error), ("the script loads " + error).c_str());
        const TrackPath& path = *content.tracks.find(baseId(track))->path;
        world.rules.mode = mode ? *mode : path.start != 0 ? GameMode::ONE_LAP : GameMode::THRASH;
        if (vehicles_per_km > 0) {
            world.rules.police.most_riders = 4;
            world.rules.police.per_km = 4;
        }
        startRace(world, baseId(track));
        addComputerRiders(world);
        m_scripts->onRaceStart(world);
    }

    void step(const std::vector<RiderInput>& inputs = {}) {
        m_scripts->onStep(world);
        events.clear();
        stepRace(world, m_map, inputs, events);
    }
    // As a PC that is only told the World: after the script, and then the step without it. False if that isn't the same race.
    // The first rider is a player's: the police wait before them.
    bool stepBoth() {
        Rider& player = *world.riders.find(world.riders.idAt(0));
        player.control = RiderControl::PLAYER;
        const std::vector<RiderInput> inputs = {roadInput(world, player, 0)};
        m_scripts->onStep(world);
        World copy = rebuilt();
        events.clear();
        std::vector<RideEvent> same;
        stepRace(copy, m_map, inputs, same);
        stepRace(world, m_map, inputs, events);
        return partsOf(copy) == partsOf(world) && same.size() == events.size();
    }
    World rebuilt() const {
        World copy;
        copy.content = world.content;
        bool is_right = true;
        for (const auto& [key, part] : partsOf(world)) {
            is_right = is_right && setPart(copy, key, part);
        }
        if (!is_right || !isWhole(copy, m_map)) {
            expect(false, "every part of the race is taken back");
        }
        return copy;
    }

    const TrackPath& path() const { return *world.content.tracks.find(world.track)->path; }
    int count(RideEventKind kind) const { return static_cast<int>(std::ranges::count(events, kind, &RideEvent::kind)); }

    World world;
    std::vector<RideEvent> events;

private:
    const WorldMap& m_map;
    std::unique_ptr<RaceScripts> m_scripts = makeLuaScripts();
};

bool isRidingFreely(const Rider& rider) { return rider.info.racing && !rider.machine.tumbling && rider.path.off_since < 0; }

// --- Wheelies ---

struct Wheelies {
    int begun = 0, fell = 0, crashes = 0;
    int lifted = 0;       // with the front wheel off the ground for at least 0.2 seconds
    float highest = 0;    // degrees
};

Wheelies rideWithWheelies(Race& race, int seconds) {
    constexpr int WATCHED = 2 * RATE;
    struct Watched {
        int left = 0;
        int in_air = 0;
        bool fell = false;
    };
    std::vector<Watched> watched(race.world.riders.slotCount() + 1);
    Wheelies result;
    for (int i = 0; i < seconds * RATE; i++) {
        race.step();
        for (const RideEvent& event : race.events) {
            Watched& one = watched[event.rider.index < watched.size() ? event.rider.index : watched.size() - 1];
            if (event.kind == RideEventKind::WHEELIE && one.left == 0) {
                result.begun++;
                one = {.left = WATCHED};
            } else if (event.kind == RideEventKind::CRASH) {
                result.crashes++;
                one.fell = true;
            }
        }
        for (const auto [id, rider] : race.world.riders) {
            Watched& one = watched[id.index];
            if (one.left == 0) {
                continue;
            }
            if (rider.machine.wheel[WheelPlace::FRONT].state == WheelState::AIR && rider.machine.wheel[WheelPlace::REAR].state != WheelState::AIR && !one.fell) {
                one.in_air++;
                result.highest = std::max(result.highest, (rider.machine.terrain_pitch - rider.machine.body.euler.y) * 180 / PI);
            }
            if (--one.left == 0) {
                result.fell += one.fell;
                result.lifted += one.in_air * 5 >= RATE;
            }
        }
    }
    return result;
}

void testWheelies(const Assets& assets, const Content& content) {
    std::puts("Random wheelies by a script:");
    const std::string script = R"(events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            if rider.speed() > 12 and random.int(250) == 1 then rider.press(RideButton.WHEELIE, 0.4 + random.float(0.6)) end
        end
    end))";
    Wheelies all;
    int usual_crashes = 0;
    for (const TrackNumber track : TRACKS) {
        Race race(assets, content, track, script);
        Race usual(assets, content, track, "");
        const Wheelies one = rideWithWheelies(race, 90);
        const Wheelies without = rideWithWheelies(usual, 90);
        std::printf("      %-32s %3d wheelies, %3d lifted the wheel, %2d fell within 2 s; %2d crashes, %2d without the script (%d wheelies)\n", baseId(track).text().c_str(), one.begun, one.lifted,
                    one.fell, one.crashes, without.crashes, without.begun);
        all.begun += one.begun;
        all.lifted += one.lifted;
        all.fell += one.fell;
        all.crashes += one.crashes;
        all.highest = std::max(all.highest, one.highest);
        usual_crashes += without.crashes;
    }
    check(all.begun > 100 && all.lifted * 10 >= all.begun * 8, std::format("{} of {} lift the front wheel, by up to {:.0f} degrees", all.lifted, all.begun, all.highest));
    check(all.fell * 5 < all.begun, std::format("{} of them fell; {} crashes in all, {} without the script", all.fell, all.crashes, usual_crashes));
}

// --- Where on the road ---

struct Kept {
    int looked = 0;
    double error = 0;
    int near = 0;        // within 1.5 metres
    int right_side = 0;  // of the road's middle, as ordered
    int crashes = 0;
};

Kept keepSide(Race& race, float offset, int seconds) {
    constexpr float SETTLED = 200;  // metres
    Kept kept;
    for (int i = 0; i < seconds * RATE; i++) {
        race.step();
        kept.crashes += race.count(RideEventKind::CRASH);
        for (const auto [id, rider] : race.world.riders) {
            if (!isRidingFreely(rider) || trackPosOf(race.world, rider).dist < SETTLED) {
                continue;
            }
            const float error = std::fabs(rider.path.road_offset - offset);
            kept.looked++;
            kept.error += error;
            kept.near += error < 1.5f;
            kept.right_side += rider.path.road_offset * offset > 0;
        }
    }
    return kept;
}

void testSides(const Assets& assets, const Content& content) {
    std::puts("Riders who keep to a side of the road:");
    const auto ride = [&](TrackNumber track, float offset, const char* more) {
        Race race(assets, content, track, std::format("events.onRaceStart(function() for _, r in ipairs(race.riders()) do r.setOrders({{ offset = {}{} }}) end end)", offset, more));
        return keepSide(race, offset, 90);
    };
    for (const TrackNumber track : TRACKS) {
        for (const float offset : {-3.0f, 3.0f}) {
            // As fast as they can they are carried out of the bends, and they ride around whatever stands there.
            for (const bool is_easy : {false, true}) {
                const Kept kept = ride(track, offset, is_easy ? ", most_speed = 20" : "");
                const double looked = std::max(kept.looked, 1);
                check(kept.right_side > (is_easy ? 0.98 : 0.65) * looked && kept.near > (is_easy ? 0.85 : 0.4) * looked,
                      std::format("{} at {:+.0f} m{}: {:.1f}% on that side, {:.1f}% within 1.5 m, {:.2f} m beside it in the mean, {} crashes", baseId(track).text(), offset, is_easy ? " and at most 20 m/s" : "",
                                  100 * kept.right_side / looked, 100 * kept.near / looked, kept.error / looked, kept.crashes));
            }
        }
    }
}

// How often they run into the traffic, on the lane that comes towards them.
int hitsInTraffic(const Assets& assets, const Content& content, bool dodges) {
    Race race(assets, content, TRACK_BAYSIDE, std::format("events.onRaceStart(function() for _, r in ipairs(race.riders()) do r.setOrders({{ offset = -3, dodges = {} }}) end end)", dodges), 9);
    int hits = 0;
    for (int i = 0; i < 90 * RATE; i++) {
        race.step();
        hits += race.count(RideEventKind::HIT_VEHICLE);
    }
    return hits;
}

// --- How fast ---

struct Speeds {
    int looked = 0;
    double error = 0, sum = 0;
    float worst = 0;
};

void testSpeeds(const Assets& assets, const Content& content) {
    std::puts("A speed that they hold on straights:");
    for (const char* option : {"speed", "most_speed"}) {
        for (const float speed : {1.0f, 5.0f, 15.0f, 25.0f, 35.0f}) {
            Race race(assets, content, TRACK_BAYSIDE, std::format("events.onRaceStart(function() for _, r in ipairs(race.riders()) do r.setOrders({{ {} = {} }}) end end)", option, speed));
            std::vector<int> straight_steps(race.world.riders.slotCount());
            Speeds result;
            int crashes = 0;
            for (int i = 0; i < 120 * RATE; i++) {
                race.step();
                crashes += race.count(RideEventKind::CRASH);
                for (const auto [id, rider] : race.world.riders) {
                    // 6 seconds to get there after a bend, a crash or the start.
                    int& steps = straight_steps[id.index];
                    const bool is_straight = race.world.race.phase == RacePhase::RACING && isRidingFreely(rider) && sharpestBend(race.path(), rider.path.seg, 80) < 1 / 300.0f;
                    steps = is_straight ? steps + 1 : 0;
                    if (steps < 6 * RATE) {
                        continue;
                    }
                    const float error = std::fabs(rider.machine.body.speed - speed);
                    result.looked++;
                    result.error += error;
                    result.sum += rider.machine.body.speed;
                    result.worst = std::max(result.worst, error);
                }
            }
            const double looked = std::max(result.looked, 1);
            check(result.looked > 200 && result.error / looked < std::max(0.05 * speed, 0.7),
                  std::format("{} = {:2.0f} m/s: {:5.2f} in the mean, {:.2f} beside it, at most {:.2f}; {} steps of riders, {} crashes", option, speed, result.sum / looked, result.error / looked,
                              result.worst, result.looked, crashes));
        }
    }
}

// Ahead of a player who doesn't come along they wait, but not with a `speed`.
void testNoWaiting(const Assets& assets, const Content& content) {
    const auto meanSpeed = [&](const char* order) {
        Race race(assets, content, TRACK_BAYSIDE, std::format("events.onRaceStart(function() for _, r in ipairs(race.riders()) do r.setOrders({{ {} }}) end end)", order));
        const RiderId player = race.world.riders.idAt(0);
        race.world.riders.find(player)->control = RiderControl::PLAYER;
        double sum = 0;
        int looked = 0;
        for (int i = 0; i < 60 * RATE; i++) {
            race.step();
            for (const auto [id, rider] : race.world.riders) {
                if (id != player && i > 30 * RATE && isRidingFreely(rider)) {
                    sum += rider.machine.body.speed;
                    looked++;
                }
            }
        }
        return sum / std::max(looked, 1);
    };
    const double usual = meanSpeed(""), ordered = meanSpeed("speed = 50"), most = meanSpeed("most_speed = 50");
    check(usual < 43 && most < 43 && ordered > 47 && ordered < 52, std::format("far ahead of a player who stands: {:.1f} m/s, {:.1f} with most_speed = 50 and {:.1f} with speed = 50", usual, most, ordered));
}

// --- All controls ---

// Every 5 metres of the way: where it is, and how fast one can ride there.
std::string roadForLua(const Content& content, const TrackPath& path) {
    std::string points = "return {";
    const float length = path.path_length + 200;
    for (float dist = 0; dist < length; dist += 5) {
        int node = 0;
        float t = 0;
        RR_pathPlaceAt(path, dist, 0, node, t);
        const Vec2f place = RR_bezier2Point(path.nodeCurve(node), t);
        const float bend = sharpestBend(path, node, 60);
        points += std::format("{{{:.2f},{:.2f},{:.1f}}},", place.x, place.y, std::min(std::sqrt(0.7f * content.ride_tuning.gravity / std::max(bend, 0.001f)), 60.0f));
    }
    return points + "}";
}

const std::string DRIVER = R"(
    local road = require("road")
    local headings = {}
    events.onStep(function()
        for number, rider in ipairs(race.riders()) do
            if rider.isRacing() and rider.distance() then
                local x, y = rider.position()
                local last = headings[number]
                local heading = last and last.heading
                if last and (x - last.x) ^ 2 + (y - last.y) ^ 2 > 0.01 then heading = math.atan(y - last.y, x - last.x) end
                headings[number] = { x = x, y = y, heading = heading }
                local at = math.floor(rider.distance() / 5) + 1
                local aim = road[math.max(1, math.min(#road, at + math.ceil(math.max(rider.speed() * 0.7, 8) / 5)))]
                local turn = heading and math.atan(aim[2] - y, aim[1] - x) - heading or 0
                while turn > math.pi do turn = turn - 2 * math.pi end
                while turn < -math.pi do turn = turn + 2 * math.pi end
                local most = road[math.max(1, math.min(#road, at))][3]
                rider.setControls({ steer = math.max(-1, math.min(1, -turn * 5)), throttle = rider.speed() < most and 1 or 0,
                    buttons = rider.speed() > most * 1.15 and { RideButton.BRAKE } or {} })
            end
        end
        END
    end)
)";

struct Finish {
    int finished = 0, wrecked = 0, crashes = 0;
    float seconds = 0;
};
Finish rideToFinish(Race& race, int most_seconds) {
    Finish result;
    for (int i = 0; i < most_seconds * RATE; i++) {
        race.step();
        result.crashes += race.count(RideEventKind::CRASH);
        if (race.world.race.phase != RacePhase::COUNTDOWN && std::ranges::none_of(race.world.race.order, [&](const TrackPos& place) { return race.world.riders.find(place.rider)->info.racing; })) {
            break;
        }
        result.seconds = race.world.race.time;
    }
    for (const auto [id, rider] : race.world.riders) {
        result.finished += rider.info.finished;
        result.wrecked += rider.info.wrecked;
    }
    return result;
}

void testControls(const Assets& assets, const Content& content) {
    std::puts("A script that rides for them all:");
    const auto script = [](const std::string& end) {
        std::string text = DRIVER;
        return text.replace(text.find("END"), 3, end);
    };
    for (const TrackNumber track : TRACKS) {
        const auto ride = [&](const std::string& main) {
            Race race(assets, content, track, main, 0, 1, {{"road.lua", roadForLua(content, *content.tracks.find(baseId(track))->path)}});
            return rideToFinish(race, 900);
        };
        const Finish usual = ride("");
        const Finish whole = ride(script(""));
        // By turns 10 seconds the script and 10 seconds they.
        const Finish turns = ride(script("if race.step() % 500 >= 250 then for _, r in ipairs(race.riders()) do r.setControls(nil) end end"));
        const auto text = [](const Finish& one) { return std::format("{} finished, {} wrecked, {} crashes, {:.0f} s", one.finished, one.wrecked, one.crashes, one.seconds); };
        check(whole.finished + whole.wrecked == RIDERS && whole.finished >= RIDERS - 3, std::format("{}: {}", baseId(track).text(), text(whole)));
        check(turns.finished + turns.wrecked == RIDERS && turns.finished >= RIDERS - 3, std::format("  by turns with themselves: {}", text(turns)));
        std::printf("      without a script: %s\n", text(usual).c_str());
    }
}

// --- For everybody the same, and never any harm ---

// Everything at once, changed all the time.
const std::string WILD = R"(
    local BUTTONS = { RideButton.BRAKE, RideButton.WHEELIE, RideButton.TAUNT, RideButton.NEXT_WEAPON, RideButton.PUNCH, RideButton.BACKHAND, RideButton.KICK }
    local function anyButton() return BUTTONS[random.int(#BUTTONS)] end
    events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            local what = random.int(400)
            if what == 1 then rider.setOrders({ offset = random.float(16) - 8, dodges = random.int(2) == 1 })
            elseif what == 2 then rider.setOrders({ speed = 0.1 + random.float(60) })
            elseif what == 3 then rider.setOrders({ most_speed = 0.1 + random.float(60) })
            elseif what == 4 then rider.setOrders({ hold = { anyButton() }, never = { anyButton(), anyButton() } })
            elseif what == 5 then rider.setControls({ steer = random.float(2) - 1, pitch = random.float(2) - 1, throttle = random.float(1), buttons = { anyButton() } })
            elseif what == 6 then rider.setControls(nil)
            elseif what == 7 then rider.press(anyButton())
            elseif what == 8 then rider.press(anyButton(), random.float(3))
            elseif what < 14 then rider.clearOrders() end
        end
    end))";

void testSame(const Assets& assets, const Content& content) {
    std::puts("Whoever only has the World rides the same race:");
    for (const TrackNumber track : TRACKS) {
        Race race(assets, content, track, WILD, 9);
        int others = 0, ordered = 0, police = 0, gone_on = 0;
        for (int i = 0; i < 60 * RATE; i++) {
            others += !race.stepBoth();
            for (const auto [id, rider] : race.world.riders) {
                const bool has_orders = rider.orders.has_controls || rider.orders.has_offset || rider.orders.speed > 0 || rider.orders.most_speed > 0;
                ordered += has_orders;
                police += has_orders && rider.gang == Gang::COPS;
            }
            if (i % (10 * RATE) == 5 * RATE) {  // and then for a while without a script
                World here = race.world;
                World there = race.rebuilt();
                std::vector<RideEvent> events;
                for (int step = 0; step < 20 * RATE; step++) {
                    stepRace(here, assets.world, {}, events);
                    stepRace(there, assets.world, {}, events);
                }
                gone_on += partsOf(here) == partsOf(there);
            }
        }
        check(others == 0 && gone_on == 6 && ordered > 1000 && police > 50, std::format("{}: {} other steps, and {} of 6 times the same 20 seconds later; {} steps of riders with orders, {} of them police", baseId(track).text(), others, gone_on, ordered, police));
    }
}

// Orders, tasks, targets, controls and the police by turns, for whoever comes along.
const std::string TOGETHER = R"(
    local BUTTONS = { RideButton.BRAKE, RideButton.WHEELIE, RideButton.TAUNT, RideButton.PUNCH, RideButton.BACKHAND, RideButton.KICK }
    events.onStep(function()
        if race.phase() ~= RacePhase.RACING then return end
        local riders, people, cars = race.riders(), race.people(), race.vehicles()
        if race.step() % 250 == 0 then
            race.addPolice({ near = riders[1], ahead = 300, patrol = random.int(3) > 1 })
            for i = 1, 5 do
                local x, y, z = riders[random.int(#riders)].position()
                race.addPerson({ x = x + random.float(20), y = y + random.float(100), z = z })
            end
        end
        local function anybody(rider)
            local what = random.int(6)
            if what == 1 and #people > 0 then return people[random.int(#people)] end
            if what == 2 and #cars > 0 then return cars[random.int(#cars)] end
            local other = riders[random.int(#riders)]
            if what == 3 or other == rider then local x, y, z = other.position() return { x = x + 10, y = y, z = z } end
            return other
        end
        for _, rider in ipairs(riders) do
            if rider.control() ~= RiderControl.COMPUTER then goto continue end
            local what = random.int(1200)
            if what == 1 then rider.follow(anybody(rider), { distance = 5 + random.float(40) })
            elseif what <= 4 then rider.chase(anybody(rider))
            elseif what == 5 then rider.overtake(anybody(rider))
            elseif what == 6 then rider.flee(anybody(rider), { distance = 100 })
            elseif what == 7 then rider.goTo(anybody(rider))
            elseif what <= 10 then rider.turnRound()
            elseif what == 11 then rider.stop()
            elseif what <= 13 then rider.patrol({ speed = 10 + random.float(30), backward = random.int(2) == 1 })
            elseif what <= 16 then rider.endTask()
            elseif what <= 18 then rider.setTarget(anybody(rider))
            elseif what == 19 then rider.setTarget(false)
            elseif what == 20 then rider.setTarget(nil)
            elseif what <= 23 then rider.clearOrders()
            elseif what == 24 then rider.setOrders({ offset = random.float(12) - 6, dodges = random.int(2) == 1 })
            elseif what == 25 then rider.setOrders({ speed = 5 + random.float(50) })
            elseif what == 26 then rider.setOrders({ most_speed = 5 + random.float(40), never = { BUTTONS[random.int(#BUTTONS)] } })
            elseif what == 27 then rider.setOrders({ offset = false, speed = false, most_speed = false, never = false, dodges = true })
            elseif what <= 30 then rider.press(BUTTONS[random.int(#BUTTONS)], random.float(2))
            elseif what == 31 then rider.setControls({ steer = random.float(0.4) - 0.2, throttle = random.float(1) })
            elseif what <= 36 then rider.setControls(nil)
            elseif what <= 40 and rider.isPolice() then
                local other = riders[random.int(#riders)]
                if other ~= rider then rider.startChase(other) end
            elseif what <= 42 and rider.isPolice() then rider.endChase()
            end
            ::continue::
        end
    end)
)";

void testTogether(const Assets& assets, const Content& content) {
    constexpr int LONGEST_STILL = 25 * RATE;
    std::puts("Orders, tasks, targets and the police together:");
    std::uint32_t seed = 1;
    for (const TrackNumber track : TRACKS) {
        Race race(assets, content, track, TOGETHER, 4, seed++);
        struct Seen {
            RiderId id;
            Vec3f place;
            int still = 0;
        };
        std::vector<Seen> seen;
        std::map<PoliceDuty, int> duties;
        std::map<RideTask, int> tasks;
        int others = 0, jumps = 0, stuck = 0, wrong_duties = 0;
        for (int i = 0; i < 90 * RATE && race.world.race.phase != RacePhase::OVER; i++) {
            if (i % (30 * RATE) == 29 * RATE) {
                const RiderId gone = race.world.race.order.back().rider;  // in the middle of whatever they do, and whoever is after them
                if (gone != race.world.riders.idAt(0)) {
                    race.world.riders.remove(gone);
                }
            }
            others += !race.stepBoth();
            seen.resize(race.world.riders.slotCount());
            for (const auto [id, rider] : race.world.riders) {
                if (!rider.is_active || rider.control != RiderControl::COMPUTER) {
                    continue;
                }
                Seen& before = seen[id.index];
                const Body& body = rider.machine.body;
                const RiderOrders& orders = rider.orders;
                const bool is_put = std::ranges::any_of(race.events, [&](const RideEvent& event) { return event.rider == id && (event.kind == RideEventKind::PUT_BACK || event.kind == RideEventKind::COP_COMES); });
                jumps += !std::isfinite(body.pos.x + body.speed) || (before.id == id && !is_put && RR_vec3Distance(body.pos, before.place) > 5 + body.speed * 2 / RATE);
                // Nobody who has somewhere to ride to stands about.
                const bool rides = rider.info.racing && !orders.has_controls && rider.controls_filter == ControlsFilter::NONE && race.world.race.phase == RacePhase::RACING &&
                                   (orders.task == RideTask::NONE || orders.task == RideTask::PATROL || orders.task == RideTask::OVERTAKE || orders.task == RideTask::FLEE);
                before = {id, body.pos, rides && before.id == id && body.speed < 0.7f ? before.still + 1 : 0};
                stuck += before.still == LONGEST_STILL;
                duties[rider.police.duty]++;
                tasks[orders.task]++;
                const bool has_chased = race.world.riders.find(rider.police.chased) != nullptr;
                wrong_duties += (rider.police.duty == PoliceDuty::CHASE && !has_chased) || (rider.police.duty == PoliceDuty::PATROL && rider.police.chased);
            }
        }
        check(others == 0 && jumps == 0 && stuck == 0 && wrong_duties == 0,
              std::format("{}: {} other steps, {} jumps, {} who stand about, {} police with a wrong duty", baseId(track).text(), others, jumps, stuck, wrong_duties));
        check(tasks.size() >= 9 && duties[PoliceDuty::CHASE] > 100 && duties[PoliceDuty::PATROL] > 100,
              std::format("  with {} tasks, {} steps of patrols and {} of chases", tasks.size(), duties[PoliceDuty::PATROL], duties[PoliceDuty::CHASE]));
    }
}

// Whoever rides against the race and is then left alone turns round by themselves. With the bike in a script's hands they aren't
// lost there either.
void testOnTheWayBack(const Assets& assets, const Content& content) {
    std::puts("Riders on their way back:");
    int put_back = 0, went_back = 0, ride_on = 0, all = 0;
    for (const char* then : {"r.clearOrders()", "r.endTask()", "r.setControls({ throttle = 0.5 })"}) {
        for (const TrackNumber track : TRACKS) {
            Race race(assets, content, track, std::format(R"(events.onStep(function()
                for _, r in ipairs(race.riders()) do
                    if race.step() == 500 then r.patrol({{ speed = 20, backward = true }}) end
                    if race.step() == 1000 then {} end
                    if race.step() == 1100 then r.setControls(nil) r.clearOrders() end
                end
            end))", then));
            for (int i = 0; i < 80 * RATE; i++) {
                race.step();
                for (const auto [id, rider] : race.world.riders) {
                    went_back += race.world.step == 1000 && ridesBackward(rider.orders);
                }
                put_back += race.world.step > 1000 ? race.count(RideEventKind::PUT_BACK) : 0;
            }
            for (const auto [id, rider] : race.world.riders) {
                all++;
                ride_on += rider.info.finished || (!ridesBackward(rider.orders) && !rider.orders.has_controls && (rider.machine.tumbling || rider.machine.body.speed > 5));
            }
        }
    }
    check(went_back * 10 > all * 9 && put_back * 3 < all && ride_on >= all - 3, std::format("{} of {} rode back; {} are put back afterwards, {} race on", went_back, all, put_back, ride_on));
}

void testHarmless(const Assets& assets, const Content& content) {
    std::puts("Orders do no harm:");
    // Everything that could get somebody away before the start.
    Race early(assets, content, TRACK_BAYSIDE, "events.onStep(function() for _, r in ipairs(race.riders()) do r.setControls({ throttle = 1, steer = 1 }) r.setOrders({ speed = 60, never = { RideButton.BRAKE } }) end end)");
    float moved = 0;
    std::vector<Vec3f> places(early.world.riders.slotCount());
    for (bool is_first = true; early.world.race.phase == RacePhase::COUNTDOWN; is_first = false) {
        early.step();
        for (const auto [id, rider] : early.world.riders) {
            places[id.index] = is_first ? rider.machine.body.pos : places[id.index];
            moved = std::max(moved, rider.is_active ? RR_vec3Distance(places[id.index], rider.machine.body.pos) : 0);
        }
    }
    check(moved < 0.5f, std::format("nobody jumps the start: at most {:.2f} m", moved));

    // Nearly everybody gets to the finish, where the orders end.
    Race wild(assets, content, TRACK_BAYSIDE, WILD, 5, 3);
    const Finish finish = rideToFinish(wild, 1800);
    for (int i = 0; i < 20 * RATE; i++) {
        wild.step();
    }
    bool is_finite = true, has_stopped = true;
    for (const auto [id, rider] : wild.world.riders) {
        const Body& body = rider.machine.body;
        is_finite = is_finite && std::isfinite(body.pos.x + body.pos.y + body.pos.z + body.speed);
        has_stopped = has_stopped && (!rider.info.finished || body.speed < 1);
    }
    check(is_finite && has_stopped && finish.finished + finish.wrecked == RIDERS, std::format("a whole race with wild orders: {} finished, {} wrecked, {} crashes, {:.0f} s; who has finished stops", finish.finished,
                                                                                               finish.wrecked, finish.crashes, finish.seconds));

    // A player's rider doesn't notice them.
    const auto withPlayer = [&](const std::string& script) {
        Race race(assets, content, TRACK_BUMPS_N_JUMPS, script);
        const RiderId player = race.world.riders.idAt(0);
        race.world.riders.find(player)->control = RiderControl::PLAYER;
        for (int i = 0; i < 60 * RATE; i++) {
            std::vector<RiderInput> inputs(race.world.riders.slotCount());
            inputs[player.index] = roadInput(race.world, *race.world.riders.find(player), 2);
            race.step(inputs);
        }
        Rider rider = *race.world.riders.find(player);
        rider.orders = {};
        World only;
        only.riders.put(player, rider);
        return partOf(only, {PartKind::RIDER, player.index});
    };
    const std::string first = "events.onStep(function() local r = race.riders()[1] r.setOrders({ offset = -4, speed = 5, hold = { RideButton.WHEELIE } }) r.press(RideButton.KICK) r.setControls({ steer = 1 }) end)";
    check(withPlayer("") == withPlayer(first), "a player's rider rides on as without them, to the last bit");
}

// What a script reads is what they decide, and giving it back to them changes little.
void testWants(const Assets& assets, const Content& content) {
    std::puts("What they want:");
    Race race(assets, content, TRACK_BAYSIDE, R"(events.onStep(function()
        for i, rider in ipairs(race.riders()) do
            local wants = rider.wants()
            if wants then
                shared.known = (shared.known or 0) + 1
                shared.brakes = (shared.brakes or 0) + (wants.brakes and 1 or 0)
                shared.targets = (shared.targets or 0) + (wants.target and 1 or 0)
                if wants.offset ~= wants.offset or math.abs(wants.offset) > 40 or wants.throttle < 0 or wants.throttle > 1 then error(string.format('wants %f %f', wants.offset, wants.throttle)) end
                -- None of them ever strikes: what they would press is changed.
                rider.setOrders({ offset = wants.offset / 2, never = wants.buttons })
            end
        end
    end))");
    for (int i = 0; i < 90 * RATE; i++) {
        race.step();
    }
    const auto shared = [&](const char* name) {
        const auto found = race.world.shared_values.find(*TextId::parse(name));
        return found != race.world.shared_values.end() ? std::get<double>(found->second) : 0;
    };
    check(shared("test:known") > 10000 && shared("test:brakes") > 100 && shared("test:targets") > 100,
          std::format("{} times known, {} times they brake, {} times they want to hit somebody", shared("test:known"), shared("test:brakes"), shared("test:targets")));
}

// Buttons that are held for a time or kept off, whoever wants them pressed.
void testButtons(const Assets& assets, const Content& content) {
    std::puts("Buttons:");
    Race race(assets, content, TRACK_BAYSIDE, "");
    for (int i = 0; i < 20 * RATE; i++) {
        race.step();
    }
    const RiderId id = race.world.riders.idAt(5);
    Rider& rider = *race.world.riders.find(id);
    const auto stepsHeld = [&](RideButton button, int steps) {
        int held = 0;
        for (int i = 0; i < steps; i++) {
            race.step();
            held += rider.cpu.held_buttons.has(button);
        }
        return held;
    };
    rider.orders.pressed.set(RideButton::NEXT_WEAPON, true);
    const int once = stepsHeld(RideButton::NEXT_WEAPON, RATE);
    rider.orders.press_until[static_cast<std::size_t>(RideButton::NEXT_WEAPON)] = race.world.step + RATE / 2;
    const int for_time = stepsHeld(RideButton::NEXT_WEAPON, RATE);
    rider.orders.held = {RideButton::NEXT_WEAPON};
    const int always = stepsHeld(RideButton::NEXT_WEAPON, RATE);
    rider.orders.kept_off = {RideButton::NEXT_WEAPON};
    const int never = stepsHeld(RideButton::NEXT_WEAPON, RATE);
    check(once == 1 && for_time == RATE / 2 && always == RATE && never == 0, std::format("in {} steps held for {}, {}, {} and {}", RATE, once, for_time, always, never));

    // The brake stops them, and without it they ride on.
    rider.orders = {};
    rider.orders.held = {RideButton::BRAKE};
    stepsHeld(RideButton::BRAKE, 10 * RATE);
    const float stopped = rider.machine.body.speed;
    rider.orders = {};
    stepsHeld(RideButton::BRAKE, 10 * RATE);
    check(stopped < 0.5f && rider.machine.body.speed > 15, std::format("the brake: {:.2f} m/s, and 10 seconds without it {:.1f}", stopped, rider.machine.body.speed));
}

// Nothing that is ordered keeps somebody on the ground, and `kept_off` wins over all others.
void testControlButtons(const Assets& assets, const Content& content) {
    const auto fall = [&](const char* more) {
        Race race(assets, content, TRACK_BAYSIDE, std::format("events.onStep(function() for _, r in ipairs(race.riders()) do r.setControls({{ throttle = 1, buttons = {{ RideButton.WHEELIE{} }} }}) end end)", more));
        std::pair<int, float> result;  // crashes, and the longest time that somebody lay there
        for (int i = 0; i < 60 * RATE; i++) {
            race.step();
            result.first += race.count(RideEventKind::CRASH);
            for (const auto [id, rider] : race.world.riders) {
                result.second = std::max(result.second, rider.machine.crash_timer);
            }
        }
        return result;
    };
    const auto [crashes, longest] = fall("");
    const auto [taunt_crashes, taunt_longest] = fall(", RideButton.TAUNT");
    check(crashes > RIDERS && taunt_crashes > RIDERS && taunt_longest < longest + 1,
          std::format("they lie on the road for at most {:.1f} s after {} crashes, and {:.1f} s after {} with TAUNT held by a script", longest, crashes, taunt_longest, taunt_crashes));

    const auto stepsOfBrake = [&](const char* never) {
        Race slow(assets, content, TRACK_BAYSIDE, std::format("events.onStep(function() for _, r in ipairs(race.riders()) do r.setControls({{ throttle = 1 }}) r.setOrders({{ most_speed = race.time() > 5 and 5 or false, never = {{ {} }} }}) end end)", never));
        int steps = 0;
        for (int i = 0; i < 20 * RATE; i++) {
            slow.step();
            for (const auto [id, rider] : slow.world.riders) {
                steps += slow.world.race.phase == RacePhase::RACING && isRidingFreely(rider) && rider.machine.brake_timer > 0;
            }
        }
        return steps;
    };
    const int usual = stepsOfBrake(""), never = stepsOfBrake("RideButton.BRAKE");
    check(usual > 50 && never < usual / 10, std::format("most_speed brakes in {} steps, and in {} with never = BRAKE", usual, never));
}

// Blows in a minute and a half, by riders with the original's fight styles or a mod's.
void testFightStyles(const Assets& assets, const Content& content) {
    std::puts("Fight styles:");
    const auto fight = [&](const std::string& numbers, std::uint32_t& checksum) {
        std::string script = "for i, id in ipairs(content.fightStyles()) do content.addFightStyle('test:copy_' .. i, content.fightStyle(id)) end\n";
        if (!numbers.empty()) {
            script += "for _, id in ipairs(content.fightStyles()) do content.changeFightStyle(id, { " + numbers + " }) end";
        }
        Race race(assets, content, TRACK_BAYSIDE, script);
        checksum = checksumOf(race.world.content);
        int blows = 0;
        for (int i = 0; i < 90 * RATE; i++) {
            race.step();
            blows += race.count(RideEventKind::BLOW);
        }
        return blows;
    };
    std::uint32_t usual = 0, same = 0, calm = 0, wild = 0;
    const int usual_blows = fight("", usual);
    fight("", same);
    const int calm_blows = fight("main_chance = 0, near_chance = 0", calm);
    const int wild_blows = fight("near_chance = 1, usual_chance = 1, computer_chance = 1, own_gang_chance = 1, near_range = 40, attack_delay_min = 0, attack_delay_max = 0.2", wild);
    check(calm_blows == 0 && wild_blows > usual_blows, std::format("{} blows with the original's, {} without a wish to hit anybody, {} with a strong one", usual_blows, calm_blows, wild_blows));
    check(usual == same && usual != calm && usual != wild && calm != wild, "PCs with other fight styles don't get into the same race");
}

// What tells of the race has no answer in a free roam, but is no error.
void testFreeRoam(const Assets& assets, const Content& content) {
    std::printf("Free roam\n");
    Race race(assets, content, TRACK_BAYSIDE, R"lua(
        local taken
        events.onStep(function()
            local rider = race.riders()[1]
            if not rider or race.time() < 5 then
                return
            end
            assert(race.mode() == GameMode.FREE_ROAM and not race.isCircuit())
            assert(rider.place() == nil and rider.distance() == nil and not rider.finish())
            local x, y = rider.position()
            local distance, side = race.trackPlace(x, y)
            assert(distance and side)
            if not taken then
                taken = race.vehicles()[1]
                assert(not taken.isFree())
                taken.takeOver()
            end
            assert(taken.isFree())
            rider.setVelocity(20, 0, 0)
        end))lua", 5, 1, {}, GameMode::FREE_ROAM);
    addRider(race.world, "Ann", race.world.content.bikes[0].id, RiderControl::PLAYER);
    for (int i = 0; i < 20 * RATE; i++) {
        race.step(std::vector<RiderInput>(1));
    }
    const Rider& rider = *race.world.riders.find(race.world.riders.idAt(0));
    check(race.world.race.phase == RacePhase::RACING && rider.machine.body.speed > 10, "a script finds its way");
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string rom = argc > 1 ? argv[1] : TEST_ROM;
    const std::optional<Assets> assets = rom.empty() ? std::nullopt : loadAssets(readWholeFile(rom));
    if (!assets) {
        std::puts("orders_test skipped: no ROM");
        return 0;
    }
    addLogListener([](const LogRecord& record) {
        if (record.category == "lua" && record.level >= LOG_LEVEL_ERROR) {
            g_script_errors++;
            std::printf("      %s\n", std::string(record.message).c_str());
        }
    });
    const Content content = raceContent(*assets);
    testWheelies(*assets, content);
    testSides(*assets, content);
    const int dodged = hitsInTraffic(*assets, content, true);
    const int not_dodged = hitsInTraffic(*assets, content, false);
    check(dodged < not_dodged, std::format("with traffic: {} hits, and {} with dodges = false", dodged, not_dodged));
    testSpeeds(*assets, content);
    testNoWaiting(*assets, content);
    testControls(*assets, content);
    testSame(*assets, content);
    testTogether(*assets, content);
    testOnTheWayBack(*assets, content);
    testHarmless(*assets, content);
    testWants(*assets, content);
    testFightStyles(*assets, content);
    testButtons(*assets, content);
    testControlButtons(*assets, content);
    testFreeRoam(*assets, content);
    check(g_script_errors == 0, "no script has failed");
    return finishTest("orders_test");
}
