// The computer's riders: where they ride, how fast, whom they hit, and who they are. Ours against the original's cpu.c,
// racer.c, lane.c, pace.c and fight.c. Whole races of them are in whole_ride_test.
#include <algorithm>
#include <bit>
#include <cstdio>
#include <format>

#include "attack_variations.hpp"
#include "bike_variations.hpp"
#include "calls.hpp"
#include "game/core/float_mode.hpp"
#include "game/physics/bike_controls.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/race/grudges.hpp"
#include "game/riders/cpu_attack.hpp"
#include "game/riders/cpu_drive.hpp"
#include "game/riders/lane.hpp"
#include "game/riders/pace.hpp"
#include "game/riders/pick.hpp"
#include "original_buttons.hpp"

namespace {

bool hasTraffic(Call& call) { return call.memory().console().cpu.read32(call.memory().global("g_traffic_count")) != 0; }

CpuRider riderOf(Call& call) {
    ::Rider& rider = call.racer(0);
    if (rider.control != RiderControl::COMPUTER) {
        call.skip("a player");
    }
    return {call.ride(), rider};
}

// --- Variations ---

template <typename Kind>
TextId anyOf(Random& random, const ContentList<Kind>& list) {
    return list[static_cast<u32>(RR_randI(random, static_cast<int>(list.size())))].id;
}

// Another character, in another place of the same race.
void changeCharacter(Call& call, Random& random, ::Rider& rider) {
    const RiderTables& tables = call.world().content.riders;
    if (chance(random, 50)) {
        rider.character.profile = anyOf(random, tables.profiles);
        rider.character.drive = anyOf(random, tables.drive_styles);
        rider.character.fight = anyOf(random, tables.fight_styles);
        rider.character.pace = anyOf(random, tables.pace_styles);
    }
}

void changeWheels(Random& random, Bike& bike) {
    for (BikeWheel& wheel : bike.wheel) {
        wheel.state = chance(random, 20) ? WheelState::SLIDING : wheel.state;
    }
    if (chance(random, 30)) {
        bike.sin_slip_angle = RR_randF(random, 0.4f);
    }
}

// Their order on the track again, after some have moved.
void sortRace(Call& call) {
    World& world = call.world();
    RaceState& race = world.race;
    for (TrackPos& place : race.order) {
        place.dist = RR_racerInfoDist(call.ride(), *world.riders.find(place.rider));
    }
    std::ranges::stable_sort(race.order, std::greater(), &TrackPos::dist);
    race.leader = 0;
    for (std::size_t i = race.order.size(); i-- > 0;) {
        ::Rider& rider = *world.riders.find(race.order[i].rider);
        rider.order = static_cast<int>(i);
        race.leader = rider.control == RiderControl::PLAYER ? static_cast<int>(i) : race.leader;
    }
}

// Somewhere else on the track, often just before an obstacle.
void moveAlongTrack(Call& call, Random& random, ::Rider& rider) {
    const TrackPath& path = call.ride().path;
    int node = 2 * RR_randI(random, path.end / 2);
    float t = RR_rand01(random);
    const std::vector<Obstacle>& obstacles = call.world().race.obstacles;
    if (!obstacles.empty() && chance(random, 70)) {
        rider.cpu.next_obstacle = static_cast<u32>(RR_randI(random, static_cast<int>(obstacles.size())));
        const Obstacle& obstacle = obstacles[rider.cpu.next_obstacle];
        RR_pathPlaceAt(path, std::max(obstacle.dist - RR_randF(random, 60), 0.0f), 0, node, t);
        rider.cpu.next_obstacle -= std::min(rider.cpu.next_obstacle, static_cast<u32>(RR_randI(random, 3)));
    }
    if (node < path.start || node + 2 >= path.end) {
        return;
    }
    RR_racerInfoMove(path, rider.info, node, t);
    rider.path.node = node;
    const Vec2f place = RR_bezier2Point(path.nodeCurve(node), t);
    const Vec2f right = RR_bezier2Normal(path.nodeCurve(node), t);
    const float offset = between(random, -12, 12);
    rider.path.road_offset = offset;
    for (Body* const body : {&rider.machine.body, &rider.body.body}) {
        body->pos.x = place.x + right.x * offset;
        body->pos.y = place.y + right.y * offset;
    }
    int seg = node;
    Vec2f out;
    rider.path.normal = right;
    if (RR_pathCross(path, RR_vec3ToVec2(rider.body.body.pos), seg, rider.path.offset, rider.path.t, out, rider.path.normal)) {
        rider.path.seg = seg;
        rider.path.off_since = -1;
    }
}

RiderId anybodyElse(Call& call, Random& random, const ::Rider& rider) {
    const std::vector<TrackPos>& order = call.world().race.order;
    const RiderId id = order[static_cast<std::size_t>(RR_randI(random, static_cast<int>(order.size())))].rider;
    return id == rider.machine.racer ? RiderId() : id;
}

void changePlayers(Call& call, Random& random) {
    if (chance(random, 70)) {
        return;
    }
    // The players are always the first ones.
    const int own = static_cast<int>(call.racer(0).machine.racer.index);
    const int players = std::min(1 + RR_randI(random, 4), own);
    for (int i = 0; i < players; i++) {
        call.world().riders.find({static_cast<u32>(i), 1})->control = RiderControl::PLAYER;
    }
    call.racer(0).cpu.number = own - playerCount(call.world());
}

void changeDriving(Call& call, Random& random) {
    World& world = call.world();
    world.random.seed = RR_randNext(random);
    ::Rider& rider = call.racer(0);
    CpuState& cpu = rider.cpu;
    Bike& bike = rider.machine;
    changePlayers(call, random);
    changeCharacter(call, random, rider);
    if (chance(random, 60)) {
        moveAlongTrack(call, random, rider);
    }
    cpu.main_target = chance(random, 70) ? anybodyElse(call, random, rider) : RiderId();
    cpu.near_target = chance(random, 70) ? anybodyElse(call, random, rider) : RiderId();
    for (const RiderId target : {cpu.main_target, cpu.near_target}) {
        if (target) {
            decisionOn(cpu, target).wants_hit = chance(random, 70);
        }
    }
    for (const RiderId target : {cpu.main_target, cpu.near_target}) {
        // Near enough to ride up to.
        if (::Rider* const other = world.riders.find(target); other != nullptr && chance(random, 60) && rider.info.node + 2 < call.ride().path.end) {
            RR_racerInfoMove(call.ride().path, other->info, rider.info.node, RR_rand01(random));
            other->info.lap = rider.info.lap;
            other->path.offset = between(random, -8, 8);
            other->path.road_offset = other->path.offset;
        }
    }
    if (world.rules.mode == GameMode::THREE_LAPS) {
        rider.info.lap = RR_randI(random, 3);
    }
    sortRace(call);
    if (chance(random, 40)) {
        bike.body.speed = RR_randF(random, 70);
        bike.body.vel = RR_vec3Scale(bike.forward_axis, bike.body.speed);
    }
    changeWheels(random, bike);
    if (chance(random, 25)) {
        bike.sin_bank_angle = between(random, -0.9f, 0.9f);
        bike.cos_bank_angle = std::sqrt(1 - bike.sin_bank_angle * bike.sin_bank_angle);
    }
    if (chance(random, 50)) {
        bike.gear = bike.params.max_gear;
    }
    cpu.slip_time = chance(random, 15) ? RR_randF(random, 0.5f) : cpu.slip_time;
    cpu.cruise_time = chance(random, 10) ? world.race.clock - 1 : cpu.cruise_time;
    cpu.cruise_offset = chance(random, 30) ? between(random, -12, 12) : cpu.cruise_offset;
    cpu.smooth_speed = chance(random, 30) ? RR_randF(random, 20) : cpu.smooth_speed;
    cpu.stuck_checks = RR_randI(random, 3);
    if (chance(random, 25)) {
        // On their turn to look whether they are stuck, or for the way.
        world.phase_steps = bike.racer.index * 2 + (chance(random, 50) ? 64u : 28u) * static_cast<u32>(RR_randI(random, 50));
    }
    if (chance(random, 15)) {
        rider.path.off_since = world.race.time;
        rider.path.off_ridden = bike.odometer;
    }
    if (chance(random, 20)) {
        world.step = bike.racer.index + 16u * static_cast<u32>(RR_randI(random, 50));
    }
    rider.path.at_end = chance(random, 5);
    rider.body.daze_timer = chance(random, 10) ? 1.0f : 0.0f;
}

// Lets somebody else ride close by, a little faster or slower.
void bringNear(Call& call, Random& random, const ::Rider& rider, RiderId id) {
    ::Rider* const other = call.world().riders.find(id);
    if (other == nullptr || chance(random, 25)) {
        return;
    }
    const float side = between(random, -2.5f, 2.5f);
    const float ahead = between(random, -3, 3);
    const Axes& axes = rider.machine.body.axes;
    other->body.body.pos = RR_vec3Add(rider.body.body.pos, RR_vec3Add(RR_vec3Scale(axes.x, ahead), RR_vec3Scale(axes.y, side)));
    other->body.body.vel = RR_vec3Add(rider.body.body.vel, {between(random, -5, 5), between(random, -5, 5), 0});
    other->path.offset = rider.path.offset - side;
    other->path.road_offset = rider.path.road_offset - side;
}

void changeDeeds(Call& call, Random& random, ::Rider& doer, const ::Rider& victim) {
    const auto some = [&] { return chance(random, 40); };
    doer.deeds = {};
    doer.deeds.riders.push_back({.victim = victim.machine.racer, .bumped = some(), .attacked = some(), .hit = some(), .knocked_out = some(),
                                 .ever_bumped = some(), .ever_attacked = some(), .ever_hit = some(), .knockouts = static_cast<u32>(RR_randI(random, 3))});
    for (GangDeed& deed : doer.deeds.gangs.values) {
        deed = {some(), some(), some(), some(), some(), static_cast<u32>(RR_randI(random, 3))};
    }
    static_cast<void>(call);
}

// In the middle of a fight, whatever came before.
void changeFight(Call& call, Random& random) {
    World& world = call.world();
    changeDriving(call, random);
    ::Rider& rider = call.racer(0);
    CpuState& cpu = rider.cpu;
    RiderAttack& attack = rider.body.attack;
    varyAttack(call, random, rider);
    const float time = world.race.time;
    const float clock = world.race.clock;
    cpu.target_time = chance(random, 40) ? time - 1 : time + 1;
    for (auto [id, other] : world.riders) {
        if (id.index >= world.race.order.size()) {
            continue;
        }
        other.gang = chance(random, 50) ? static_cast<Gang>(1 + RR_randI(random, GANG_COUNT - 1)) : other.gang;
        if (id != rider.machine.racer) {
            CpuDecision& decision = decisionOn(cpu, id);
            decision.next_time = chance(random, 50) ? time - 1 : time + between(random, 0, 9);
            decision.wants_hit = decision.wants_hit || chance(random, 30);
            changeDeeds(call, random, other, rider);
        }
    }
    bringNear(call, random, rider, cpu.main_target);
    bringNear(call, random, rider, cpu.near_target);
    rider.body.nearest = chance(random, 70) ? cpu.near_target : anybodyElse(call, random, rider);
    rider.body.next_nearest = chance(random, 70) ? cpu.main_target : anybodyElse(call, random, rider);
    rider.body.next_nearest_distance = RR_randF(random, 6);
    rider.info.nearest = chance(random, 80) ? cpu.near_target : anybodyElse(call, random, rider);
    rider.info.nearest_gap = between(random, -5, 5);
    constexpr AttackMove MOVES[] = {AttackMove::PUNCH_TAP, AttackMove::PUNCH, AttackMove::BACKHAND_TAP, AttackMove::BACKHAND,
                                    AttackMove::KICK_TAP, AttackMove::KICK, AttackMove::WHEEL_JAM};
    cpu.next_attack = chance(random, 25) ? AttackMove::NONE : MOVES[RR_randI(random, std::size(MOVES))];
    cpu.held_buttons = chance(random, 50) ? RideButtons{} : RideButtons{chance(random, 50) ? RideButton::PUNCH : RideButton::KICK};
    cpu.attack_time = chance(random, 80) ? clock - 0.5f : clock + 0.5f;
    for (float* const taunt : {&cpu.taunt_time, &cpu.win_taunt_time}) {
        *taunt = chance(random, 30) ? -1 : clock + between(random, -2, 1);
    }
    attack.can_attack = chance(random, 85);
    attack.side = chance(random, 50) ? 1.0f : -1.0f;
    attack.timer = RR_randF(random, 0.8f);
    rider.machine.body.euler.x = between(random, -0.6f, 0.6f);
    if (chance(random, 40)) {
        world.step = rider.machine.racer.index + 16u * static_cast<u32>(RR_randI(random, 50));
    }
}

// Two of them, for what they remember.
void changeGrudge(Call& call, Random& random) {
    World& world = call.world();
    ::Rider& a = call.racer(0);
    ::Rider& b = call.racer(1);
    world.random.seed = RR_randNext(random);
    if (chance(random, 80)) {
        b.machine.body.pos = RR_vec3Add(a.machine.body.pos, {between(random, -2, 2), between(random, -2, 2), 0});
    }
    a.body.nearest = chance(random, 80) ? b.machine.racer : anybodyElse(call, random, a);
    a.body.next_nearest = anybodyElse(call, random, a);
    for (auto [id, rider] : world.riders) {
        if (id.index >= world.race.order.size() || rider.control == RiderControl::PLAYER) {
            continue;
        }
        for (const TrackPos& other : world.race.order) {
            CpuDecision& decision = decisionOn(rider.cpu, other.rider);
            decision.wants_hit = chance(random, 25);
            decision.next_time = world.race.time + between(random, -1, 8);
        }
    }
}

// --- The checks ---

template <typename Function>
CallCheck check(const char* name, Function ours, int variations, int only_every, int least_calls = 1) {
    return {.function = name,
            .ours = [ours](Call& call) {
                CpuRider self = riderOf(call);
                ours(call, self);
            },
            .variations = variations,
            .vary = [](Call& call, Random& random) {
                riderOf(call);
                changeDriving(call, random);
            },
            .only_every = only_every,
            .least_calls = least_calls};
}

void waitControls(Call& call, CpuRider& self) {
    Cpu& cpu = call.memory().console().cpu;
    const u16 held_before = cpu.read16(call.raw(2));
    RideControls controls;
    controls.changed = fromOriginal(cpu.read16(call.raw(1)));
    controls.held = fromOriginal(held_before);
    controls.throttle = call.number(3);
    controls.turn = call.number(4);
    controls.steer = call.vec3(5);
    RR_cpuWaitControls(call.world(), self.rider, controls);
    call.number(3) = controls.throttle;
    call.number(4) = controls.turn;
    call.vec3(5) = controls.steer;
    constexpr u16 COMPARED = static_cast<u16>(~CONTROLLER_BUTTON_B);
    call.leaves(1, toOriginal(controls.changed), COMPARED);
    call.leaves(2, toOriginal(controls.held), COMPARED);
}

void setThrottle(Call& call, CpuRider& self) {
    RideButtons held = fromOriginal(call.memory().console().cpu.read16(call.raw(3)));
    RR_cpuSetThrottle(self, held, call.number(4));
    call.leaves(3, toOriginal(held), static_cast<u16>(~CONTROLLER_BUTTON_B));
}

template <typename Function>
CallCheck fightCheck(const char* name, Function ours, int variations, int only_every) {
    CallCheck made = check(name, ours, variations, only_every);
    made.vary = [](Call& call, Random& random) {
        riderOf(call);
        changeFight(call, random);
    };
    return made;
}

// Those that press buttons: void name(Racer *racer, u16 *held).
CallCheck buttonsCheck(const char* name, void (*ours)(CpuRider&, RideButtons&), int variations, int only_every) {
    return fightCheck(name, [ours](Call& call, CpuRider& self) {
        RideButtons held = fromOriginal(call.memory().console().cpu.read16(call.raw(1)));
        ours(self, held);
        call.leaves(1, toOriginal(held), static_cast<u16>(~CONTROLLER_BUTTON_B));
    }, variations, only_every);
}

CallCheck targetCheck(const char* name, RiderId (*ours)(const CpuRider&)) {
    return fightCheck(name, [ours](Call& call, CpuRider& self) {
        const RiderId target = ours(self);
        call.result(target ? static_cast<int>(call.memory().racerAddress(static_cast<int>(target.index))) : 0);
    }, 20, 5);
}

CallCheck grudgeCheck(const char* name, void (*ours)(Ride&, ::Rider&, ::Rider&), int least_calls = 1) {
    return {.function = name,
            .ours = [ours](Call& call) { ours(call.ride(), call.racer(0), call.racer(1)); },
            .variations = 100,
            .vary = changeGrudge,
            .least_calls = least_calls};
}

// Those behind them in the original's list aren't set up yet.
void init(Call& call, CpuRider& self) {
    const u32 own = self.rider.machine.racer.index;
    for (auto [id, rider] : call.world().riders) {
        rider.cpu.is_ready = rider.cpu.is_ready && id.index < own;
    }
    RR_racerPathInit(call.ride(), self.rider);
    RR_cpuInit(self);
}

CallCheck driveCheck(int variations, int only_every) {
    return check("RR_cpuDrive", [](Call& call, CpuRider& self) {
        if (hasTraffic(call)) {
            call.skip("with traffic");
        }
        RR_cpuDrive(self);
    }, variations, only_every);
}

CallCheck throttleCheck(int variations, int only_every) {
    CallCheck made = check("RR_cpuSetThrottle", setThrottle, variations, only_every);
    made.vary = [](Call& call, Random& random) {
        const PathPos& path = riderOf(call).rider.path;
        changeDriving(call, random);
        call.memory().console().cpu.regs.gpr[A0 + 1] = static_cast<u32>(path.seg);
        call.memory().console().cpu.regs.gpr[A0 + 2] = std::bit_cast<u32>(path.t);
    };
    return made;
}

CallCheck offsetCheck(int variations, int only_every) {
    return check("RR_cpuPickOffset", [](Call& call, CpuRider& self) {
        if (hasTraffic(call)) {
            call.skip("with traffic");
        }
        RR_cpuPickOffset(self);
    }, variations, only_every);
}

// --- By hand: the list of gaps, and who rides ---

class HandCalls {
public:
    explicit HandCalls(const OriginalGame& game)
        : m_race(game, {.name = "by hand"}), m_cpu(m_race.console().cpu), m_tables(game.content.riders), m_copy(m_race.memory().makeCopy()) {
        m_race.start();
    }

