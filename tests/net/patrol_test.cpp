// The police by a mod's word, on the ROM's roads and with real scripts: patrols that come riding, wait, chase, give up and go back,
// police cars that chase whom a mod chooses, and what scripts hear of all that. And does everybody have the same race then, also
// after it was sent to another PC in the middle of it? Needs the ROM.
#include "session.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <set>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "debug/log.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/race/live_changes.hpp"
#include "game/race/patrol.hpp"
#include "game/race/police.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/race/score.hpp"
#include "game/riders/cpu_rider.hpp"
#include "game/riders/pace.hpp"
#include "game/riders/pick.hpp"
#include "game/traffic/spawn.hpp"
#include "game/traffic/traffic.hpp"
#include "net/script_steps.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;
int s_script_errors = 0;

struct Setting {
    TextId track = baseId(TRACK_BAYSIDE);
    int computer_riders = 6;
    float vehicles_per_km = 0;
    int police = 0;
    float police_per_km = 0;
    std::uint32_t seed = 1;
};

// A race with one player who rides along the road, and a mod.
class ModRace {
public:
    ModRace(const Content& content, const WorldMap& map, const Setting& setting, const std::string& script) : m_map(map) {
        world.content = content;
        Mod mod;
        mod.info.id = "test_mod";
        mod.info.version = 1;
        mod.name = "test_mod";
        mod.files["main.lua"] = script;
        std::string error;
        expect(scripts->load({mod}, world, error), "the mod loads");
        if (!error.empty()) {
            std::printf("      %s\n", error.c_str());
        }
        world.random.seed = setting.seed;
        world.rules.level = RaceLevel::LEVEL_2;
        world.rules.police.most_riders = setting.police;
        world.rules.police.per_km = setting.police_per_km;
        world.rules.vehicles_per_km = setting.vehicles_per_km;
        world.rules.computer_riders.count = setting.computer_riders;
        expect(startRace(world, setting.track), "a race");
        player = addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
        addComputerRiders(world);
        m_steps.raceBegins();
    }

    std::vector<RiderInput> inputs() const {
        std::vector<RiderInput> all(world.riders.slotCount());
        if (rides) {
            all[player.index] = roadInput(world, *world.riders.find(player), 0);
        }
        return all;
    }
    void step() {
        events.clear();
        stepRace(world, m_map, inputs(), events);
        for (auto [id, rider] : world.riders) {
            rider.machine.health = rider.machine.max_health;
        }
        m_steps.run(*scripts, world, m_map.zones, events);
        tidyWorld(world);
        for (const RideEvent& event : events) {
            counts[event.kind]++;
        }
    }
    void run(float seconds, const std::function<void()>& after = {}) {
        for (int i = 0; i < static_cast<int>(seconds * RATE) && world.race.phase != RacePhase::OVER; i++) {
            step();
            if (after) {
                after();
            }
        }
    }
    double shared(const std::string& name) const {
        const auto found = world.shared_values.find(textId("test_mod:" + name));
        return found != world.shared_values.end() && std::holds_alternative<double>(found->second) ? std::get<double>(found->second) : 0;
    }
    std::string sharedText(const std::string& name) const {
        const auto found = world.shared_values.find(textId("test_mod:" + name));
        return found != world.shared_values.end() && std::holds_alternative<std::string>(found->second) ? std::get<std::string>(found->second) : "";
    }
    // The first of the computer's police.
    Rider* cop() {
        for (auto [id, rider] : world.riders) {
            if (isComputersPolice(rider)) {
                return &rider;
            }
        }
        return nullptr;
    }
    float distOf(const Rider& rider) const { return trackPosOf(world, rider).dist; }

    World world;
    std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    RiderId player;
    bool rides = true;
    std::vector<RideEvent> events;
    std::map<RideEventKind, int> counts;

private:
    const WorldMap& m_map;
    ScriptSteps m_steps;
};

// Along the race's direction above 0.
float headingOf(const World& world, const Rider& rider) {
    const TrackPath& path = *world.content.tracks.find(world.track)->path;
    Vec2f way = RR_bezier2Tangent(path.nodeCurve(rider.info.node), RR_clampF(rider.info.t, 0, 1));
    RR_vec2Normalize(way);
    return RR_vec2Dot(RR_vec3ToVec2(rider.machine.forward_axis), way);
}

// Counts what it hears, and writes the last of each into shared.
const std::string LISTENS = R"(
    local function count(name) shared[name] = (shared[name] or 0) + 1 end
    events.onPoliceSight(function(event) count('sights') if event.vehicle then count('car_sights') end shared.seen = event.rider.name() shared.seen_speed = event.speed end)
    events.onChaseStart(function(event) count('starts') if event.vehicle then count('car_starts') end shared.chased = event.rider.name() end)
    events.onChaseEnd(function(event) count('ends') count(event.reason:gsub('ChaseEnd.', ''):lower()) if event.vehicle then count('car_ends') end end)
)";

TextId circuitOf(const Content& content) {
    for (std::size_t i = 0; i < content.tracks.size(); i++) {
        const TrackKind& track = *content.tracks.find(content.tracks[i].id);
        if (track.path && track.path->start != 0) {
            return content.tracks[i].id;
        }
    }
    return {};
}

// --- Patrols ---

