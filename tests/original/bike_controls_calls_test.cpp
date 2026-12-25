// From the controller to the bike: ours against the original's bike.c.
#include "attack_variations.hpp"
#include "bike_variations.hpp"
#include "game/physics/bike_controls.hpp"
#include "original_buttons.hpp"

namespace {

constexpr u16 COMPARED = RACE_BUTTON_WHEELIE | RACE_BUTTON_TAUNT | CONTROLLER_BUTTONS_C;

u16 anyButtons(Random& random) { return static_cast<u16>(RR_randNext(random) >> 16) & static_cast<u16>(RR_randNext(random) >> 16); }

// (racer, *changed, *held, *throttle, *turn, *steer)
RideControls controlsOf(Call& call) {
    Cpu& cpu = call.memory().console().cpu;
    return {fromOriginal(cpu.read16(call.raw(2))), fromOriginal(cpu.read16(call.raw(1))), call.number(3), call.number(4), call.vec3(5)};
}

void compareControls(Call& call, const RideControls& controls, u16 held_mask) {
    call.leaves(1, toOriginal(controls.changed), COMPARED);
    call.leaves(2, toOriginal(controls.held), held_mask);
    call.number(3) = controls.throttle;
    call.number(4) = controls.turn;
    call.vec3(5) = controls.steer;
}

void varyControls(Call& call, Random& random) {
    Cpu& cpu = call.memory().console().cpu;
    cpu.write16(call.raw(1), anyButtons(random));
    cpu.write16(call.raw(2), anyButtons(random));
    vary(random, call.number(3), 4000);
    vary(random, call.number(4), 1);
    vary(random, call.vec3(5), 1);
}

CallCheck filter(const char* name, std::function<void(Call&, RideControls&)> function) {
    return {.function = name,
            .ours = [function](Call& call) {
                RideControls controls = controlsOf(call);
                function(call, controls);
                compareControls(call, controls, COMPARED | CONTROLLER_BUTTON_R);
            },
            .variations = 20,
            .vary = varyControls};
}

// The only human player has the first controller.
void playerControls(Call& call) {
    Cpu& cpu = call.memory().console().cpu;
    const u16 held = cpu.read16(call.memory().global("g_controller_buttons"));
    const u16 changed = cpu.read16(call.memory().global("g_controller_changed"));
    ::Rider& rider = call.racer(0);
    rider.buttons_before = fromOriginal(held ^ changed);
    RiderInput input;
    input.steer = static_cast<s8>(cpu.read8(call.memory().global("g_stick_x")));
    input.pitch = static_cast<s8>(cpu.read8(call.memory().global("g_stick_y")));
    input.throttle = (held & RACE_BUTTON_THROTTLE) != 0 ? 255 : 0;
    input.buttons = fromOriginal(held);
    compareControls(call, RR_racerPlayerControls(rider, input), COMPARED);
}

void varyPlayer(Call& call, Random& random) {
    GameMemory& memory = call.memory();
    Cpu& cpu = memory.console().cpu;
    const auto any_stick = [&] { return static_cast<u8>(RR_randI(random, chance(random, 50) ? 256 : 14) - (chance(random, 50) ? 7 : 0)); };
    cpu.write8(memory.global("g_stick_x"), any_stick());
    cpu.write8(memory.global("g_stick_y"), any_stick());
    cpu.write16(memory.global("g_controller_buttons"), anyButtons(random));
    cpu.write16(memory.global("g_controller_changed"), anyButtons(random));
    Bike& bike = call.racer(0).machine;
    bike.tumbling = chance(random, 15);
    bike.state = static_cast<BikeState>(RR_randI(random, 14));
    vary(random, bike.safe_center, 0.5f);
    vary(random, bike.max_turn_angle, 0.1f);
}

// (racer, changed, held, throttle, turn, *steer)
void applyBikeControls(Call& call) {
    const u16 held = static_cast<u16>(call.raw(2));
    RR_bikeApplyControls(call.ride(), call.racer(0), {fromOriginal(held), fromOriginal(static_cast<u16>(call.raw(1))), call.real(3), call.real(4), call.vec3(5)});
}

void varyApplied(Call& call, Random& random) {
    ::Rider& rider = call.racer(0);
    varyRiding(random, rider.machine);
    varyPlace(random, rider.machine);
    vary(random, call.vec3(5), 0.5f);
    rider.body.blind_time = chance(random, 20) ? 1.0f : 0.0f;
    rider.body.stun_time = chance(random, 20) ? 1.0f : 0.0f;
    varyAttack(call, random, rider);
    call.world().rules.level = static_cast<RaceLevel>(RR_randI(random, 8));
}

// --- The filters that no recorded race needs, called by hand ---

struct HandCall {
    const char* function;
    void (*ours)(::Rider& rider, RideControls& controls, bool has_leader_passed);
};

bool testByHand() {
    constexpr HandCall CALLS[] = {
        {"RR_racerNoControls", [](::Rider&, RideControls& controls, bool) { RR_racerNoControls(controls); }},
        {"RR_racerControlsRollOut", [](::Rider&, RideControls& controls, bool) { RR_racerControlsRollOut(controls); }},
        {"RR_racerControlsWaitForLeader", RR_racerControlsWaitForLeader},
    };
    constexpr int TIMES = 5000;
    constexpr u32 CHANGED = Console::SCRATCH, HELD = CHANGED + 4, THROTTLE = CHANGED + 8, TURN = CHANGED + 12, STEER = CHANGED + 16;
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        return true;
    }
    OriginalRace race(*game, {.name = "by hand"});
    race.start();
    Cpu& cpu = race.console().cpu;
    const u32 racer = race.memory().racerAddress(0);
    const u32 bike = cpu.read32(racer + at::Racer::bike.offset);
    constexpr u32 ORDER = 1;  // second, so that somebody else leads
    cpu.write32(cpu.read32(racer + at::Racer::info.offset) + at::RacerInfo::order.offset, ORDER);
    const u32 places = race.memory().global("g_race_order");
    Random random{.seed = 5};
    bool is_right = true;
    for (const HandCall& call : CALLS) {
        int differences = 0;
        int passed = 0;
        for (int i = 0; i < TIMES; i++) {
            const u16 changed = anyButtons(random);
            const u16 held = anyButtons(random);
            const float numbers[] = {between(random, 0, 9000), between(random, -1, 1), between(random, -0.3f, 0.3f), between(random, -1, 1), between(random, -1, 1)};
            cpu.write16(CHANGED, changed);
            cpu.write16(HELD, held);
            for (u32 j = 0; j < 5; j++) {
                cpu.writeFloat(THROTTLE + 4 * j, numbers[j]);
            }
            const float leader = between(random, 0, 100);
            const float own = chance(random, 20) ? leader : between(random, 0, 100);
            cpu.writeFloat(places + at::TrackPos::dist.offset, leader);
            cpu.writeFloat(places + ORDER * at::TrackPos::SIZE + at::TrackPos::dist.offset, own);
            const bool has_passed = cpu.readFloat(places + at::TrackPos::dist.offset) > own;
            passed += has_passed;
            cpu.write32(racer + at::Racer::filter_controls.offset, 1);
            cpu.write16(bike + at::Bike::engine_off.offset, 1);
            race.console().callInt(call.function, racer, CHANGED, HELD, THROTTLE, TURN, STEER);

            ::Rider rider;
            rider.controls_filter = ControlsFilter::WAIT_FOR_LEADER;
            rider.machine.engine_off = true;
            RideControls ours{fromOriginal(held), fromOriginal(changed), numbers[0], numbers[1], {numbers[2], numbers[3], numbers[4]}};
            call.ours(rider, ours, has_passed);
            const bool is_same = toOriginal(ours.changed) == cpu.read16(CHANGED) && (toOriginal(ours.held) & ~CONTROLLER_BUTTON_B) == cpu.read16(HELD) &&
                                 ours.throttle == cpu.readFloat(THROTTLE) && ours.turn == cpu.readFloat(TURN) && ours.steer.x == cpu.readFloat(STEER) &&
                                 ours.steer.y == cpu.readFloat(STEER + 4) && ours.steer.z == cpu.readFloat(STEER + 8) &&
                                 rider.machine.engine_off == (cpu.read16(bike + at::Bike::engine_off.offset) != 0) &&
                                 (rider.controls_filter == ControlsFilter::NONE) == (cpu.read32(racer + at::Racer::filter_controls.offset) == 0);
            differences += !is_same;
        }
        std::printf("%-32s %8d calls by hand: %d differences (the leader had passed in %d)\n", call.function, TIMES, differences, passed);
        is_right = is_right && differences == 0 && passed > 0 && passed < TIMES;
    }
    return is_right;
}

}  // namespace

int main() {
    const bool are_filters_right = testByHand();
    // Varied without RR_bikeApplyControls around it.
    const int parts = runCallTest("bike_controls_calls_test, parts", {
        {.function = "RR_bikeAutoShift",
         .ours = [](Call& call) { RR_bikeAutoShift(call.bike(0)); },
         .variations = 5,
         .vary = [](Call& call, Random& random) {
             Bike& bike = call.bike(0);
             varyRiding(random, bike);
             bike.rpm = between(random, 0, bike.params.max_rpm * 1.1f);
         }},
    });
    const int whole = runCallTest("bike_controls_calls_test", {
        {.function = "RR_racerPlayerControls", .ours = playerControls, .variations = 40, .vary = varyPlayer},
        filter("RR_racerControlsAtStart", [](Call&, RideControls& controls) { RR_racerControlsAtStart(controls); }),
        filter("RR_racerControlsRelease", [](Call& call, RideControls& controls) { RR_racerControlsRelease(call.racer(0), controls); }),
        {.function = "RR_bikeApplyControls", .ours = applyBikeControls, .variations = 5, .vary = varyApplied},
    });
    return are_filters_right && parts == 0 && whole == 0 ? 0 : 1;
}