    bool run() {
        constexpr int TIMES = 20000;
        for (int i = 0; i < TIMES; i++) {
            testGaps();
        }
        std::printf("RR_gapListCut and RR_cpuPickGap: %d roads, %d of them blocked, %d too full for the original, %d differences\n", TIMES, m_blocked, m_too_full, m_gap_differences);
        for (int i = 0; i < TIMES / 4; i++) {
            testPick();
        }
        std::printf("RR_cpuPickRiders: %d races with %d riders, %d differences\n", m_races, m_riders, m_pick_differences);
        constexpr int STEPS = 300;
        for (int i = 0; i < STEPS && m_race.step(); i++) {
            testRunControls();
        }
        std::printf("RR_racerRunControls: %d calls, %d differences\n", m_rolls, m_roll_differences);
        return m_rolls > 0 && m_roll_differences == 0 && m_gap_differences == 0 && m_pick_differences == 0 && m_races > 1000;
    }

private:
    // Cuts some strips out of a road and then chooses a gap.
    void testGaps() {
        constexpr u32 STRIP = Console::SCRATCH, COUNT = STRIP + 8, GAP = COUNT + 4, FIRST_LIST = STRIP + 0x100, SECOND_LIST = STRIP + 0x200;
        constexpr u32 ROOM = 11;
        const ConsoleFloats float_mode;
        GapList lists[2];
        for (GapList& list : lists) {
            list.add({-between(m_random, 6, 16), between(m_random, 6, 16)});
        }
        const int strips = RR_randI(m_random, 9);
        std::array<u32, 2> counts = {1, 1};
        for (const u32 which : {0u, 1u}) {
            const u32 address = which == 0 ? FIRST_LIST : SECOND_LIST;
            m_cpu.writeFloat(address, lists[which].gaps[0].x);
            m_cpu.writeFloat(address + 4, lists[which].gaps[0].y);
        }
        for (int i = 0; i < strips; i++) {
            const float middle = between(m_random, -16, 16);
            float half = RR_randF(m_random, chance(m_random, 15) ? 16.0f : 1.5f);
            for (const u32 which : {0u, 1u}) {
                RR_gapListCut(lists[which], {middle - half, middle + half});
                m_cpu.writeFloat(STRIP, middle - half);
                m_cpu.writeFloat(STRIP + 4, middle + half);
                m_cpu.write32(COUNT, counts[which]);
                for (u32 gap = 0; static_cast<s32>(gap) < static_cast<s32>(m_cpu.read32(COUNT)); gap = m_cpu.read32(GAP) + 1) {
                    if (m_cpu.read32(COUNT) >= ROOM) {
                        m_too_full++;
                        return;
                    }
                    m_cpu.write32(GAP, gap);
                    m_race.console().callInt("RR_gapListCut", STRIP, COUNT, GAP, which == 0 ? FIRST_LIST : SECOND_LIST);
                }
                counts[which] = m_cpu.read32(COUNT);
                half += 1.2f;
            }
        }
        bool is_same = true;
        for (const u32 which : {0u, 1u}) {
            is_same = is_same && counts[which] == lists[which].count;
            for (u32 i = 0; i < counts[which] && is_same; i++) {
                const u32 address = (which == 0 ? FIRST_LIST : SECOND_LIST) + 8 * i;
                is_same = m_cpu.readFloat(address) == lists[which].gaps[i].x && m_cpu.readFloat(address + 4) == lists[which].gaps[i].y;
            }
        }
        if (is_same && counts[0] + counts[1] == 0) {
            m_blocked++;
            return;
        }
        // Without a clear gap the original may look before the list; then ours keeps to what they want.
        const float offset = between(m_random, -14, 14);
        const float wanted = between(m_random, -14, 14);
        GameMemory& memory = m_race.memory();
        memory.read(m_copy);
        World& world = m_copy.world;
        world.bugs = OriginalBugs::defaults(BugScope::IN_RACE);
        std::vector<RideEvent> events;
        Ride ride(world, memory.map(), memory.stepLength(), events);
        CpuRider self(ride, *world.riders.find({1u + static_cast<u32>(RR_randI(m_random, 10)), 1}));
        const float ours = RR_cpuPickGap(self, offset, wanted, lists[0], lists[1]);
        const float original = m_race.console().callFloat("RR_cpuPickGap", memory.racerAddress(static_cast<int>(self.rider.machine.racer.index)), offset, wanted,
                                                          static_cast<f32>(counts[0]), FIRST_LIST, static_cast<f32>(counts[1]), SECOND_LIST);
        is_same = is_same && ours == original && memory.compare(m_copy).empty();
        if (!is_same && m_gap_differences++ < 3) {
            std::printf("    RR_cpuPickGap at %g, wanted %g: original %g, ours %g\n", offset, wanted, original, ours);
        }
    }

