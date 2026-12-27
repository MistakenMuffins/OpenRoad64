// A player for the original's races who does a bit of everything, and what is done to everybody in them. In both races at once:
// the original's and ours. Includes the decomp's constants, see original_buttons.hpp.
#pragma once

#include "../road_input.hpp"
#include "original_buttons.hpp"
#include "race.hpp"

// Full of ideas, but along the road most of the time. Looks at our race, which is the original's too.
class LivelyDriver {
public:
    LivelyDriver(u32 seed, bool is_brawler) : m_is_brawler(is_brawler) { m_random.seed = seed; }

    Controller drive(const World& world, int frame, int frames_per_second) {
        if (frame >= m_next_change) {
            const auto chance = [&](int percent) { return RR_randI(m_random, 100) < percent; };
            m_next_change = frame + frames_per_second * (1 + RR_randI(m_random, 4));
            m_offset = chance(70) ? RR_randF(m_random, 10) - 5 : RR_randF(m_random, 60) - 30;
            m_stunt = chance(15) ? Controller::A : chance(12) ? Controller::B : 0;
            m_stick_y = static_cast<s8>(chance(30) ? RR_randI(m_random, 160) - 80 : 0);
        }
        if (frame >= m_next_blow) {
            constexpr u16 BLOWS[] = {RACE_BUTTON_PUNCH, RACE_BUTTON_BACKHAND, RACE_BUTTON_KICK, RACE_BUTTON_PUNCH | RACE_BUTTON_BACKHAND, RACE_BUTTON_TAUNT, RACE_BUTTON_NEXT_WEAPON, 0};
            m_blow = m_blow != 0 ? u16(0) : BLOWS[RR_randI(m_random, 7)];
            m_next_blow = frame + 1 + RR_randI(m_random, frames_per_second / 2);
        }
        const Rider& self = *world.riders.find({0, 1});
        const Rider* const nearest = world.riders.find(self.body.nearest);
        const bool is_after_him = m_is_brawler && nearest != nullptr && self.body.nearest_distance < 40;
        RiderInput input = roadInput(world, self, is_after_him ? nearest->path.road_offset + (m_offset > 0 ? 0.8f : -0.8f) : m_offset);
        if (is_after_him && self.info.ahead != self.body.nearest && self.body.nearest_distance > 2) {
            input.throttle = 0;  // let him come
        }
        Controller controller;
        controller.stick_x = input.steer;
        controller.stick_y = m_stick_y;
        controller.buttons = static_cast<u16>(m_stunt | m_blow | (input.throttle != 0 ? Controller::Z : 0) | (input.buttons.has(RideButton::BRAKE) ? Controller::R : 0));
        return controller;
    }

private:
    bool m_is_brawler;
    Random m_random;
    int m_next_change = 0;
    float m_offset = 0;
    int m_next_blow = 0;
    u16 m_blow = 0;
    u16 m_stunt = 0;
    s8 m_stick_y = 0;
};

// The same push for a bike in both races.
inline void push(OriginalRace& race, World& world, Random& random, int riders) {
    const u32 number = static_cast<u32>(RR_randI(random, riders));
    Rider& rider = *world.riders.find({number, 1});
    Cpu& cpu = race.console().cpu;
    const u32 body = cpu.read32(race.memory().racerAddress(static_cast<int>(number)) + at::Racer::bike.offset) + at::Bike::body.offset;
    rider.machine.body.vel.z = 3 + RR_randF(random, 7);
    cpu.writeFloat(body + at::Body::vel.offset + 8, rider.machine.body.vel.z);
    float* const spin[] = {&rider.machine.body.ang_mom.x, &rider.machine.body.ang_mom.y, &rider.machine.body.ang_mom.z};
    for (u32 i = 0; i < 3; i++) {
        *spin[i] += RR_randF(random, 120) - 60;
        cpu.writeFloat(body + at::Body::ang_mom.offset + 4 * i, *spin[i]);
    }
}

// The same new weapon in the hand of everybody in both races.
inline void arm(OriginalRace& race, World& world, Random& random) {
    Cpu& cpu = race.console().cpu;
    for (auto [id, rider] : world.riders) {
        if (rider.body.attack.attacking) {
            continue;
        }
        const u32 racer = race.memory().racerAddress(static_cast<int>(id.index));
        const int weapon = 1 + RR_randI(random, WEAPON_COUNT - 1);
        const u8 count = weapon == static_cast<int>(Weapon::HANDS) ? 0 : 1;
        rider.body.attack.selected = static_cast<Weapon>(weapon);
        rider.machine.weapon_count.values[weapon] = count;
        cpu.write32(cpu.read32(racer + at::Racer::rider.offset) + at::Rider::weapon_selected.offset, static_cast<u32>(weapon));
        cpu.write16(cpu.read32(racer + at::Racer::bike.offset) + at::Bike::weapon_count.offset + 2 * static_cast<u32>(weapon), count);
    }
}
