// Not a test: how much a ride depends on the length of the steps, and how long a step takes. Only our own code runs here.
//
//     ride_rates ROM lab       single things on an endless flat road: speeding up, turning, wheelies, throws
//     ride_rates ROM handling  how fast and how evenly a bike follows its controls
//     ride_rates ROM hills     which hills give air, compared with 25 steps a second
//     ride_rates ROM races     whole races on real tracks with the same riders and the same wishes
//     ride_rates ROM wheelies  how soon a wheelie that is held throws the rider off
//     ride_rates ROM speed     how long a step takes for so many riders
//
// The original makes as many steps as it can draw.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/core/angles.hpp"
#include "game/physics/bike_parts.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/racer_info.hpp"

namespace {

using u32 = std::uint32_t;

constexpr float RADIANS_TO_DEGREES = 57.29578f;
struct Pace {
    int rate;
    Handling handling = Handling::ORIGINAL;
    bool has_n64_jumps = false;
};
constexpr Pace PACES[] = {{17}, {20}, {25}, {30}, {60}, {25, Handling::QUICK}, {60, Handling::ORIGINAL, true}};
constexpr int RATE_COUNT = std::size(PACES);
constexpr const char* BIKES[] = {"base:bike_dumoto_750", "base:bike_firecracker_700", "base:bike_rattler_950", "base:bike_dumoto_600"};

struct Lab {
    const Assets& assets;
    const Content& content;
    WorldMap no_ground;  // the ground is flat where there is none
};

// --- A line of the table: the mean of many values at each rate ---

class Row {
public:
    explicit Row(std::string name) : m_name(std::move(name)) {}
    void add(int rate, double value) {
        m_sum[rate] += value;
        m_squares[rate] += value * value;
        m_count[rate]++;
    }
    void print() const {
        std::printf("%-52s", m_name.c_str());
        for (int i = 0; i < RATE_COUNT; i++) {
            const double count = std::max(m_count[i], 1);
            const double mean = m_sum[i] / count;
            const double error = std::sqrt(std::max(m_squares[i] / count - mean * mean, 0.0) / count);
            std::printf(" %9.3f+-%-6.3f", mean, error);
        }
        std::printf(" n=%d\n", m_count[2]);
    }

private:
    std::string m_name;
    double m_sum[RATE_COUNT]{};
    double m_squares[RATE_COUNT]{};
    int m_count[RATE_COUNT]{};
};

void printHead(const char* title) {
    std::printf("\n%-52s", title);
    for (const Pace& pace : PACES) {
        std::printf(" %8d/s%-8s", pace.rate, pace.handling == Handling::QUICK ? " quick" : pace.has_n64_jumps ? " N64 air" : "");
    }
    std::printf("\n");
}

// --- One rider on the flat road ---

class LabRide {
public:
    LabRide(const Lab& lab, const char* bike, const Pace& pace, u32 seed) : m_lab(lab) {
        world.rules.steps_per_second = pace.rate;
        world.rules.handling = pace.handling;
        world.rules.has_n64_jumps = pace.has_n64_jumps;
        world.content = lab.content;
        world.rules.level = RaceLevel::LEVEL_3;
        world.random.seed = seed;
        const NewRider rider = {"Tester", *TextId::parse(bike)};
        startRace(world, baseId(TRACK_BAYSIDE), {&rider, 1});
        world.placed_objects.clear();  // no signs in the way
        while (world.race.phase != RacePhase::RACING) {
            step({});
        }
        m_heading = me().machine.body.euler.z;
    }

    Rider& me() { return *world.riders.find({0, 1}); }
    float seconds() const { return static_cast<float>(m_steps) * world.rules.stepSeconds(); }

    void step(const RiderInput& input) {
        me().path.off_since = -1;  // nobody misses him on the road
        events.clear();
        stepRace(world, m_lab.no_ground, {&input, 1}, events);
        m_steps++;
    }
    RiderInput straightOn() {
        RiderInput input;
        const float off = RR_angleDiff(m_heading, me().machine.body.euler.z);
        input.steer = static_cast<std::int8_t>(std::clamp(-off * 250, -80.0f, 80.0f));
        input.throttle = 255;
        return input;
    }
    // Speeds up straight on until he is that fast. False if he never is.
    bool reach(float speed) {
        for (const float end = seconds() + 40; seconds() < end;) {
            step(straightOn());
            if (me().machine.body.speed >= speed) {
                return true;
            }
        }
        return false;
    }
    bool has(RideEventKind kind) const {
        return std::ranges::any_of(events, [&](const RideEvent& event) { return event.kind == kind; });
    }