    // A race of any level for one to four players of any gang.
    void testPick() {
        constexpr u32 SETUP = Console::SCRATCH;
        constexpr RaceLevel LEVELS[] = {RaceLevel::LEVEL_1, RaceLevel::LEVEL_2, RaceLevel::LEVEL_3, RaceLevel::LEVEL_4, RaceLevel::LEVEL_5, RaceLevel::SCOOTER, RaceLevel::INSANITY};
        GameMemory& memory = m_race.memory();
        const int players = 1 + RR_randI(m_random, 4);
        const int racers = players + RR_randI(m_random, 12 - players);
        const int police = players == 1 && racers >= 3 ? RR_randI(m_random, 3) : 0;  // as in the original's menus; else it can run out of skills
        RiderPick pick;
        pick.level = LEVELS[RR_randI(m_random, std::size(LEVELS))];
        pick.counts = {(racers + 2) / 3, (racers + 1) / 3, 0, racers / 3, 0, 0, police, 0};
        pick.skill_min = RR_rand01(m_random) - 0.5f;
        pick.skill_max = pick.skill_min + 1;
        std::vector<Gang> gangs;
        for (int i = 0; i < players; i++) {
            gangs.push_back(static_cast<Gang>(1 + RR_randI(m_random, GANG_COUNT - 1)));
        }
        // The original finds nobody and crashes. A player among the police makes it take a skill that it never set.
        if (std::ranges::count(gangs, Gang::COPS) > 0 || !haveRiders(pick, gangs[0])) {
            return;
        }
        const Registers registers = m_cpu.regs;
        m_cpu.mark();
        for (int i = 0; i < GameMemory::MAX_RACERS; i++) {
            const u32 racer = memory.racerAddress(i);
            m_cpu.write16(racer + at::Racer::is_cpu.offset, i >= players);
            m_cpu.write16(racer + at::Racer::active.offset, 1);
            if (i < players) {
                m_cpu.write32(racer + at::Racer::gang.offset, static_cast<u32>(gangs[static_cast<std::size_t>(i)]));
            }
        }
        m_cpu.write32(SETUP + at::RaceSetup::type.offset, static_cast<u32>(pick.level) + 1);
        for (u32 i = 0; i < pick.counts.size(); i++) {
            m_cpu.write16(SETUP + at::RaceSetup::count.offset + 2 * i, static_cast<u16>(pick.counts[i]));
        }
        Random random{RR_randNext(m_random)};
        m_cpu.write32(memory.global("s_rand_seed"), random.seed);
        m_race.console().callInt("RR_cpuPickRiders", SETUP, pick.skill_min, pick.skill_max, pick.first_skill, pick.first_count);
        const std::vector<PickedRider> picked = RR_cpuPickRiders(m_tables, pick, gangs, random);
        bool is_same = m_cpu.read32(memory.global("s_rand_seed")) == random.seed && static_cast<int>(picked.size()) == racers + police - players;
        for (std::size_t i = 0; i < picked.size() && is_same; i++) {
            const u32 racer = memory.racerAddress(players + static_cast<int>(i));
            const u32 number = (m_cpu.read32(racer + at::Racer::profile.offset) - memory.global("g_racer_profiles")) / at::RacerProfile::SIZE;
            const RiderProfile& profile = *m_tables.profiles.find(picked[i].profile);
            is_same = m_tables.profiles[number].id == picked[i].profile && nameAt(racer) == profile.names[static_cast<std::size_t>(picked[i].name)] &&
                      static_cast<Gang>(m_cpu.read32(racer + at::Racer::gang.offset)) == profile.gang &&
                      bikeId(static_cast<int>(m_cpu.read32(racer + at::Racer::bike_kind.offset))) == profile.bike;
        }
        m_cpu.rewind();
        m_cpu.regs = registers;
        m_races++;
        m_riders += static_cast<int>(picked.size());
        if (!is_same && m_pick_differences++ < 3) {
            std::printf("    level %d with %d players and %d riders: others were picked\n", static_cast<int>(pick.level) + 1, players, racers);
        }
    }