// On every track with traffic: each comes riding, in the right lane, where there is room and nobody sees it.
void testComingOnPatrol(const Content& content, const WorldMap& map) {
    int came = 0, called = 0, in_lane = 0, right_way = 0, has_room = 0, unseen = 0, right_speed = 0, silent = 0;
    for (std::size_t i = 0; i < content.tracks.size(); i++) {
        for (const bool is_backward : {false, true}) {
            ModRace race(content, map, {.track = content.tracks[i].id, .vehicles_per_km = 9, .seed = static_cast<std::uint32_t>(i + 1)}, std::format(R"(
                events.onStep(function()
                    if race.phase() == RacePhase.RACING and race.time() > 5 and not shared.called then
                        local cop = race.addPolice({{ near = race.riders()[1], ahead = 400, patrol = true, speed = 18, backward = {} }})
                        shared.called = cop and 1 or 0
                    end
                end))", is_backward));
            race.world.rules.mode = GameMode::THRASH;
            bool has_come = false;
            int steps_out = 0;
            race.run(25, [&] {
                Rider* const cop = race.cop();
                steps_out += cop != nullptr && cop->is_active ? 1 : 0;
                if (steps_out == 2) {  // the first step after they have come tells where on the road they are
                    in_lane += (is_backward ? -cop->path.road_offset : cop->path.road_offset) > 0.7f ? 1 : 0;
                }
                if (has_come || cop == nullptr || !cop->is_active) {
                    return;
                }
                has_come = true;
                came++;
                const float dist = race.distOf(*cop);
                right_way += headingOf(race.world, *cop) * (is_backward ? -1.0f : 1.0f) > 0.9f ? 1 : 0;
                right_speed += std::fabs(cop->machine.body.speed - 18) < 1.5f ? 1 : 0;
                unseen += dist - race.distOf(*race.world.riders.find(race.player)) > 290 ? 1 : 0;
                silent += cop->police.duty == PoliceDuty::PATROL && !cop->police.is_siren_on && cop->orders.task == RideTask::PATROL && cop->orders.is_backward == is_backward &&
                                  cop->orders.has_target && cop->orders.target.kind == AimKind::NOTHING ? 1 : 0;
                bool is_free = true;
                for (const auto [id, vehicle] : race.world.vehicles) {
                    is_free = is_free && RR_vec3Distance(vehicle.body.pos, cop->machine.body.pos) > 30;
                }
                for (const auto [id, rider] : race.world.riders) {
                    is_free = is_free && (&rider == cop || !rider.is_active || RR_vec3Distance(rider.body.body.pos, cop->machine.body.pos) > 15);
                }
                has_room += is_free ? 1 : 0;
            });
            called += race.shared("called") == 1 ? 1 : 0;
        }
    }
    const int races = static_cast<int>(content.tracks.size()) * 2;
    std::printf("      %d races: %d called, %d came, %d in their lane, %d the right way, %d at 18 m/s, %d with room, %d out of sight, %d silent\n", races, called, came, in_lane, right_way,
                right_speed, has_room, unseen, silent);
    check(called == races && came == races, "on every track a patrol comes, in both directions");
    check(in_lane == came && right_way == came && right_speed == came, "riding, in the right lane, at the speed that the mod wants");
    check(has_room == came && unseen == came, "with room around them, where no player sees them come");
    check(silent == came, "after nobody and without a siren");
}

// The owner's: you pass them, they switch the siren on and chase you, give up and go back to their patrol.
void testPatrolChases(const Content& content, const WorldMap& map) {
    for (const bool is_backward : {false, true}) {
        ModRace race(content, map, {.computer_riders = 0}, LISTENS + std::format(R"(
            local cop
            events.onStep(function()
                if race.time() > 3 and not cop then cop = race.addPolice({{ near = race.riders()[1], ahead = 350, patrol = true, speed = 12, backward = {} }}) race.setPoliceRules({{ chase_seconds = 30 }}) end
                if cop then shared.duty = cop.policeDuty() shared.siren = cop.hasSiren() and 1 or 0 end
            end)
            events.onPoliceSight(function(event) if not shared.told then shared.told = 1 shared.does = event.police.startChase(event.rider) and 1 or 0 end end)
            )", is_backward));
        int turned = 0, chase_steps = 0, wrong_target = 0, wrong_sirens = 0;
        bool goes_back = false, has_to_turn = false;
        float fastest_patrol = 0, farthest = 0, at_last = 0, speed_afterwards = 0;
        race.run(100, [&] {
            const Rider* const cop = race.cop();
            if (cop == nullptr || !cop->is_active) {
                return;
            }
            const PoliceState& police = cop->police;
            wrong_sirens += police.is_siren_on != (police.duty == PoliceDuty::CHASE) ? 1 : 0;
            if (police.duty == PoliceDuty::PATROL) {
                fastest_patrol = chase_steps == 0 ? std::max(fastest_patrol, cop->machine.body.speed) : fastest_patrol;
                goes_back = goes_back || race.shared("ends") > 0;
                speed_afterwards = goes_back ? cop->machine.body.speed : 0;
            }
            if (police.duty == PoliceDuty::CHASE) {
                if (chase_steps == 1) {  // the step before was the script's
                    has_to_turn = headingOf(race.world, *cop) * (cop->orders.is_backward ? -1.0f : 1.0f) < -0.5f;
                }
                at_last = std::fabs(race.distOf(*race.world.riders.find(race.player)) - race.distOf(*cop));
                farthest = std::max(farthest, at_last);
                chase_steps++;
                wrong_target += cop->orders.has_target && cop->orders.target.rider == race.player ? 0 : 1;
                turned += cop->orders.task == RideTask::TURN_ROUND ? 1 : 0;
            }
        });
        std::printf("      %s: %.0f sights, %.0f starts, %.0f ends (%.0f gave up, %.0f crashed), chase %.1f s, %d steps to turn round, siren on %d off %d, fastest on patrol %.0f m/s, %.0f m apart at most, %.0f at last, then %.0f m/s\n",
                    is_backward ? "oncoming" : "ahead", race.shared("sights"), race.shared("starts"), race.shared("ends"), race.shared("gave_up"), race.shared("crashed"),
                    static_cast<double>(chase_steps) / RATE, turned, race.counts[RideEventKind::SIREN_ON], race.counts[RideEventKind::SIREN_OFF], static_cast<double>(fastest_patrol), static_cast<double>(farthest),
                    static_cast<double>(at_last), static_cast<double>(speed_afterwards));
        // As long as planTask() does nothing they race on instead of riding calmly. To look at once it does: this has to be true.
        const bool is_calm = fastest_patrol < 20;
        if (race.shared("sights") == 0) {
            check(!is_backward && !is_calm, "a patrol that isn't as calm as it should be is never passed");
            continue;
        }
        check(race.shared("does") == 1 && race.shared("starts") == 1 && race.shared("ends") == 1, "passed once, they begin one chase, and end it");
        check(wrong_sirens <= 2 && race.counts[RideEventKind::SIREN_ON] == 1 && race.counts[RideEventKind::SIREN_OFF] == 1, "with the siren on only in the chase, a step later at most");
        check(wrong_target == 0 && chase_steps > 0, "after nobody but the one who passed");
        check(!has_to_turn || turned > 0, "who looks the other way first turns round");
        check(!is_calm || has_to_turn == is_backward, "as who came the other way does");
        check(!is_calm || (at_last < 60 && at_last < farthest), "they catch up");
        check(goes_back && (!is_calm || speed_afterwards < 20), "and then they patrol again");
    }
}

// Without a rider they turn round and are one of the usual police from then on.
void testPatrolJoinsRace(const Content& content, const WorldMap& map) {
    ModRace race(content, map, {.computer_riders = 6}, R"(
        local cop
        events.onStep(function()
            if race.time() > 3 and not cop then cop = race.addPolice({ near = race.riders()[1], ahead = 700, patrol = true, speed = 20, backward = true }) end
            if cop and cop.policeDuty() == PoliceDuty.PATROL and cop.distance() - race.riders()[1].distance() < 450 then
                shared.does = cop.startChase() and 1 or 0
                shared.is_big_game = race.isBigGame() and 1 or 0
            end
        end)
        )");
    int joined = 0, sirens = 0, near_steps = 0;
    std::set<std::uint32_t> targets;
    race.run(70, [&] {
        const Rider* const cop = race.cop();
        if (race.shared("does") != 1 || cop == nullptr || !isOnRoad(*cop)) {
            return;
        }
        joined += cop->police.duty == PoliceDuty::NONE && !cop->orders.has_target ? 1 : 0;
        sirens += cop->police.is_siren_on ? 1 : 0;
        targets.insert(cop->cpu.main_target.index);
        const bool is_near = std::ranges::any_of(race.world.race.order, [&](const TrackPos& place) {
            const Rider* const other = race.world.riders.find(place.rider);
            return other != nullptr && other->info.racing && std::fabs(place.dist - race.distOf(*cop)) < 30;
        });
        near_steps += is_near ? 1 : 0;
    });
    std::printf("      in the race for %.0f s, %.0f s of it near a racer, after %zu of them\n", static_cast<double>(joined) / RATE, static_cast<double>(near_steps) / RATE, targets.size());
    check(joined > 10 * RATE && sirens >= joined - 2, "a patrol can join the race as the usual police, with the siren on");
    check(headingOf(race.world, *race.cop()) > 0 && near_steps > 5 * RATE, "they turn round and ride among the others");
    check(targets.size() > 1, "after more than one of them");
    check(race.shared("is_big_game") == 0, "and it isn't the Big Game");
}

// --- Waiting ---

// What other mods tell a patrol doesn't change what they are out for, but for the one step until they notice.
void testOrdersOnPatrol(const Content& content, const WorldMap& map) {
    std::puts("A patrol with orders:");
    for (const char* told : {"cop.clearOrders()", "cop.endTask()", "cop.setTarget(nil)", "cop.setTarget(race.riders()[2]) cop.setTarget(nil)"}) {
        ModRace race(content, map, {}, std::format(R"(local cop
            events.onStep(function()
                if race.step() == 250 then cop = race.addPolice({{ near = race.riders()[1], ahead = 400, patrol = true, speed = 12 }}) end
                if cop and race.step() == 600 then {0} end
                if cop and race.step() == 1100 then cop.startChase(race.riders()[2]) end
                if cop and race.step() == 1200 then {0} end
            end))", told));
        int patrols = 0, free = 0, chases = 0, wrong = 0;
        float fastest = 0;
        race.run(60, [&] {
            const Rider* const cop = race.cop();
            if (cop == nullptr || !cop->is_active || race.world.step < 610) {
                return;
            }
            const RiderOrders& orders = cop->orders;
            if (cop->police.duty == PoliceDuty::PATROL && race.world.step < 1100) {
                patrols++;
                free += !orders.has_target || orders.target.kind != AimKind::NOTHING;
                fastest = std::max(fastest, cop->machine.body.speed);
            } else if (cop->police.duty == PoliceDuty::CHASE) {
                chases++;
                wrong += !orders.has_target || orders.target.rider != cop->police.chased;
            }
        });
        check(patrols > 400 && free == 0 && fastest < 16, std::format("{}: after nobody, at most {:.1f} m/s", told, static_cast<double>(fastest)));
        check(chases > 100 && wrong <= 1, std::format("  and in a chase only after the one whom they chase: {} steps, {} not", chases, wrong));
    }
}

void testWaiting(const Content& content, const WorldMap& map) {
    ModRace race(content, map, {.computer_riders = 5}, LISTENS + R"(
        local cop
        events.onStep(function()
            if race.time() > 1 and not cop then cop = race.addPolice({ distance = 500, waiting = true }) end
            if cop and cop.distance() then shared.duty = cop.policeDuty() end
        end)
        events.onPoliceSight(function(event) if event.rider.name() == 'Ann' then shared.does = event.police.startChase(event.rider) and 1 or 0 end end)
        )");
    const Rider& ann = *race.world.riders.find(race.player);
    float set_off_speed = 0;
    std::set<std::uint32_t> passed;
    bool stays = true;
    race.run(90, [&] {
        const Rider* const cop = race.cop();
        if (cop == nullptr || !cop->is_active) {
            return;
        }
        for (const auto [id, rider] : race.world.riders) {
            if (rider.info.racing && race.distOf(rider) > race.distOf(*cop) + 5) {
                passed.insert(id.index);
            }
        }
        if (race.shared("does") == 0) {
            stays = stays && cop->machine.body.speed < 1 && !cop->police.is_siren_on;
        } else if (race.shared("ends") == 0) {
            set_off_speed = std::max(set_off_speed, cop->machine.body.speed);
        }
    });
    check(ann.info.racing || ann.info.finished || ann.info.busted, "the player rides");
    std::printf("      %zu passed, %.0f sights, %.0f starts, %.0f ends, set off at up to %.0f m/s\n", passed.size(), race.shared("sights"), race.shared("starts"), race.shared("ends"),
                static_cast<double>(set_off_speed));
    check(stays && race.shared("sights") >= 1, "who waits by a mod's word stays, whoever passes, and tells of it");
    check(race.shared("does") == 1 && race.shared("starts") == 1 && set_off_speed > 15, "until the mod sends them after somebody");

    // Everybody passes one who never sets off: each is told of once.
    ModRace all(content, map, {.computer_riders = 9}, LISTENS + "events.onStep(function() if race.time() > 1 and not shared.called then shared.called = race.addPolice({ distance = 700, waiting = true }) and 1 end end)");
    all.run(60);
    int racers = 0, beyond = 0;
    for (const auto [id, rider] : all.world.riders) {
        racers += rider.info.is_cop ? 0 : 1;
        beyond += !rider.info.is_cop && all.distOf(rider) > 760 ? 1 : 0;
    }
    check(beyond == racers && all.shared("sights") == racers && all.shared("starts") == 0,
          std::format("{} of {} riders pass one who waits: {:.0f} sights, {:.0f} chases", beyond, racers, all.shared("sights"), all.shared("starts")));
    expect(all.cop()->machine.body.speed < 1 && !all.cop()->police.is_siren_on && all.counts[RideEventKind::SIREN_ON] == 0, "and never a siren");

    // Somebody on patrol ahead of all is nobody whom the usual ones set off after.
    ModRace both(content, map, {.computer_riders = 3}, "events.onStep(function() if race.time() > 1 and not shared.called then race.addPolice({ distance = 2000, waiting = true }) race.addPolice({ distance = 900 }) shared.called = 1 end end)");
    both.run(8);
    int waiting = 0;
    for (const auto [id, rider] : both.world.riders) {
        waiting += isComputersPolice(rider) && rider.controls_filter == ControlsFilter::WAIT_FOR_LEADER ? 1 : 0;
    }
    check(waiting == 2, "a usual one behind another who waits doesn't set off after them");
}

// The guide's example, and one who waits, both from the race's start on.
void testFromStart(const Content& content, const WorldMap& map) {
    ModRace race(content, map, {.computer_riders = 4}, R"(
        events.onRaceStart(function()
            race.setPoliceRules({ chase_seconds = 30 })
            race.addPolice({ distance = 600, waiting = true })
            race.addPolice({ distance = 900, patrol = true })
        end)
        events.onStep(function()
            if race.step() % (60 * race.stepsPerSecond()) == 0 and race.phase() == RacePhase.RACING then
                race.addPolice({ near = race.riders()[1], ahead = 500, patrol = true, speed = 20, backward = true })
            end
        end)
        events.onPoliceSight(function(event)
            if event.police and event.police.policeDuty() == PoliceDuty.PATROL and event.speed > 30 then
                event.police.startChase(event.rider)
            end
        end))");
    race.run(1);
    std::map<PoliceDuty, int> duties;
    for (const auto [id, rider] : race.world.riders) {
        duties[rider.police.duty] += isComputersPolice(rider) && rider.is_active ? 1 : 0;
    }
    check(race.world.race.phase == RacePhase::COUNTDOWN && duties[PoliceDuty::WAITING] == 1 && duties[PoliceDuty::PATROL] == 1, "they can be there before the race begins");
    race.run(80);
    int patrols = 0;
    for (const auto [id, rider] : race.world.riders) {
        patrols += rider.police.patrols ? 1 : 0;
    }
    // Whoever has crashed comes again.
    check(patrols == 2 && race.counts[RideEventKind::COP_COMES] >= 3, std::format("with the guide's example {} patrol after a minute, who came {} times", patrols, race.counts[RideEventKind::COP_COMES] - 1));
}

// --- At the ends, and around a circuit ---

const TrackPath& pathOf(const World& world) { return *world.content.tracks.find(world.track)->path; }

// Before the finish a patrol turns round. Whoever gets beyond it all the same stands there, and can come again.
void testFinish(const Content& content, const WorldMap& map) {
    int patrols = 0, wanted_back = 0, rode_beyond = 0, stopped = 0;
    for (const TextId& track : {baseId(TRACK_BAYSIDE), circuitOf(content)}) {
        ModRace race(content, map, {.track = track, .computer_riders = 0}, "");
        race.world.rules.mode = pathOf(race.world).start != 0 ? GameMode::THREE_LAPS : GameMode::THRASH;
        race.rides = false;
        race.run(6);
        const float finish = finishDist(pathOf(race.world), race.world.rules.mode);
        const RiderId id = callPolice(race.world, {.dist = finish - 500, .duty = PoliceDuty::PATROL, .speed = 20});
        expect(static_cast<bool>(id), "a patrol before the finish");
        bool turns = false, is_beyond = false;
        race.run(60, [&] {
            const Rider& cop = *race.world.riders.find(id);
            is_beyond = is_beyond || cop.info.cop_finished;
            turns = turns || (!is_beyond && cop.police.patrols_backward);
        });
        const Rider& cop = *race.world.riders.find(id);
        patrols++;
        wanted_back += turns ? 1 : 0;
        rode_beyond += is_beyond ? 1 : 0;
        stopped += is_beyond && hasStopped(cop) && isFree(race.world, cop) ? 1 : 0;
    }
    check(patrols == 2 && wanted_back == patrols && stopped == rode_beyond,
          std::format("{} of {} patrols turn round before the finish; {} rode beyond it, and {} of those stand there", wanted_back, patrols, rode_beyond, stopped));
}

// Round after round against the race, what the host sends stays right.
void testRoundsBack(const Content& content, const WorldMap& map) {
    ModRace race(content, map, {.track = circuitOf(content), .computer_riders = 0}, "");
    race.world.rules.mode = GameMode::SEVEN_LAPS;
    race.rides = false;
    race.run(6);
    const TrackPath& path = pathOf(race.world);
    const RiderId id = callPolice(race.world, {.dist = path.path_length * 0.5f, .duty = PoliceDuty::PATROL, .speed = 40, .is_backward = true});
    int wrong = 0, crashes = 0;
    race.run(240, [&] {
        wrong += race.world.step % 25 == 0 && !isWhole(race.world, map) ? 1 : 0;
        crashes += race.world.riders.find(id)->machine.tumbling ? 1 : 0;
    });
    const Rider& cop = *race.world.riders.find(id);
    std::printf("      from %.0f m against the race for 240 s: %.0f m now, lap %d, rode %.0f m, a round is %.0f m, %d steps crashed\n", static_cast<double>(path.path_length * 0.5f), static_cast<double>(race.distOf(cop)),
                cop.info.lap, static_cast<double>(cop.machine.odometer), static_cast<double>(path.lap_length), crashes);
    check(wrong == 0, "a patrol that rides round after round can be sent to everybody");
}

// In a later lap the road is as full as in the first one.
void testLaterLap(const Content& content, const WorldMap& map) {
    constexpr int SOME_CAR = 0;
    ModRace race(content, map, {.track = circuitOf(content), .computer_riders = 0}, "");
    race.world.rules.mode = GameMode::THREE_LAPS;
    race.rides = false;
    race.run(6);
    const TrackPath& path = pathOf(race.world);
    const float there = path.path_length * 0.5f;
    const VehicleId car = addVehicle(race.world, path, SOME_CAR, there, 1);
    race.world.vehicles.find(car)->body.speed = 0;
    const RiderId id = callPolice(race.world, {.dist = there + path.lap_length, .duty = PoliceDuty::PATROL});
    race.run(1);
    const Rider* const cop = race.world.riders.find(id);
    expect(cop != nullptr && cop->is_active, "a patrol in the second lap");
    const float gap = cop != nullptr ? RR_vec3Distance(cop->machine.body.pos, race.world.vehicles.find(car)->body.pos) : 0;
    check(gap > 25, std::format("comes {:.0f} m away from a car that is there", static_cast<double>(gap)));
}

// What a script may say at the wrong moment, or again and again.
void testSaidAgain(const Content& content, const WorldMap& map) {
    ModRace race(content, map, {.computer_riders = 0}, "");
    race.run(6);
    const auto callOne = [&](float ahead, PoliceDuty duty) { return callPolice(race.world, {.dist = race.distOf(*race.world.riders.find(race.player)) + ahead, .duty = duty}); };
    const RiderId id = callOne(200, PoliceDuty::WAITING);
    race.step();
    Rider& cop = *race.world.riders.find(id);
    expect(startChase(race.world, cop, race.player), "who waits can be sent after somebody");
    race.step();
    // In another race they are told only once.
    World once = race.world;
    int again = 0;
    for (int i = 0; i < 6 * RATE; i++) {
        std::vector<RideEvent> events;
        stepRace(once, map, race.inputs(), events);
        startChase(race.world, cop, race.player);
        race.step();
        const Rider& other = *once.riders.find(id);
        again += cop.orders.task == other.orders.task && cop.orders.task_step == other.orders.task_step && cop.machine.body.pos.x == other.machine.body.pos.x ? 1 : 0;
    }
    check(again == 6 * RATE, "told again in every step, they ride in the same way as if told once");
    race.world.rules.police.chase_seconds = 1;
    race.run(8);
    expect(hasStopped(cop), "they give up and stand");
    // Called to another place they are as good as gone from here.
    const bool is_the_same = callOne(400, PoliceDuty::PATROL) == id;
    const bool can_chase = startChase(race.world, cop, race.player);
    endChase(race.world, cop);
    race.run(2);
    check(is_the_same && !can_chase && !cop.police.is_called && cop.police.duty == PoliceDuty::PATROL && cop.controls_filter == ControlsFilter::NONE && cop.machine.body.speed > 5,
          "who is on their way to a patrol can't chase yet, and then rides");
}

// The first racers wait a little for the player. One who patrols far ahead of all isn't the first of them.
void testOthersRideOn(const Content& content, const WorldMap& map) {
    ModRace race(content, map, {.computer_riders = 9, .police = 1}, "");
    int slower = 0, differences = 0;
    race.run(60, [&] {
        World other = race.world;
        std::vector<TrackPos>& order = other.race.order;
        const RiderId id = race.cop()->machine.racer;
        std::erase_if(order, [&](const TrackPos& place) { return place.rider == id; });
        order.insert(order.begin(), {id, 5000});
        for (std::size_t i = 0; i < order.size(); i++) {
            other.riders.find(order[i].rider)->order = static_cast<int>(i);
        }
        other.riders.find(id)->police.duty = PoliceDuty::PATROL;
        std::vector<RideEvent> events;
        const auto speedIn = [&](World& world, RiderId rider) {
            Ride ride(world, map, makeStepLength(1.0f / RATE), events);
            return RR_cpuPackSpeed(CpuRider(ride, *world.riders.find(rider)));
        };
        for (const auto [rider_id, rider] : race.world.riders) {
            if (rider.control == RiderControl::COMPUTER && rider.info.racing) {
                const float speed = speedIn(race.world, rider_id);
                slower += speed != NO_SPEED_LIMIT ? 1 : 0;
                differences += speed != speedIn(other, rider_id) ? 1 : 0;
            }
        }
    });
    check(slower > 0 && differences == 0, std::format("with a patrol ahead the racers wait for the player as without: {} times slower, {} differences", slower, differences));
}

// --- How chases end ---

void testEnds(const Content& content, const WorldMap& map) {
    const std::string chase = LISTENS + R"(
        local cop
        events.onStep(function()
            if race.time() > 1 and not cop then cop = race.addPolice({ distance = 400, waiting = true }) end
            if shared.stop and cop.isChasing() then cop.endChase() end
        end)
        events.onPoliceSight(function(event) if event.rider.name() == 'Ann' and not shared.told then shared.told = 1 event.police.startChase(event.rider) end end)
        )";
    const std::vector<std::pair<std::string, std::function<void(ModRace&, std::vector<RideEvent>&)>>> ways = {
        {"caught", [&](ModRace& race, std::vector<RideEvent>& events) {
             Ride ride(race.world, map, makeStepLength(1.0f / RATE), events);
             bustRider(ride, *race.world.riders.find(race.player), *race.cop());
         }},
        {"crashed", [&](ModRace& race, std::vector<RideEvent>& events) {
             Ride ride(race.world, map, makeStepLength(1.0f / RATE), events);
             RR_bikeCrash(ride, race.cop()->machine);
         }},
        {"lost", [](ModRace& race, std::vector<RideEvent>&) { race.world.riders.remove(race.player); race.rides = false; }},
        {"called_off", [](ModRace& race, std::vector<RideEvent>&) { race.world.shared_values[textId("test_mod:stop")] = true; }},
        {"gave_up", [](ModRace& race, std::vector<RideEvent>&) { race.world.rules.police.chase_seconds = 3; }},
    };
    for (const auto& [reason, end] : ways) {
        ModRace race(content, map, {.computer_riders = 2}, chase);
        for (int i = 0; i < 60 * RATE && race.shared("starts") == 0; i++) {
            race.step();
        }
        race.run(1);
        std::vector<RideEvent> events;
        end(race, events);
        race.run(8);
        const Rider& cop = *race.cop();
        const bool is_over = cop.police.duty == PoliceDuty::WAITING && !cop.police.chased && !cop.police.is_siren_on && cop.orders.target.kind == AimKind::NOTHING;
        check(race.shared("starts") == 1 && race.shared("ends") == 1 && race.shared(reason) == 1 && is_over, std::format("{}: told once, and it is over", reason));
        if (reason == "called_off") {
            // To look at once planTask() has them stop: this has to be true then.
            std::printf("      told to stop 8 seconds ago they ride at %.0f m/s\n", static_cast<double>(cop.machine.body.speed));
            expect(hasStopped(cop) || cop.machine.body.speed >= 1, "once they stand they can come again somewhere else");
        }
        if (reason == "gave_up" || reason == "lost") {
            expect(cop.machine.body.speed < 2 && isFree(race.world, cop), "they stand, and can come again somewhere else");
        }
    }
    // Online somebody can take over any of the computer's riders.
    ModRace race(content, map, {.computer_riders = 2}, chase);
    for (int i = 0; i < 60 * RATE && race.shared("starts") == 0; i++) {
        race.step();
    }
    const int ends_before = race.shared("ends");
    Rider& cop = *race.cop();
    cop.control = RiderControl::PLAYER;
    race.run(1);
    check(ends_before == 0 && race.shared("ends") == 1 && race.shared("called_off") == 1 && cop.orders.task == RideTask::NONE, "a player takes over: told once, and without a task");
    // Also if the computer hasn't ridden for them yet.
    Rider& other = *race.world.riders.find(race.player);
    giveTask(race.world, other, RideTask::PATROL, {}, 0, true);
    race.step();
    check(!hasOwnWay(other.orders), "a task that was given just before somebody took over is gone");
}

// The usual ones, whom no mod tells anything: each chase that begins ends, and none begins twice.
void testUsual(const Content& content, const WorldMap& map) {
    double starts = 0, car_starts = 0;
    for (std::uint32_t seed = 1; seed <= 6; seed++) {
        const Setting setting = {.computer_riders = 6, .vehicles_per_km = 3, .police = 3, .police_per_km = 4, .seed = seed};
        ModRace race(content, map, setting, R"(
            local now, wrong = {}, 0
            events.onChaseStart(function(event)
                local who = event.police or event.vehicle
                if now[who] or not who.isChasing() then wrong = wrong + 1 end
                now[who] = event.rider
                shared.starts = (shared.starts or 0) + 1
                if event.vehicle then shared.car_starts = (shared.car_starts or 0) + 1 end
                shared.wrong = wrong
            end)
            events.onChaseEnd(function(event)
                local who = event.police or event.vehicle
                if now[who] ~= event.rider or not event.reason then wrong = wrong + 1 end
                now[who] = nil
                shared.wrong = wrong
            end)
            events.onStep(function()
                for who in pairs(now) do if not who.isInRace() or not who.isChasing() then wrong = wrong + 1 shared.wrong = wrong end end
            end)
            )");
        // The same race without a mod, to the last bit: whoever only listens changes nothing.
        ModRace silent(content, map, setting, "");
        bool is_same = true;
        for (int i = 0; i < 120 * RATE && race.world.race.phase != RacePhase::OVER; i++) {
            race.step();
            silent.step();
            if (i % 50 == 0) {
                World a = race.world;
                a.shared_values.clear();
                is_same = is_same && partsOf(a) == partsOf(silent.world);
            }
        }
        expect(is_same && race.shared("wrong") == 0, "chases begin and end by turns, and listening changes nothing");
        starts += race.shared("starts");
        car_starts += race.shared("car_starts");
    }
    check(starts - car_starts >= 6 && car_starts >= 3, std::format("{:.0f} chases of the usual police on bikes and {:.0f} of cars are told of", starts - car_starts, car_starts));
}

// --- Cars ---

void testCars(const Content& content, const WorldMap& map) {
    // The model that the original has for police cars.
    constexpr int POLICE_CAR = 29;
    const auto runCar = [&](const std::string& on_step, const std::function<void(ModRace&, Vehicle&)>& after, float seconds, float chase_seconds = 60) {
        ModRace race(content, map, {.computer_riders = 6}, LISTENS + "events.onStep(function() for _, car in ipairs(race.vehicles()) do " + on_step + " end end)");
        race.world.rules.police.car_chase_seconds = chase_seconds;
        race.run(6);
        const VehicleId id = addVehicle(race.world, *race.world.content.tracks.find(race.world.track)->path, POLICE_CAR, 400, 1);
        race.world.vehicles.find(id)->chase_time = chase_seconds;
        race.run(seconds, [&] { after(race, *race.world.vehicles.find(id)); });
        return race;
    };
    const auto lastOf = [](const World& world) {
        const Rider* last = nullptr;
        for (const TrackPos& place : world.race.order) {
            const Rider* const rider = world.riders.find(place.rider);
            last = rider->info.racing ? rider : last;
        }
        return last;
    };
    int steps = 0, by_chosen = 0, by_front = 0;
    int follows = 0;
    float nearest = 1000;
    const ModRace chosen = runCar("if not shared.told and car.isPolice() then shared.told = car.startChase(race.riders()[#race.riders()]) and 1 or 0 shared.who = race.riders()[#race.riders()].name() end shared.now = car.chaseTarget() and car.chaseTarget().name() or '-'",
                                  [&](ModRace& race, Vehicle& car) {
                                      const Rider* const wanted = race.world.riders.find(car.chased);
                                      if (wanted == nullptr || car.mode != DriveMode::OVERTAKE) {
                                          return;
                                      }
                                      steps++;
                                      const float front = race.world.race.order[static_cast<std::size_t>(race.world.race.front)].dist;
                                      by_chosen += std::fabs(car.dist - race.distOf(*wanted)) < 45 ? 1 : 0;
                                      by_front += std::fabs(car.dist - front) < 45 ? 1 : 0;
                                      nearest = steps > 200 ? std::min(nearest, std::fabs(car.dist - race.distOf(*wanted))) : nearest;
                                      // As the original's: 5 m/s faster than they are, but at junctions it brakes.
                                      follows += std::fabs(car.target_speed - wanted->machine.body.speed - 5) < 2 ? 1 : 0;
                                  }, 50);
    std::printf("      a car chases %s for %d steps: %d of them within 45 m of them, %d of the first; %d steps at their speed + 5, nearest %.0f m\n", chosen.sharedText("who").c_str(), steps, by_chosen, by_front, follows, static_cast<double>(nearest));
    check(chosen.shared("told") == 1 && steps > 400 && follows > steps * 3 / 4 && nearest < 15 && by_chosen > by_front, "a police car goes after the one whom the mod has chosen, and catches up with them");
    expect(chosen.shared("car_starts") == 1 && chosen.shared("car_ends") <= 1, "which is one chase");

    int overtakes = 0;
    bool was_passed = false;
    const ModRace ignoring = runCar("if car.isPolice() then car.endChase() end shared.chasing = car.isChasing() and 1 or 0", [&](ModRace& race, Vehicle& car) {
        overtakes += car.mode == DriveMode::OVERTAKE ? 1 : 0;
        was_passed = was_passed || race.distOf(*lastOf(race.world)) > car.dist + 20;
    }, 60);
    check(overtakes == 0 && was_passed && ignoring.shared("car_starts") == 0 && ignoring.shared("chasing") == 0, "one that the mod calls off never chases, whoever passes");
    check(ignoring.shared("car_sights") >= 5, std::format("but it sees {:.0f} of them", ignoring.shared("car_sights")));

    bool drops_back = false;
    const ModRace tired = runCar("if not shared.told and car.isPolice() then shared.told = car.startChase(race.riders()[1]) and 1 or 0 end", [&](ModRace& race, Vehicle& car) {
        drops_back = drops_back || (race.shared("car_ends") == 1 && car.mode == DriveMode::LANE && car.body.speed < 31);
    }, 70, 6);
    check(tired.shared("told") == 1 && tired.shared("gave_up") == 1 && tired.shared("car_starts") == 1 && drops_back, "after its time it gives up, back in its lane at the usual speed");

    // What else scripts can ask.
    const ModRace asked = runCar("shared.kind = car.kind() shared.model = car.model() or '-' shared.dist = car.distance() shared.x = car.position() shared.oncoming = car.isOncoming() and 1 or 0", [](ModRace&, Vehicle&) {}, 3);
    check(asked.sharedText("kind") == "VehicleKind.POLICE_CAR" && asked.sharedText("model").starts_with("base:model_") && asked.shared("dist") > 400 && asked.shared("oncoming") == 0,
          "a script knows its kind, model and place: " + asked.sharedText("model"));
}

// --- Rules and calls ---

void testRules(const Content& content, const WorldMap& map) {
    ModRace race(content, map, {.computer_riders = 4, .police = 2, .police_per_km = 1}, R"(
        events.onStep(function()
            if race.step() == 200 then
                race.setPoliceRules({ most_riders = 9, chase_seconds = 12.5, car_speed = 40, per_km = 20 })
                shared.most = race.policeRules().most_riders shared.speed = race.policeRules().car_speed
            end
        end))");
    race.run(60);
    int police = 0;
    for (const auto [id, rider] : race.world.riders) {
        police += isComputersPolice(rider) ? 1 : 0;
    }
    check(police == 9 && race.shared("most") == 9 && race.shared("speed") == 40 && race.world.rules.police.chase_seconds == 12.5f,
          std::format("a mod changes the rules in the race: {} police now, {} came", police, race.counts[RideEventKind::COP_COMES]));
    expect(race.counts[RideEventKind::COP_COMES] > 5, "and more of them come");
    PoliceRules fewer = race.world.rules.police;
    fewer.most_riders = 0;
    setPoliceRules(race.world, fewer);
    race.step();
    int away = 0;
    for (const auto [id, rider] : race.world.riders) {
        away += isComputersPolice(rider) && !rider.is_active ? 1 : 0;
    }
    expect(away == 0 && isWhole(race.world, map), "with fewer, those who aren't out leave the race");
    // Whoever is out stays, and has to count when there may be more again.
    PoliceRules more = fewer;
    more.most_riders = 9;
    int most = 0;
    for (int i = 0; i < 10; i++) {
        setPoliceRules(race.world, more);
        for (auto [id, rider] : race.world.riders) {
            rider.is_active = rider.is_active || isComputersPolice(rider);
        }
        int count = 0;
        for (const auto [id, rider] : race.world.riders) {
            count += isComputersPolice(rider) ? 1 : 0;
        }
        most = std::max(most, count);
        setPoliceRules(race.world, fewer);
    }
    check(most == 9, std::format("however often that changes, there are never more than {}", most));

    ModRace calls(content, map, {.computer_riders = 2}, R"(
        events.onStep(function()
            if race.step() == 200 then
                local bo = race.addPolice({ distance = 1500, patrol = true, bike = 'base:bike_police_cruiser' })
                shared.bike = bo.bike() shared.police = bo.isPolice() and 1 or 0
                local cy = race.addPolice({ distance = 1500, waiting = true, profile = race.riders()[2].profile() })
                shared.name = cy.name() shared.same = cy == bo and 1 or 0
                shared.beyond = race.addPolice({ distance = 900000 }) == nil and 1 or 0
                race.removePolice(cy)
                cy.setSiren(true) bo.setSiren(true)
            end
            if race.step() == 1000 then shared.sirens = race.riders()[4].hasSiren() and 1 or 0 race.removePolice(race.riders()[4]) end
        end))");
    calls.run(50);
    int out = 0;
    for (const auto [id, rider] : calls.world.riders) {
        out += isComputersPolice(rider) && rider.is_active ? 1 : 0;
    }
    check(calls.sharedText("bike") == "base:bike_police_cruiser" && calls.shared("police") == 1 && !calls.sharedText("name").empty() && calls.shared("same") == 0, "a certain bike, a certain rider");
    check(calls.shared("beyond") == 1 && calls.counts[RideEventKind::COP_COMES] == 1 && out == 0, "nobody comes beyond the finish, nor whom the mod has removed before they came, and who is out goes by a call");
    check(calls.shared("sirens") == 1 && calls.counts[RideEventKind::SIREN_ON] == 1, "a patrol has its siren on if the mod wants it");
}

// --- Sent to another PC ---

World rebuilt(const World& world, const WorldMap& map) {
    World copy;
    copy.content = world.content;
    bool is_right = true;
    for (const auto& [key, part] : partsOf(world)) {
        is_right = is_right && setPart(copy, key, part);
    }
    if (!is_right || !isWhole(copy, map)) {
        expect(false, "every part of a race is taken back");
    }
    return copy;
}

const std::string BUSY = R"(
    local cops = {}
    events.onStep(function()
        if race.time() < 2 or race.phase() ~= RacePhase.RACING then return end
        if race.step() % 100 == 0 and #cops < 6 then
            local ways = { { patrol = true, speed = 15 }, { patrol = true, backward = true }, { waiting = true } }
            local way = ways[#cops % 3 + 1]
            way.near = race.riders()[1] way.ahead = 200 + 60 * #cops
            table.insert(cops, race.addPolice(way))
        end
        for i, cop in ipairs(cops) do
            if race.step() % 700 == 50 * i then cop.endChase() end
            if race.step() % 700 == 350 + 50 * i then cop.setSiren(({ true, false, nil })[i % 3 + 1]) end
        end
        for _, car in ipairs(race.vehicles()) do
            if car.isPolice() and race.step() % 400 == 0 then car.startChase(race.riders()[random.int(3)]) end
            if car.isPolice() and race.step() % 400 == 300 then car.endChase() end
        end
    end)
    events.onPoliceSight(function(event) (event.police or event.vehicle).startChase(event.rider) end)
)";

void testSentOn(const Content& content, const WorldMap& map) {
    std::map<PoliceDuty, int> duties;
    int differences = 0, times = 0, called = 0, cars = 0, steps_done = 0;
    for (std::uint32_t seed = 1; seed <= 4; seed++) {
        ModRace race(content, map, {.track = content.tracks[seed % content.tracks.size()].id, .computer_riders = 5, .vehicles_per_km = 4, .police = 2, .police_per_km = 4, .seed = seed}, BUSY);
        race.world.rules.has_own_randoms = seed % 2 == 0;
        race.world.rules.police.chase_seconds = 7;
        for (int i = 0; i < 90 * RATE && race.world.race.phase != RacePhase::OVER; i++) {
            race.step();
            bool is_one_called = false;
            for (const auto [id, rider] : race.world.riders) {
                is_one_called = is_one_called || rider.police.is_called;
            }
            if (i % 77 != 0 && !is_one_called) {
                continue;
            }
            times++;
            for (const auto [id, rider] : race.world.riders) {
                duties[rider.police.duty] += isComputersPolice(rider) && rider.is_active ? 1 : 0;
                called += rider.police.is_called ? 1 : 0;
            }
            for (const auto [id, vehicle] : race.world.vehicles) {
                cars += vehicle.chase == CarChase::CHOSEN ? 1 : 0;
            }
            World a = race.world;
            World b = rebuilt(race.world, map);
            std::vector<RideEvent> events, other_events;
            for (int more = 0; more < 150; more++) {
                const std::vector<RiderInput> inputs = race.inputs();
                stepRace(a, map, inputs, events);
                stepRace(b, map, inputs, other_events);
                steps_done++;
            }
            differences += partsOf(a) != partsOf(b) || events.size() != other_events.size() ? 1 : 0;
        }
    }
    check(differences == 0 && times > 60, std::format("put together again {} times in the middle of it, the race rides on the same for {} steps", times, steps_done));
    check(duties[PoliceDuty::PATROL] > 10 && duties[PoliceDuty::CHASE] > 10 && duties[PoliceDuty::WAITING] > 10 && duties[PoliceDuty::NONE] > 10 && called > 0 && cars > 3,
          std::format("with {} on patrol, {} in a chase, {} waiting, {} as usual, {} still to come, {} cars after somebody", duties[PoliceDuty::PATROL], duties[PoliceDuty::CHASE],
                      duties[PoliceDuty::WAITING], duties[PoliceDuty::NONE], called, cars));
}

void testHostile(const Content& content, const WorldMap& map) {
    ModRace race(content, map, {.computer_riders = 2, .vehicles_per_km = 5}, BUSY);
    race.run(20);
    expect(isWhole(race.world, map), "a race with patrols is whole");
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN(), ENDLESS = std::numeric_limits<float>::infinity();
    for (const float bad : {NOT_A_NUMBER, ENDLESS, -1e9f}) {
        for (float PoliceState::* const member : {&PoliceState::patrol_speed, &PoliceState::call_dist}) {
            World world = race.world;
            world.riders.find(race.player)->police.*member = bad;
            expect(!isWhole(world, map), "a number that is none, endless or far too small is refused");
        }
    }
    // What is allowed but makes no sense does no harm: everybody is told everything.
    Random random{5};
    int out = 0;
    for (int round = 0; round < 40; round++) {
        World world = race.world;
        for (auto [id, rider] : world.riders) {
            PoliceState& police = rider.police;
            police.duty = static_cast<PoliceDuty>(RR_randI(random, POLICE_DUTY_COUNT));
            police.chased = {static_cast<std::uint32_t>(RR_randI(random, 12)), static_cast<std::uint32_t>(RR_randI(random, 3))};
            police.patrols = RR_randI(random, 2) == 0;
            police.patrols_backward = RR_randI(random, 2) == 0;
            police.patrol_speed = RR_randF(random, FASTEST_ORDER);
            police.is_called = RR_randI(random, 2) == 0;
            police.call_dist = RR_randF(random, 2 * FARTHEST_ORDER) - FARTHEST_ORDER;
        }
        for (auto [id, vehicle] : world.vehicles) {
            vehicle.chase = static_cast<CarChase>(RR_randI(random, CAR_CHASE_COUNT));
            vehicle.chased = {static_cast<std::uint32_t>(RR_randI(random, 12)), 1};
            vehicle.chase_time = 30;
        }
        out += isWhole(world, map) ? 0 : 1;
        std::vector<RideEvent> events;
        for (int i = 0; i < 100; i++) {
            stepRace(world, map, std::vector<RiderInput>(world.riders.slotCount()), events);
        }
    }
    expect(out == 0, "and whatever else a hostile PC could send is ridden with");
}

// --- Online ---

void testOnline(const Content& content, const WorldMap& map, const char* title, BadNetworkSettings network) {
    std::printf("%s\n", title);
    auto plan = std::make_shared<ScriptPlan>();
    std::vector<RiderId> cops;
    std::map<PoliceDuty, int> duties;
    plan->on_step = [&](World& world) {
        const Rider* const first = firstPlayer(world);
        if (first == nullptr || world.race.phase != RacePhase::RACING) {
            return;
        }
        const RiderId player = first->machine.racer;
        if (world.step % 150 == 0 && cops.size() < 5) {
            const bool patrols = cops.size() % 2 == 0;
            PoliceCall call;
            call.dist = trackPosOf(world, *first).dist + 250;
            call.duty = patrols ? PoliceDuty::PATROL : PoliceDuty::WAITING;
            call.speed = 15;
            call.is_backward = cops.size() == 2;
            if (const RiderId cop = callPolice(world, call)) {
                cops.push_back(cop);
            }
        }
        for (std::size_t i = 0; i < cops.size(); i++) {
            Rider* const cop = world.riders.find(cops[i]);
            if (cop == nullptr) {
                continue;
            }
            duties[cop->police.duty]++;
            if (world.step % 500 == 40 * i) {
                startChase(world, *cop, player);
            } else if (world.step % 500 == 250 + 40 * i) {
                endChase(world, *cop);
            }
        }
        for (auto [id, vehicle] : world.vehicles) {
            if (vehicle.kind == VehicleKind::POLICE_CAR && world.step % 200 == 0) {
                startChase(world, vehicle, player);
            }
        }
    };
    HostSettings settings = raceSettings(5, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.race.rules.vehicles_per_km = 5;
    settings.race.rules.police.per_km = 3;
    settings.race.rules.police.most_riders = 1;
    settings.make_scripts = makeTestScripts(plan);
    Session session(std::move(settings), network);
    const auto join = [&](const char* name) {
        JoinSettings joining;
        joining.names = {name};
        joining.bike = content.bikes[0].id;
        joining.network = network;
        session.join(std::move(joining));
        session.idle(3);
    };
    const auto ride = [&](double seconds) {
        session.run(seconds, [&](TestClient& test_client, std::size_t player) {
            const Rider* const own = test_client.rider(player);
            return own != nullptr && own->is_active ? roadInput(test_client.client->world(), *own, 0) : RiderInput{};
        });
    };
    join("Ann");
    ride(40);
    join("Bob");  // in the middle of it
    ride(30);
    plan->on_step = {};  // what a script changes after the last step the clients only hear of with the next one
    ride(1);
    session.checkAgreement();
    check(duties[PoliceDuty::PATROL] > 0 && duties[PoliceDuty::CHASE] > 0 && duties[PoliceDuty::WAITING] > 0, std::format("with {} police by the mod's word", cops.size()));
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    addLogListener([](const LogRecord& record) {
        if (record.category == "lua") {
            s_script_errors++;
            std::printf("      %.*s\n", static_cast<int>(record.message.size()), record.message.data());
        }
    });
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("patrol_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        const WorldMap& map = assets->world;
        testComingOnPatrol(content, map);
        testPatrolChases(content, map);
        testPatrolJoinsRace(content, map);
        testOrdersOnPatrol(content, map);
        testWaiting(content, map);
        testFromStart(content, map);
        testFinish(content, map);
        testRoundsBack(content, map);
        testLaterLap(content, map);
        testSaidAgain(content, map);
        testOthersRideOn(content, map);
        testEnds(content, map);
        testUsual(content, map);
        testCars(content, map);
        testRules(content, map);
        testSentOn(content, map);
        testHostile(content, map);
        testOnline(content, map, "Online, no lag", GOOD_NETWORK);
        testOnline(content, map, "Online, 100 ms each way +-30 ms, 10% lost, 5% twice, 5% out of order", WORSE_NETWORK);
        expect(s_script_errors == 0, "no script failed");
    }
    return finishTest("patrol_test");
}