    World world;
    std::vector<RideEvent> events;

private:
    const Lab& m_lab;
    int m_steps = 0;
    float m_heading = 0;
};

void labSpeed(const Lab& lab) {
    printHead("straight on, flat road");
    for (const char* bike : BIKES) {
        Row to_20("  " + std::string(bike) + ": seconds to 20 m/s"), to_40("    to 40 m/s"), top("    top speed, m/s"), brake("    metres from 40 m/s to 5, brake");
        for (int r = 0; r < RATE_COUNT; r++) {
            LabRide ride(lab, bike, PACES[r], 1);
            const float start = ride.seconds();
            ride.reach(20);
            to_20.add(r, ride.seconds() - start);
            ride.reach(40);
            to_40.add(r, ride.seconds() - start);
            LabRide fast = ride;
            for (const float end = fast.seconds() + 60; fast.seconds() < end;) {
                fast.step(fast.straightOn());
            }
            top.add(r, fast.me().machine.body.speed);
            const Vec3f from = ride.me().machine.body.pos;
            for (const float end = ride.seconds() + 20; ride.me().machine.body.speed > 5 && ride.seconds() < end;) {
                RiderInput input = ride.straightOn();
                input.throttle = 0;
                input.buttons.set(RideButton::BRAKE, true);
                ride.step(input);
            }
            brake.add(r, RR_vec3Distance(from, ride.me().machine.body.pos));
        }
        to_20.print();
        to_40.print();
        top.print();
        brake.print();
    }
}

void labTurns(const Lab& lab) {
    printHead("full stick for 2 s, throttle held (mean of 4 bikes)");
    for (const float speed : {15.0f, 30.0f, 45.0f}) {
        Row turned(std::format("  from {} m/s: degrees turned", speed)), aside("    metres to the side"), left("    speed after it"), first("    degrees in the first 0.5 s"),
            slides("    in a slide, seconds"), falls("    falls");
        for (int r = 0; r < RATE_COUNT; r++) {
            for (const char* bike : BIKES) {
                LabRide ride(lab, bike, PACES[r], 1);
                if (!ride.reach(speed)) {
                    continue;
                }
                const Body& body = ride.me().machine.body;
                const Vec3f from = body.pos;
                const float way = std::atan2(body.vel.y, body.vel.x);
                float before = way, sum = 0, half = 0, sliding = 0;
                bool fell = false;
                for (int i = 0; i < 2 * PACES[r].rate; i++) {
                    RiderInput input;
                    input.steer = 80;
                    input.throttle = 255;
                    ride.step(input);
                    const float now = std::atan2(body.vel.y, body.vel.x);
                    sum += RR_angleDiff(before, now);
                    before = now;
                    half = i + 1 == PACES[r].rate / 2 ? sum : half;
                    fell |= ride.me().machine.tumbling;
                    sliding += ride.me().machine.state >= BikeState::REAR_SLIDE && ride.me().machine.state <= BikeState::BURNOUT ? 1.0f / static_cast<float>(PACES[r].rate) : 0;
                }
                turned.add(r, std::fabs(sum) * RADIANS_TO_DEGREES);
                first.add(r, std::fabs(half) * RADIANS_TO_DEGREES);
                aside.add(r, std::fabs((body.pos.x - from.x) * -std::sin(way) + (body.pos.y - from.y) * std::cos(way)));
                left.add(r, body.speed);
                slides.add(r, sliding);
                falls.add(r, fell);
            }
        }
        for (const Row* row : {&turned, &first, &aside, &left, &slides, &falls}) {
            row->print();
        }
    }
}

// Steers for a second and lets go, at half and full stick.
void labSteering(const Lab& lab) {
    constexpr float HELD = 1.5f, WATCHED = 4;
    printHead("steering for 1.5 s, throttle held (mean of 4 bikes)");
    for (const float speed : {20.0f, 35.0f, 50.0f}) {
        for (const int stick : {30, 80}) {
            Row lean_half(std::format("  from {} m/s, stick {}: s to half the lean", speed, stick)), lean_most("    s to 90% of it"), lean("    the lean, degrees"),
                turn_half("    s to half the turning"), turn_most("    s to 90% of it"), turn("    the turning, degrees a second"), tail("    let go: degrees it still turns"),
                back("    and then back the other way"), upright("    s until it leans less than 3 degrees"), slides("    in a slide, seconds"), falls("    falls");
            for (int r = 0; r < RATE_COUNT; r++) {
                for (const char* bike : BIKES) {
                    LabRide ride(lab, bike, PACES[r], 1);
                    if (!ride.reach(speed)) {
                        continue;
                    }
                    const Bike& me = ride.me().machine;
                    const float dt = 1.0f / static_cast<float>(PACES[r].rate);
                    std::vector<float> leans, turns;
                    float before = std::atan2(me.body.vel.y, me.body.vel.x), sliding = 0;
                    bool fell = false;
                    for (float time = 0; time < HELD + WATCHED - dt / 2; time += dt) {
                        RiderInput input;
                        input.steer = static_cast<std::int8_t>(time < HELD - dt / 2 ? stick : 0);
                        input.throttle = 255;
                        ride.step(input);
                        const float now = std::atan2(me.body.vel.y, me.body.vel.x);
                        turns.push_back(RR_angleDiff(before, now) * RADIANS_TO_DEGREES / dt);
                        before = now;
                        leans.push_back(me.body.euler.x * RADIANS_TO_DEGREES);
                        sliding += me.state >= BikeState::REAR_SLIDE && me.state <= BikeState::BURNOUT ? dt : 0;
                        fell |= me.tumbling;
                    }
                    slides.add(r, sliding);
                    falls.add(r, fell);
                    if (fell) {
                        continue;
                    }
                    const auto held = static_cast<std::size_t>(std::lround(HELD / dt));
                    const auto mean_at_end = [&](const std::vector<float>& values) {
                        const auto count = static_cast<std::size_t>(std::lround(0.3f / dt));
                        float sum = 0;
                        for (std::size_t i = held - count; i < held; i++) {
                            sum += values[i];
                        }
                        return sum / static_cast<float>(count);
                    };
                    const auto seconds_to = [&](const std::vector<float>& values, float part) {
                        const float goal = mean_at_end(values) * part;
                        float last = 0;
                        for (std::size_t i = 0; i < held; i++) {
                            if (values[i] / goal >= 1) {
                                return (static_cast<float>(i) + (goal - last) / (values[i] - last)) * dt;
                            }
                            last = values[i];
                        }
                        return HELD;
                    };
                    const float side = mean_at_end(turns) < 0 ? -1.0f : 1.0f;
                    lean_half.add(r, seconds_to(leans, 0.5f));
                    lean_most.add(r, seconds_to(leans, 0.9f));
                    lean.add(r, std::fabs(mean_at_end(leans)));
                    turn_half.add(r, seconds_to(turns, 0.5f));
                    turn_most.add(r, seconds_to(turns, 0.9f));
                    turn.add(r, std::fabs(mean_at_end(turns)));
                    float on = 0, other = 0, upright_after = WATCHED;
                    for (std::size_t i = held; i < turns.size(); i++) {
                        (turns[i] * side > 0 ? on : other) += std::fabs(turns[i]) * dt;
                    }
                    for (std::size_t i = leans.size(); i-- > held && std::fabs(leans[i]) < 3;) {
                        upright_after = static_cast<float>(i - held) * dt;
                    }
                    tail.add(r, on);
                    back.add(r, other);
                    upright.add(r, upright_after);
                }
            }
            for (const Row* row : {&lean_half, &lean_most, &lean, &turn_half, &turn_most, &turn, &tail, &back, &upright, &slides, &falls}) {
                row->print();
            }
        }
    }
}

// Alone along real roads: a driver who only corrects his line.
void roadLines(const Lab& lab) {
    constexpr const char* TRACKS[] = {"base:track_bayside", "base:track_downtown", "base:track_country_express", "base:track_coastal_tour", "base:track_terminal_ride", "base:track_bumps_n_jumps"};
    printHead("alone along 6 roads for 90 s with 4 bikes");
    Row off("  metres beside his line, mean"), worst("    at most in 95 of 100 steps"), sways("  changes of the steering's side, a minute"), slides("  slides begun, a minute"), sliding("    seconds in them, a minute"),
        falls("  falls, a minute"), speed("  mean speed, m/s");
    for (int r = 0; r < RATE_COUNT; r++) {
        for (const char* track : TRACKS) {
            for (const char* bike : BIKES) {
                World world;
                world.content = lab.content;
                world.rules.steps_per_second = PACES[r].rate;
                world.rules.handling = PACES[r].handling;
                world.rules.has_n64_jumps = PACES[r].has_n64_jumps;
                world.random.seed = 5;
                const NewRider rider = {"", *TextId::parse(bike), RiderControl::PLAYER};
                if (!startRace(world, *TextId::parse(track), {&rider, 1})) {
                    continue;
                }
                std::vector<RideEvent> events;
                std::vector<float> beside;
                int sign = 0, changes = 0, begun = 0, fallen = 0;
                float slide_seconds = 0;
                double metres = 0;
                bool was_sliding = false;
                for (int i = 0; i < 90 * PACES[r].rate; i++) {
                    const Rider& me = *world.riders.find({0, 1});
                    const RiderInput input = roadInput(world, me, 0);
                    events.clear();
                    stepRace(world, lab.assets.world, {&input, 1}, events);
                    if (me.info.finished) {
                        break;
                    }
                    const Bike& machine = me.machine;
                    if (!machine.tumbling && machine.body.speed > 10) {
                        beside.push_back(std::fabs(me.path.offset));
                        const int now = input.steer > 5 ? 1 : input.steer < -5 ? -1 : 0;
                        changes += now != 0 && sign != 0 && now != sign ? 1 : 0;
                        sign = now != 0 ? now : sign;
                    }
                    const bool is_sliding = machine.state >= BikeState::REAR_SLIDE && machine.state <= BikeState::BURNOUT;
                    begun += is_sliding && !was_sliding ? 1 : 0;
                    was_sliding = is_sliding;
                    slide_seconds += is_sliding ? world.rules.stepSeconds() : 0;
                    metres += machine.body.speed * world.rules.stepSeconds();
                    fallen += static_cast<int>(std::ranges::count(events, RideEventKind::RIDER_THROWN_OFF, &RideEvent::kind));
                }
                if (beside.empty()) {
                    continue;
                }
                const double minutes = world.race.time / 60;
                std::ranges::sort(beside);
                double sum = 0;
                for (const float one : beside) {
                    sum += one;
                }
                off.add(r, sum / static_cast<double>(beside.size()));
                worst.add(r, beside[beside.size() * 95 / 100]);
                sways.add(r, changes / minutes);
                slides.add(r, begun / minutes);
                sliding.add(r, slide_seconds / minutes);
                falls.add(r, fallen / minutes);
                speed.add(r, metres / minutes / 60);
            }
        }
    }
    for (const Row* row : {&off, &worst, &sways, &slides, &sliding, &falls, &speed}) {
        row->print();
    }
}

void labWheelies(const Lab& lab) {
    printHead("wheelie button held for 4 s");
    for (const float speed : {15.0f, 30.0f}) {
        Row up(std::format("  from {} m/s: seconds in a wheelie", speed)), steepest("    steepest, degrees"), falls("    tips over");
        for (int r = 0; r < RATE_COUNT; r++) {
            for (const char* bike : BIKES) {
                LabRide ride(lab, bike, PACES[r], 1);
                if (!ride.reach(speed)) {
                    continue;
                }
                float seconds = 0, most = 0;
                bool fell = false;
                for (int i = 0; i < 4 * PACES[r].rate; i++) {
                    RiderInput input = ride.straightOn();
                    input.pitch = -80;
                    input.buttons.set(RideButton::WHEELIE, true);
                    ride.step(input);
                    const Bike& bike_now = ride.me().machine;
                    fell |= bike_now.tumbling;
                    if (bike_now.state == BikeState::WHEELIE && !fell) {
                        seconds += 1.0f / static_cast<float>(PACES[r].rate);
                        most = std::max(most, -bike_now.body.euler.y * RADIANS_TO_DEGREES);
                    }
                }
                up.add(r, seconds);
                steepest.add(r, most);
                falls.add(r, fell);
            }
        }
        up.print();
        steepest.print();
        falls.print();
    }
}

// The same throw at every rate: up, and with a spin. From a metre above the road, as the ground holds on to a bike that
// doesn't get away from it in one step.
void labThrows(const Lab& lab) {
    constexpr int THROWS = 400;
    for (const bool is_hard : {false, true}) {
        printHead(is_hard ? "thrown up at 6 - 14 m/s with much spin, 30 m/s" : "thrown up at 2 - 6 m/s with little spin, 30 m/s");
        Row air("  seconds in the air first"), high("  metres high, bike"), falls("  falls"), off("  rider thrown off"), rider_high("    metres high, rider"),
            rider_far("    metres that he flies and slides"), rider_time("    seconds until he lies still"), bike_far("    metres that the bike goes on"),
            bike_time("    seconds until it lies still"), bike_turns("    turns of the bike"), slides("  back on its wheels in a slide");
        for (int r = 0; r < RATE_COUNT; r++) {
            std::vector<LabRide> starts;
            for (const char* bike : BIKES) {
                starts.emplace_back(lab, bike, PACES[r], 1);
                starts.back().reach(30);
            }
            for (int i = 0; i < THROWS; i++) {
                LabRide ride = starts[static_cast<std::size_t>(i) % starts.size()];
                Random random{static_cast<u32>(i) * 7919 + 5};
                ride.world.random.seed = static_cast<u32>(i) * 31 + 7;
                Rider& me = ride.me();
                Body& body = me.machine.body;
                const float spin = is_hard ? 900.0f : 250.0f;
                body.pos.z += 1;
                body.vel.z += is_hard ? 6 + RR_randF(random, 8) : 2 + RR_randF(random, 4);
                body.ang_mom.x += RR_randF(random, 2 * spin) - spin;
                body.ang_mom.y += RR_randF(random, 2 * spin) - spin;
                body.ang_mom.z += RR_randF(random, 2 * spin) - spin;
                Vec3f from = body.pos;
                from.z -= 1;
                float most = 0, rider_most = 0, in_air = 0, turned = 0, rider_still = 0, bike_still = 0;
                bool has_landed = false, was_thrown_off = false, has_slid = false;
                Vec3f off_at;
                for (int step = 0; step < 8 * PACES[r].rate; step++) {
                    ride.step(ride.straightOn());
                    if (ride.has(RideEventKind::PUT_BACK)) {
                        break;
                    }
                    const float dt = 1.0f / static_cast<float>(PACES[r].rate);
                    const float time = static_cast<float>(step + 1) * dt;
                    has_landed |= ride.has(RideEventKind::LAND);
                    in_air += has_landed ? 0 : dt;
                    if (ride.has(RideEventKind::RIDER_THROWN_OFF)) {
                        was_thrown_off = true;
                        off_at = body.pos;
                    }
                    most = std::max(most, body.pos.z - from.z);
                    turned += RR_vec3Length(body.ang_vel) * dt / 6.2831853f;
                    has_slid |= !me.machine.tumbling && me.machine.state >= BikeState::REAR_SLIDE && me.machine.state <= BikeState::SLIDING;
                    bike_still = body.speed > 0.5f ? time : bike_still;
                    if (was_thrown_off) {
                        rider_most = std::max(rider_most, me.body.body.pos.z - from.z);
                        rider_still = me.body.body.speed > 0.5f ? time : rider_still;
                    }
                }
                air.add(r, in_air);
                high.add(r, most);
                falls.add(r, me.machine.tumbling || was_thrown_off);
                off.add(r, was_thrown_off);
                slides.add(r, has_slid);
                if (was_thrown_off) {
                    rider_high.add(r, rider_most);
                    rider_far.add(r, RR_vec3Distance(off_at, me.body.body.pos));
                    rider_time.add(r, rider_still);
                    bike_far.add(r, RR_vec3Distance(off_at, body.pos));
                    bike_time.add(r, bike_still);
                    bike_turns.add(r, turned);
                }
            }
        }
        for (const Row* row : {&air, &high, &falls, &slides, &off, &rider_high, &rider_far, &rider_time, &bike_far, &bike_time, &bike_turns}) {
            row->print();
        }
    }
}

// --- Whole races ---

struct RaceCount {
    double minutes = 0;
    double metres = 0;
    int events[64]{};
    double state_seconds[14]{};
    double jump_seconds = 0;
    double flight_metres = 0;  // how far a rider gets from where he is thrown off
    double flight_height = 0;
    double flight_seconds = 0;
    int flights = 0;
};

// Each wants to be somewhere else on the road or beside it every few seconds, the same at every rate.
class Wishes {
public:
    Wishes(u32 seed, int riders) : m_now(static_cast<std::size_t>(riders)) { m_random.seed = seed; }