    // After the finish, which none of the races above gets to.
    void testRunControls() {
        GameMemory& memory = m_race.memory();
        const ConsoleFloats float_mode;
        const Registers registers = m_cpu.regs;
        m_cpu.mark();
        for (u32 i = 1; i <= 10; i++) {
            memory.read(m_copy);
            m_copy.world.bugs = OriginalBugs::defaults(BugScope::IN_RACE);
            std::vector<RideEvent> events;
            Ride ride(m_copy.world, memory.map(), memory.stepLength(), events);
            ::Rider& rider = *m_copy.world.riders.find({i, 1});
            changeWheels(m_random, rider.machine);
            memory.write(m_copy);
            RR_racerRunControls(ride, rider);
            m_race.console().callInt("RR_racerRunControls", memory.racerAddress(static_cast<int>(i)));
            m_rolls++;
            std::vector<Difference> differences = memory.compare(m_copy);
            // Some of the bike's sounds draw from the same row in the original.
            std::erase_if(differences, [](const Difference& difference) { return difference.member.starts_with("the random seed"); });
            if (!differences.empty() && m_roll_differences++ < 3) {
                std::printf("    RR_racerRunControls: %s: original %s, ours %s\n", differences[0].member.c_str(), differences[0].original.c_str(), differences[0].ours.c_str());
            }
            m_cpu.rewind();
        }
        m_cpu.regs = registers;
    }

