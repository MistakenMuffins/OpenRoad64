// The marks that sliding wheels leave on the ground. From RR_wheelsAnimate and RR_skidMarksAdd in the
// decomp's src/race/race_anim.c.
//
// The original only has 32 in all, so they soon vanish behind a bike. Here they stay. Mods can have more of them, see game/cues.hpp.
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <span>

#include "game/cues.hpp"
#include "rider_sight.hpp"
#include "shown_things.hpp"

struct SkidMark {
    Vec3f place;
    Quat rotation;
    bool is_rear = false;  // the marks of rear wheels are wider
    std::uint32_t step = 0;  // when the wheel was there: this step of SkidMarks
    float part = 0;          // and how far through it, 0 to 1
    float size = 1;
};

class SkidMarks {
public:
    static constexpr std::size_t MOST = 50'000;  // 36 km; then the oldest go

    // `cues`: whose wheels leave marks because a mod wants it.
    void step(std::span<const ShownRider> riders, std::span<const ShownVehicle> vehicles = {}, const Cues& cues = {});
    // Marks that mods put somewhere, once it is certain. As often as one likes: each comes once.
    void addPlaced(const Cues& cues, const Ground& ground);
    void takeBack();  // the last step, once
    const std::deque<SkidMark>& all() const { return m_marks; }        // of wheels
    const std::deque<SkidMark>& placed() const { return m_placed; }
    // Pictures come between two steps: a mark doesn't show before the wheel gets there.
    bool isThere(const SkidMark& mark, float part_of_step) const { return mark.step != m_step || mark.part <= part_of_step; }
    void clear();

private:
    struct Trail {
        bool goes_on = false;
        Vec3f last;  // its last mark
    };
    using Trails = std::array<Trail, 2>;  // rear, front
    void step(Trail& trail, const WheelTrack& before, const WheelTrack& wheel, bool is_rear);

    std::uint32_t m_step = 0;
    std::deque<SkidMark> m_marks;
    std::deque<SkidMark> m_placed;
    std::uint32_t m_last_cue = 0;  // the newest one that addPlaced() knows
    struct AllTrails {
        std::map<std::uint32_t, Trails> of_riders;                             // by RiderId::index
        std::map<std::uint32_t, std::array<Trail, CAR_WHEELS>> of_vehicles;  // by VehicleId::index
    };
    AllTrails m_trails;
    AllTrails m_trails_before;  // the last step
};