    RiderInput of(const World& world, const Rider& rider, std::size_t number, float seconds) {
        Wish& wish = m_now[number];
        const int part = static_cast<int>(seconds / SECONDS_EACH);
        while (m_part < part) {
            m_part++;
            for (Wish& next : m_now) {
                const int kind = RR_randI(m_random, 100);
                const float place = RR_rand01(m_random);
                next.offset = kind < 75 ? place * 10 - 5 : place * 50 - 25;
                const int stunt = RR_randI(m_random, 100);
                next.wheelie = stunt < 10;
                next.brakes = stunt >= 90;
                next.full_stick = stunt >= 80 && stunt < 90 ? (place < 0.5f ? -80 : 80) : 0;
            }
        }
        RiderInput input = roadInput(world, rider, wish.offset);
        const float since = seconds - static_cast<float>(part) * SECONDS_EACH;
        if (wish.full_stick != 0 && since < 0.7f) {
            input.steer = static_cast<std::int8_t>(wish.full_stick);
        }
        if (wish.brakes && since < 0.7f) {
            input.throttle = 0;
            input.buttons.set(RideButton::BRAKE, true);
            input.steer = static_cast<std::int8_t>(input.steer < 0 ? -80 : 80);
        }
        input.buttons.set(RideButton::WHEELIE, wish.wheelie && since < 1.5f);
        return input;
    }

private:
    static constexpr float SECONDS_EACH = 3;
    struct Wish {
        float offset = 0;
        int full_stick = 0;
        bool wheelie = false, brakes = false;
    };
    Random m_random;
    int m_part = -1;
    std::vector<Wish> m_now;
};

RaceCount runRace(const Lab& lab, const char* track, RaceLevel level, const Pace& pace, u32 seed) {
    constexpr int RIDERS = 12;
    constexpr float SECONDS = 100;
    RaceCount count;
    World world;
    world.content = lab.content;
    world.rules.level = level;
    world.rules.steps_per_second = pace.rate;
    world.rules.handling = pace.handling;
    world.rules.has_n64_jumps = pace.has_n64_jumps;
    world.random.seed = seed;
    const int rate = pace.rate;
    std::vector<NewRider> riders;
    for (int i = 0; i < RIDERS; i++) {
        riders.push_back({"", *TextId::parse(BIKES[(static_cast<std::size_t>(i) + seed) % std::size(BIKES)])});
    }
    if (!startRace(world, *TextId::parse(track), riders)) {
        std::printf("no track %s\n", track);
        return count;
    }
    Wishes wishes(seed * 77, RIDERS);
    std::vector<RiderInput> inputs(RIDERS);
    std::vector<RideEvent> events;
    struct Flight {
        bool is_on = false;
        Vec3f from;
        float highest = 0, seconds = 0;
    };
    std::vector<Flight> flights(RIDERS);
    const float step_seconds = world.rules.stepSeconds();
    const auto end_flight = [&](Flight& flight, const Vec3f& at) {
        if (flight.is_on) {
            count.flights++;
            count.flight_metres += RR_vec3Distance(flight.from, at);
            count.flight_height += flight.highest;
            count.flight_seconds += flight.seconds;
            flight.is_on = false;
        }
    };
    for (int step = 0; step < static_cast<int>(SECONDS) * rate; step++) {
        std::vector<Vec3f> before(RIDERS);
        for (auto [id, rider] : world.riders) {
            inputs[id.index] = wishes.of(world, rider, id.index, static_cast<float>(step) * step_seconds);
            before[id.index] = rider.body.body.pos;
            rider.machine.health = rider.machine.max_health;
        }
        events.clear();
        stepRace(world, lab.assets.world, inputs, events);
        for (const RideEvent& event : events) {
            count.events[static_cast<int>(event.kind)]++;
            Flight& flight = flights[event.rider.index];
            if (event.kind == RideEventKind::LAND) {
                count.jump_seconds += event.strength;
            } else if (event.kind == RideEventKind::PUT_BACK) {
                end_flight(flight, before[event.rider.index]);
            } else if (event.kind == RideEventKind::RIDER_THROWN_OFF) {
                flight = {.is_on = true, .from = world.riders.find(event.rider)->body.body.pos};
            }
        }
        for (auto [id, rider] : world.riders) {
            Flight& flight = flights[id.index];
            if (flight.is_on) {
                flight.highest = std::max(flight.highest, rider.body.body.pos.z - flight.from.z);
                flight.seconds += rider.body.body.speed > 0.5f ? step_seconds : 0;
            }
            count.state_seconds[static_cast<int>(rider.machine.state)] += step_seconds;
            count.metres += rider.machine.tumbling ? 0 : rider.machine.body.speed * step_seconds;
            count.minutes += step_seconds / 60;
        }
    }
    return count;
}

void races(const Lab& lab, int seeds) {
    constexpr const char* TRACKS[] = {"base:track_bayside", "base:track_downtown", "base:track_country_express", "base:track_coastal_tour", "base:track_terminal_ride", "base:track_carnage_2"};
    constexpr RaceLevel LEVELS[] = {RaceLevel::LEVEL_1, RaceLevel::LEVEL_3, RaceLevel::LEVEL_5};
    struct Job {
        const char* track;
        RaceLevel level;
        int rate;
        u32 seed;
        RaceCount count;
    };
    std::vector<Job> jobs;
    for (int seed = 1; seed <= seeds; seed++) {
        for (const char* track : TRACKS) {
            for (int r = 0; r < RATE_COUNT; r++) {
                jobs.push_back({track, LEVELS[seed % 3], r, static_cast<u32>(seed), {}});
            }
        }
    }
    std::atomic<std::size_t> next = 0;
    {
        std::vector<std::jthread> threads;
        for (int i = 0; i < 5; i++) {
            threads.emplace_back([&] {
                for (std::size_t number = next++; number < jobs.size(); number = next++) {
                    Job& job = jobs[number];
                    job.count = runRace(lab, job.track, job.level, PACES[job.rate], job.seed);
                }
            });
        }
    }
    printHead("whole races, 12 riders, 6 tracks, 100 s; per rider and minute if nothing else is said");
    const auto row = [&](const char* name, const std::function<double(const RaceCount&)>& value) {
        Row result(name);
        for (const Job& job : jobs) {
            result.add(job.rate, value(job.count));
        }
        result.print();
    };
    const auto each_minute = [&](const char* name, RideEventKind kind) {
        row(name, [kind](const RaceCount& count) { return count.events[static_cast<int>(kind)] / count.minutes; });
    };
    row("  mean speed on the bike, m/s", [](const RaceCount& count) { return count.metres / count.minutes / 60; });
    each_minute("  thrown off", RideEventKind::RIDER_THROWN_OFF);
    each_minute("  crashes told", RideEventKind::CRASH);
    each_minute("  put back", RideEventKind::PUT_BACK);
    each_minute("  steps with a wall hit", RideEventKind::HIT_WALL);
    each_minute("  steps with an object hit", RideEventKind::HIT_OBJECT);
    each_minute("  steps in which two bikes touch", RideEventKind::BIKES_TOUCH);
    each_minute("  hops over things", RideEventKind::HOP);
    each_minute("  slides across (SLIDE_START)", RideEventKind::SLIDE_START);
    each_minute("  slides saved (SLIDE_SAVED)", RideEventKind::SLIDE_SAVED);
    each_minute("  times in the air", RideEventKind::TAKE_OFF);
    row("    seconds each", [](const RaceCount& count) { return count.jump_seconds / std::max(count.events[static_cast<int>(RideEventKind::LAND)], 1); });
    const auto share = [&](const char* name, std::vector<BikeState> states) {
        row(name, [states](const RaceCount& count) {
            double seconds = 0;
            for (const BikeState state : states) {
                seconds += count.state_seconds[static_cast<int>(state)];
            }
            return seconds / count.minutes;
        });
    };
    share("  seconds with a sliding wheel", {BikeState::REAR_SLIDE, BikeState::FRONT_SLIDE, BikeState::SLIDING, BikeState::BURNOUT});
    share("  seconds in the air", {BikeState::AIRBORNE});
    share("  seconds in a wheelie", {BikeState::WHEELIE, BikeState::WHEELIE_SLIDE});
    share("  seconds in a stoppie", {BikeState::STOPPIE, BikeState::STOPPIE_SLIDE});
    share("  seconds down", {BikeState::DOWN_BODY, BikeState::DOWN_FRONT, BikeState::DOWN_REAR});
    row("  a thrown rider: metres until he is put back", [](const RaceCount& count) { return count.flight_metres / std::max(count.flights, 1); });
    row("    highest above where he left the bike, m", [](const RaceCount& count) { return count.flight_height / std::max(count.flights, 1); });
    row("    seconds until he lies still", [](const RaceCount& count) { return count.flight_seconds / std::max(count.flights, 1); });
}

// --- Where bikes leave the ground ---

struct Jump {
    int track, rate;
    float dist, seconds, height;
    bool ends_badly;
};

struct Pass {
    int track, rate;
    float from, to;
};

// Riders who only follow the road, one after the other, so that all meet each hill at much the same speed.
void ridesOverHills(const Lab& lab, const char* track, int track_number, int rate, u32 seed, std::vector<Jump>& jumps, std::vector<Pass>& passes) {
    constexpr int RIDERS = 6;
    constexpr float SECONDS = 150, BAD_LANDING = 1.5f;
    World world;
    world.content = lab.content;
    world.rules.steps_per_second = PACES[rate].rate;
    world.rules.handling = PACES[rate].handling;
    world.rules.has_n64_jumps = PACES[rate].has_n64_jumps;
    world.random.seed = seed;
    std::vector<NewRider> riders;
    for (u32 i = 0; i < RIDERS; i++) {
        riders.push_back({"", *TextId::parse(BIKES[(i + seed) % std::size(BIKES)])});
    }
    if (!startRace(world, *TextId::parse(track), riders)) {
        std::printf("no track %s\n", track);
        return;
    }
    struct Watched {
        bool is_up = false, was_touched = false;
        Jump jump = {};
        float ground = 0, last_hit = -10, landed = -10, from = -1, last = 0;
        int landed_jump = -1;
    };
    std::vector<Watched> watched(RIDERS);
    std::vector<RiderInput> inputs(RIDERS);
    std::vector<RideEvent> events;
    const float dt = world.rules.stepSeconds();
    for (float time = 0; time < SECONDS; time += dt) {
        for (auto [id, rider] : world.riders) {
            inputs[id.index] = roadInput(world, rider, static_cast<float>(id.index) * 1.6f - 4);
            rider.machine.health = rider.machine.max_health;
        }
        events.clear();
        stepRace(world, lab.assets.world, inputs, events);
        for (const RideEvent& event : events) {
            Watched& one = watched[event.rider.index];
            if (event.kind == RideEventKind::BIKES_TOUCH || event.kind == RideEventKind::HIT_WALL || event.kind == RideEventKind::HIT_OBJECT || event.kind == RideEventKind::HOP) {
                one.last_hit = time;
                one.was_touched = true;
                if (event.kind == RideEventKind::BIKES_TOUCH && event.other.index < RIDERS) {
                    watched[event.other.index].last_hit = time;
                }
            } else if (event.kind == RideEventKind::RIDER_THROWN_OFF || event.kind == RideEventKind::CRASH) {
                if (one.landed_jump >= 0 && time - one.landed < BAD_LANDING) {
                    jumps[static_cast<std::size_t>(one.landed_jump)].ends_badly = true;
                }
            }
        }
        for (auto [id, rider] : world.riders) {
            Watched& one = watched[id.index];
            const Bike& bike = rider.machine;
            const float dist = trackPosOf(world, rider).dist;
            const bool rides = !bike.tumbling && rider.info.finished == false && dist >= one.last - 5 && dist < one.last + 20;
            if (one.from >= 0 && !rides) {
                passes.push_back({track_number, rate, one.from, one.last});
                one.from = -1;
            } else if (one.from < 0 && rides && bike.body.speed > 10) {
                one.from = dist;
            }
            one.last = dist;
            const bool is_up = bike.state == BikeState::AIRBORNE && !bike.tumbling;
            if (is_up && !one.is_up) {
                one.jump = {track_number, rate, dist, 0, 0, false};
                one.ground = bike.body.pos.z;
                one.was_touched = time - one.last_hit < 0.5f;
            }
            if (is_up) {
                one.jump.seconds += dt;
                one.jump.height = std::max(one.jump.height, bike.body.pos.z - static_cast<float>(bike.obj[BikePoint::BODY].z) * GROUND_TO_METRES - bike.params.cg_height);
            } else if (one.is_up && one.jump.seconds >= 0.25f && !one.was_touched) {
                one.landed_jump = static_cast<int>(jumps.size());
                one.landed = time;
                jumps.push_back(one.jump);
                jumps.back().ends_badly = bike.tumbling;
            }
            one.is_up = is_up;
        }
    }
    for (const Watched& one : watched) {
        if (one.from >= 0) {
            passes.push_back({track_number, rate, one.from, one.last});
        }
    }
}

void hills(const Lab& lab, u32 seeds) {
    constexpr const char* TRACKS[] = {"base:track_bumps_n_jumps", "base:track_bayside", "base:track_downtown", "base:track_country_express", "base:track_coastal_tour", "base:track_terminal_ride", "base:track_carnage_2"};
    constexpr float NEAR = 40, OFTEN = 0.5f, SELDOM = 0.05f;
    struct Job {
        int track, rate;
        u32 seed;
        std::vector<Jump> jumps;
        std::vector<Pass> passes;
    };
    std::vector<Job> jobs;
    for (int track = 0; track < static_cast<int>(std::size(TRACKS)); track++) {
        for (int r = 0; r < RATE_COUNT; r++) {
            for (u32 seed = 1; seed <= seeds; seed++) {
                jobs.push_back({track, r, seed, {}, {}});
            }
        }
    }
    std::atomic<std::size_t> next = 0;
    {
        std::vector<std::jthread> threads;
        for (int i = 0; i < 5; i++) {
            threads.emplace_back([&] {
                for (std::size_t number = next++; number < jobs.size(); number = next++) {
                    Job& job = jobs[number];
                    ridesOverHills(lab, TRACKS[job.track], job.track, job.rate, job.seed, job.jumps, job.passes);
                }
            });
        }
    }
    std::vector<Jump> jumps;
    std::vector<Pass> passes;
    for (const Job& job : jobs) {
        jumps.insert(jumps.end(), job.jumps.begin(), job.jumps.end());
        passes.insert(passes.end(), job.passes.begin(), job.passes.end());
    }
    // A place: where jumps begin close together, whatever the rate.
    std::ranges::sort(jumps, {}, [](const Jump& jump) { return std::pair(jump.track, jump.dist); });
    struct Place {
        int track;
        float from, to;
        std::array<std::vector<Jump>, std::size(PACES)> jumps;
        std::array<int, std::size(PACES)> passes = {};
        float share(int rate) const {
            const auto at = static_cast<std::size_t>(rate);
            return passes[at] == 0 ? 0 : static_cast<float>(jumps[at].size()) / static_cast<float>(passes[at]);
        }
    };
    std::vector<Place> places;
    for (const Jump& jump : jumps) {
        if (places.empty() || places.back().track != jump.track || jump.dist - places.back().to > NEAR / 2 || jump.dist - places.back().from > 2 * NEAR) {
            places.push_back({jump.track, jump.dist, jump.dist, {}, {}});
        }
        places.back().to = jump.dist;
        places.back().jumps[static_cast<std::size_t>(jump.rate)].push_back(jump);
    }
    for (Place& place : places) {
        for (const Pass& pass : passes) {
            place.passes[static_cast<std::size_t>(pass.rate)] += pass.track == place.track && pass.from < place.from && pass.to > place.to ? 1 : 0;
        }
    }
    const int n64 = static_cast<int>(std::ranges::find_if(PACES, [](const Pace& pace) { return pace.rate == 25 && pace.handling == Handling::ORIGINAL; }) - PACES);
    printHead("hills of 7 tracks, 6 riders who follow the road, 150 s; a jump: 0.25 s or more, not after a hit");
    const auto print = [&](const char* name, const std::function<float(int)>& value) {
        std::printf("%-52s", name);
        for (int r = 0; r < RATE_COUNT; r++) {
            std::printf(" %-18.3f", value(r));
        }
        std::puts("");
    };
    const auto count_places = [&](int rate, const std::function<bool(const Place&)>& fits) {
        return static_cast<float>(std::ranges::count_if(places, [&](const Place& place) { return place.passes[static_cast<std::size_t>(rate)] >= 5 && place.passes[static_cast<std::size_t>(n64)] >= 5 && fits(place); }));
    };
    const auto of_rate = [&](int rate, const std::function<float(const Jump&)>& value) {
        float sum = 0, count = 0;
        for (const Jump& jump : jumps) {
            if (jump.rate == rate) {
                sum += value(jump);
                count++;
            }
        }
        return sum / std::max(count, 1.0f);
    };
    print("jumps in 100 km", [&](int r) {
        float metres = 0;
        for (const Pass& pass : passes) {
            metres += pass.rate == r ? pass.to - pass.from : 0;
        }
        return static_cast<float>(std::ranges::count(jumps, r, &Jump::rate)) / metres * 100000;
    });
    print("  seconds in the air", [&](int r) { return of_rate(r, [](const Jump& jump) { return jump.seconds; }); });
    print("  highest, m", [&](int r) { return of_rate(r, [](const Jump& jump) { return jump.height; }); });
    print("  part that ends in a crash", [&](int r) { return of_rate(r, [](const Jump& jump) { return jump.ends_badly ? 1.0f : 0.0f; }); });
    print("places where 25/s mostly flies", [&](int r) { return count_places(r, [&](const Place& place) { return place.share(n64) >= OFTEN; }); });
    print("  it mostly flies there too", [&](int r) { return count_places(r, [&](const Place& place) { return place.share(n64) >= OFTEN && place.share(r) >= OFTEN; }); });
    print("  it hardly ever does", [&](int r) { return count_places(r, [&](const Place& place) { return place.share(n64) >= OFTEN && place.share(r) <= SELDOM; }); });
    print("mostly flies where 25/s hardly ever does", [&](int r) { return count_places(r, [&](const Place& place) { return place.share(n64) <= SELDOM && place.share(r) >= OFTEN; }); });
    print("  part of its jumps at such places or any new one", [&](int r) {
        float there = 0, all = 0;
        for (const Place& place : places) {
            if (place.passes[static_cast<std::size_t>(n64)] >= 5) {
                const auto count = static_cast<float>(place.jumps[static_cast<std::size_t>(r)].size());
                all += count;
                there += place.share(n64) <= SELDOM ? count : 0;
            }
        }
        return there / std::max(all, 1.0f);
    });
    for (const Place& place : places) {
        if (place.passes[static_cast<std::size_t>(n64)] < 5 || place.share(n64) < OFTEN) {
            continue;
        }
        const auto mean = [&](int r, float Jump::* what) {
            const auto& all = place.jumps[static_cast<std::size_t>(r)];
            float sum = 0;
            for (const Jump& jump : all) {
                sum += jump.*what;
            }
            return all.empty() ? 0 : sum / static_cast<float>(all.size());
        };
        std::printf("  %-28s %5.0f m: part, s, m ", TRACKS[place.track] + 11, place.from);
        for (int r = 0; r < RATE_COUNT; r++) {
            std::printf(" %.2f %.2f %.2f    ", place.share(r), mean(r, &Jump::seconds), mean(r, &Jump::height));
        }
        std::puts("");
    }
}

// --- Wheelies ---

// Rides along real roads and then holds the button until he is thrown off, or for 10 seconds.
void wheelies(const Lab& lab) {
    struct Kind {
        const char* bike;
        RaceLevel level;
    };
    constexpr Kind KINDS[] = {{"base:bike_dumoto_500", RaceLevel::LEVEL_1}, {"base:bike_dumoto_750", RaceLevel::LEVEL_3}, {"base:bike_rattler_1100", RaceLevel::LEVEL_4},
                              {"base:bike_hammerhead", RaceLevel::INSANITY}};
    struct Try {
        int steps, wheelie_steps;
    };
    constexpr Try TRIES[] = {{25, 0}, {25, 40}, {25, 50}, {25, 60}, {25, 80}, {50, 0}, {60, 0}};
    constexpr int RIDES = 160;
    for (const Kind& kind : KINDS) {
        for (const Try& one : TRIES) {
            std::vector<float> held(RIDES, 1e6f);
            std::atomic<int> next = 0;
            std::vector<std::thread> threads;
            for (int thread = 0; thread < 10; thread++) {
                threads.emplace_back([&] {
                    for (int ride = next++; ride < RIDES; ride = next++) {
                        World world;
                        world.content = lab.content;
                        world.rules.steps_per_second = one.steps;
                        world.rules.wheelie_steps = one.wheelie_steps;
                        world.rules.level = kind.level;
                        world.random.seed = static_cast<u32>(ride + 1);
                        const NewRider rider = {"", *TextId::parse(kind.bike), RiderControl::PLAYER};
                        startRace(world, baseId(ride % 2 == 0 ? TRACK_MILK_RUN : TRACK_BUMPS_N_JUMPS), {&rider, 1});
                        std::vector<RideEvent> events;
                        const auto step = [&](bool holds) {
                            RiderInput input = roadInput(world, *world.riders.find({0, 1}), 0);
                            if (holds) {
                                input.throttle = 255;
                                input.buttons = {RideButton::WHEELIE};
                            }
                            events.clear();
                            stepRace(world, lab.assets.world, {&input, 1}, events);
                        };
                        const Bike& bike = world.riders.find({0, 1})->machine;
                        while (world.race.phase == RacePhase::COUNTDOWN) {
                            step(false);
                        }
                        const float wait = 5 + static_cast<float>(ride) * 0.13f;
                        for (float seconds = 0; seconds < wait || bike.state != BikeState::RIDING || bike.body.speed < 15; seconds += world.rules.stepSeconds()) {
                            step(false);
                            if (seconds > 60) {
                                break;
                            }
                        }
                        for (float seconds = 0; seconds < 10; seconds += world.rules.stepSeconds()) {
                            step(true);
                            if (std::ranges::count(events, RideEventKind::CRASH, &RideEvent::kind) > 0) {
                                held[static_cast<std::size_t>(ride)] = seconds;
                                break;
                            }
                        }
                    }
                });
            }
            for (std::thread& thread : threads) {
                thread.join();
            }
            std::ranges::sort(held);
            const auto within = [&](float seconds) { return static_cast<int>(100 * std::ranges::count_if(held, [&](float time) { return time <= seconds; }) / RIDES); };
            std::printf("%-26s %d steps, wheelies as with %2d: thrown off within 2 s %3d%%, 3 s %3d%%, 5 s %3d%%, 10 s %3d%%; half of them by %.1f s\n", kind.bike + 5, one.steps,
                        std::max(one.wheelie_steps, one.steps), within(2), within(3), within(5), within(10), held[RIDES / 2]);
        }
    }
}

// --- How long a step takes ---

void speed(const Lab& lab) {
    for (const int riders : {1, 14, 100, 1000}) {
        World world;
        world.content = lab.content;
        world.random.seed = 3;
        world.rules.steps_per_second = 60;
        std::vector<NewRider> all;
        for (int i = 0; i < riders; i++) {
            all.push_back({"", *TextId::parse(BIKES[static_cast<std::size_t>(i) % std::size(BIKES)])});
        }
        if (!startRace(world, baseId(TRACK_BAYSIDE), all)) {
            std::puts("no race");
            return;
        }
        std::vector<RiderInput> inputs(static_cast<std::size_t>(riders));
        std::vector<RideEvent> events;
        std::vector<double> times;
        double copying = 0;
        const int steps = riders >= 1000 ? 1200 : 2400;
        for (int step = 0; step < steps; step++) {
            for (auto [id, rider] : world.riders) {
                inputs[id.index] = roadInput(world, rider, static_cast<float>(id.index % 5) * 2 - 4);
            }
            events.clear();
            const auto start = std::chrono::steady_clock::now();
            stepRace(world, lab.assets.world, inputs, events);
            times.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
            if (step % 100 == 0) {
                const auto copy_start = std::chrono::steady_clock::now();
                const World copy = world;
                copying += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - copy_start).count();
            }
        }
        std::ranges::sort(times);
        double sum = 0;
        for (const double time : times) {
            sum += time;
        }
        std::printf("%5d riders: %8.1f us a step in the mean, %8.1f median, %8.1f in 99 of 100, %8.1f at most; %6.2f us a rider; a copy of the world %.1f us\n", riders,
                    sum / static_cast<double>(steps), times[times.size() / 2], times[times.size() * 99 / 100], times.back(), sum / static_cast<double>(steps) / riders,
                    copying / (steps / 100));
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::puts("ride_rates ROM lab|handling|hills|races|wheelies|speed [SEEDS]");
        return 1;
    }
    const std::string part = argv[2];
    const std::optional<Assets> assets = loadAssets(readWholeFile(argv[1]));
    if (!assets) {
        return 1;
    }
    const Content content = raceContent(*assets);
    Content flat_content = content;
    flat_content.ride_tuning.surfaces[Surface::NONE] = content.ride_tuning.surfaces[Surface::ROAD];
    Lab lab = {*assets, part == "lab" ? flat_content : content, assets->world};
    for (WorldCell& cell : lab.no_ground.cells) {
        cell = {};
    }
    const Lab flat_lab = {*assets, flat_content, lab.no_ground};
    if (part == "lab") {
        labSpeed(lab);
        labTurns(lab);
        labWheelies(lab);
        labThrows(lab);
    } else if (part == "handling") {
        labSteering(flat_lab);
        roadLines(lab);
    } else if (part == "hills") {
        hills(lab, 12);
    } else if (part == "races") {
        races(lab, argc > 3 ? std::atoi(argv[3]) : 3);
    } else if (part == "wheelies") {
        wheelies(lab);
    } else {
        speed(lab);
    }
    return 0;
}
