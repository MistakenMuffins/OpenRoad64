#include "game/riders/cpu_rider.hpp"

#include "game/core/numbers.hpp"
#include "game/race/grudges.hpp"
#include "game/race/rules.hpp"
#include "game/riders/cpu_drive.hpp"
#include "game/riders/lane.hpp"

namespace {

// Their own style, that of their profile, that of players, or a neutral one: whichever is there.
template <typename Style>
const Style& styleOf(const ContentList<Style>& styles, const TextId& own, const TextId& of_profile) {
    static const Style NEUTRAL;
    for (const TextId* const id : {&own, &of_profile}) {
        if (!id->empty()) {
            if (const Style* const style = styles.find(*id)) {
                return *style;
            }
        }
    }
    return NEUTRAL;
}

float lowerGrip(const Bike& bike) { return RR_minF(bike.wheel[WheelPlace::FRONT].grip_friction, bike.wheel[WheelPlace::REAR].grip_friction); }

// The radius of the tightest bend that they can take at the level's top speed.
float RR_cpuEasyRadius(const CpuRider& self) {
    const Bike& bike = self.rider.machine;
    const float gravity_scale = bike.gravity_scale * 0.95f + 0.05f;
    const float top_speed = self.ride.level().top_speed;
    return top_speed * top_speed / (lowerGrip(bike) * gravity_scale * self.ride.tuning().gravity);
}

void gripWith(const World& world, Bike& bike, float grip_bonus, float slide_bonus) {
    const RideTuning& tuning = world.content.ride_tuning;
    const Friction& tire = tuning.friction[tuning.levels[world.rules.level].tire];
    for (BikeWheel& wheel : bike.wheel) {
        wheel.grip_friction = (grip_bonus + 1.0f) * tire.grip * bike.values.grip;
        wheel.slide_friction = (slide_bonus + 1.0f) * tire.slide * bike.values.grip;
    }
}
void gripAsComputer(const World& world, Bike& bike, const DriveStyle& drive) {
    gripWith(world, bike, drive.grip_bonus, drive.slide_bonus);
    bike.grip = drive.corner_grip * lowerGrip(bike);
}

}  // namespace

const DriveStyle& driveStyleOf(const World& world, const Rider& rider) {
    return styleOf(world.content.riders.drive_styles, rider.character.drive, profileOf(world, rider).drive);
}

void chooseCruiseOffset(CpuRider& self) {
    self.cpu.cruise_offset = RR_cpuRandOffset(self);
    self.cpu.cruise_time = self.ride.world.race.clock + 15.0f + RR_randF(self.ride.randomOf(self.rider.machine.racer), 10.0f);
}

CpuRider::CpuRider(Ride& in_ride, Rider& who)
    : ride(in_ride), rider(who), cpu(who.cpu), drive(driveStyleOf(in_ride.world, who)), fight(fightStyleOf(in_ride.world, who)),
      pace(paceStyleOf(in_ride.world, who)) {}

const RiderProfile& profileOf(const World& world, const Rider& rider) {
    static const RiderProfile NEUTRAL;
    const ContentList<RiderProfile>& profiles = world.content.riders.profiles;
    const RiderProfile* profile = rider.character.profile.empty() ? nullptr : profiles.find(rider.character.profile);
    profile = profile != nullptr ? profile : profiles.find(PLAYER_PROFILE);
    return profile != nullptr ? *profile : NEUTRAL;
}

const FightStyle& fightStyleOf(const World& world, const Rider& rider) {
    return styleOf(world.content.riders.fight_styles, rider.character.fight, profileOf(world, rider).fight);
}

const PaceStyle& paceStyleOf(const World& world, const Rider& rider) {
    return styleOf(world.content.riders.pace_styles, rider.character.pace, profileOf(world, rider).pace);
}

void RR_cpuInit(CpuRider& self) {
    CpuState& cpu = self.cpu;
    const World& world = self.ride.world;
    cpu.number = 0;
    for (const auto [id, rider] : world.riders) {
        cpu.number += rider.cpu.is_ready && &rider != &self.rider ? 1 : 0;
    }
    cpu.next_obstacle = 0;
    RR_cpuReset(self);
    chooseCruiseOffset(self);
    cpu.easy_radius = RR_cpuEasyRadius(self) * 1.1f;
    const Rider* const first = firstPlayer(world);
    cpu.lead_player = first != nullptr ? first->machine.racer : RiderId();
    cpu.slip_time = 0;
    cpu.held_buttons = {};
    cpu.flip_buttons = {};
    self.rider.path.at_end = false;
    RR_racerSmoothReset(cpu);
    cpu.is_ready = true;
}

void RR_cpuReset(CpuRider& self) {
    CpuState& cpu = self.cpu;
    Bike& bike = self.rider.machine;
    cpu.steer_stiffness = self.drive.steer_stiffness;
    cpu.main_target = cpu.near_target = {};
    cpu.next_attack = AttackMove::NONE;
    cpu.decisions.clear();
    cpu.target_time = 0;
    cpu.win_taunt_time = -1;
    cpu.attack_time = self.ride.world.race.clock;
    forgetLately(self.rider.deeds);
    cpu.taunt_time = self.ride.world.race.clock + self.fight.taunt_delay * 0.3f;
    cpu.taunt_time += RR_randF(self.ride.randomOf(bike.racer), self.fight.taunt_delay);
    gripAsComputer(self.ride.world, bike, self.drive);
}

void takeOver(CpuRider& self) {
    CpuState& cpu = self.cpu;
    cpu = {};
    RR_cpuInit(self);
    // They are riding already, and not on their place on the grid.
    cpu.start_offset = self.rider.path.offset;
    cpu.smooth_speed = RR_racerForwardSpeed(self.rider);
    findRoadEdges(self);
}

void giveBack(Ride& ride, Rider& rider) {
    rider.cpu = {};
    // What a mod had the computer do isn't for a player: they would be put back looking the wrong way, for example.
    giveTask(ride.world, rider, RideTask::NONE);
    TaskState state;
    state.rounds_back = rider.orders.task_state.rounds_back;
    rider.orders.task_state = state;
    refreshGrip(ride.world, rider);
}

void refreshGrip(const World& world, Rider& rider) {
    if (rider.control == RiderControl::COMPUTER) {
        gripAsComputer(world, rider.machine, driveStyleOf(world, rider));
    } else {
        gripWith(world, rider.machine, 0, 0);
        rider.machine.grip = lowerGrip(rider.machine);
    }
}

void RR_cpuWaitControls(const World& world, const Rider& rider, RideControls& controls) {
    constexpr float NOBODY = -1000;
    RR_racerControlsAtStart(controls);
    if (profileOf(world, rider).level != RaceLevel::LEVEL_1) {
        return;
    }
    float player_rpm = NOBODY;
    for (const auto [id, other] : world.riders) {
        // In the original, too, it isn't always the one who revs highest: it compares with how fast the engine turns, but
        // takes how fast it should.
        if (other.control == RiderControl::PLAYER && player_rpm < other.machine.rpm) {
            player_rpm = other.machine.desired_rpm;
        }
    }
    if (NOBODY < player_rpm) {
        controls.throttle = RR_clampF(player_rpm, 1000.0f, rider.machine.params.max_rpm);
    }
}