    bool haveRiders(const RiderPick& pick, Gang first) const {
        const auto has_any = [&](Gang gang) {
            for (const auto& [id, profile] : m_tables.profiles) {
                if (profile.gang == gang && profile.level == pick.level) {
                    return true;
                }
            }
            return false;
        };
        for (std::size_t i = 0; i < pick.counts.size(); i++) {
            if (pick.counts[i] > 0 && !has_any(m_tables.gang_order[static_cast<std::size_t>(first)][i])) {
                return false;
            }
        }
        return true;
    }

    std::string nameAt(u32 racer) const {
        std::string name;
        for (u32 address = racer + at::Racer::name.offset; m_cpu.read8(address) != 0 && name.size() < 12; address++) {
            name += static_cast<char>(m_cpu.read8(address));
        }
        return name;
    }

    OriginalRace m_race;
    Cpu& m_cpu;
    const RiderTables& m_tables;
    RaceCopy m_copy;
    Random m_random{.seed = 3};
    int m_blocked = 0, m_too_full = 0, m_gap_differences = 0;
    int m_races = 0, m_riders = 0, m_pick_differences = 0;
    int m_rolls = 0, m_roll_differences = 0;
};

CallCheck allFixed(CallCheck check) {
    check.is_all_fixed = true;
    return check;
}

}  // namespace

int main() {
    std::vector<RaceSetup> races(standardRaces().begin(), standardRaces().end());
    races.push_back({.name = "three laps", .track = 38, .level = RaceLevel::LEVEL_2, .mode = GameMode::THREE_LAPS, .bike = 4, .driver = Driver::WILD, .seed = 9});
    for (RaceSetup& race : races) {
        race.left_out = {"RR_trafficSpawn", "RR_copSpawn", "RR_propSpawn"};
    }
    const auto speed_limit = [](const char* name, float (*ours)(const CpuRider&)) {
        return check(name, [ours](Call& call, CpuRider& self) { call.result(ours(self)); }, 12, 97);
    };
    int failed = runCallTest("computer_riders_test", {
        driveCheck(12, 43),
        check("RR_cpuInit", init, 0, 1),
        check("RR_cpuReset", [](Call&, CpuRider& self) { RR_cpuReset(self); }, 40, 1),
        check("RR_cpuWaitControls", waitControls, 6, 11),
        check("RR_cpuRandOffset", [](Call& call, CpuRider& self) { call.result(RR_cpuRandOffset(self)); }, 20, 1),
        check("RR_cpuIsStuck", [](Call& call, CpuRider& self) { call.result(RR_cpuIsStuck(self)); }, 40, 1),
        throttleCheck(20, 53),
    }, races);
    const auto attack_check = [] { return buttonsCheck("RR_cpuAttack", RR_cpuAttack, 25, 23); };
    failed += runCallTest("computer_riders_test, fights", {
        attack_check(),
        buttonsCheck("RR_cpuTaunt", RR_cpuTaunt, 20, 5),
        buttonsCheck("RR_cpuWinTaunt", RR_cpuWinTaunt, 20, 5),
        targetCheck("RR_cpuMainTarget", RR_cpuMainTarget),
        fightCheck("RR_attackSide", [](Call& call, CpuRider& self) { call.result(RR_attackSide(self)); }, 20, 1),
        grudgeCheck("RR_grudgeBump", RR_grudgeBump),
        grudgeCheck("RR_grudgeAttack", RR_grudgeAttack),
        grudgeCheck("RR_grudgeHit", RR_grudgeHit),
        grudgeCheck("RR_grudgeKnockout", [](Ride& ride, ::Rider& a, ::Rider& b) { RR_grudgeKnockout(ride, a, b); }),
    }, races);
    failed += runCallTest("computer_riders_test, parts", {
        offsetCheck(20, 53),
        speed_limit("RR_cpuAheadThrottle", RR_cpuAheadThrottle),
        speed_limit("RR_cpuAheadSpeed", RR_cpuAheadSpeed),
        speed_limit("RR_cpuPackSpeed", RR_cpuPackSpeed),
    }, races);
    // How they ride and fight is the original's whatever the player has fixed.
    failed += runCallTest("computer_riders_test, all bugs off", {
        allFixed(driveCheck(12, 43)),
        allFixed(throttleCheck(20, 53)),
        allFixed(offsetCheck(20, 53)),
        allFixed(attack_check()),
        allFixed(grudgeCheck("RR_grudgeBump", RR_grudgeBump)),
        allFixed(grudgeCheck("RR_grudgeAttack", RR_grudgeAttack)),
        allFixed(grudgeCheck("RR_grudgeHit", RR_grudgeHit)),
        allFixed(speed_limit("RR_cpuPackSpeed", RR_cpuPackSpeed)),
    }, races);
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    const bool is_right = !game || HandCalls(*game).run();
    return failed == 0 && is_right ? 0 : 1;
}
