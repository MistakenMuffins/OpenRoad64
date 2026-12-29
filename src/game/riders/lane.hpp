// Where on the road the computer's riders want to be. From the decomp's src/ai/lane.c. All offsets are to the right of
// the riders' line.
#pragma once

#include <array>
#include <cstddef>

#include "game/riders/cpu_rider.hpp"

// How far a is ahead of b along the track.
float RR_racerGap(const World& world, const Rider& a, const Rider& b);

// Every step: sets CpuState::wanted_offset and how hard they steer there.
void RR_cpuPickOffset(CpuRider& self);
// Anywhere between the road's edges.
float RR_cpuRandOffset(CpuRider& self);
// CpuState::left_edge to right_shoulder, where they are now.
void findRoadEdges(CpuRider& self);
// Where the middle of the road is, for whoever wants to keep to a place beside it. The riders' line cuts the bends and they need
// some time to get to another offset, so it is the middle where they will be a little later.
float middleOfRoad(CpuRider& self);

// Which way a bend goes, from its radius: 1 right, -1 left, 0 nearly straight.
float RR_bendSide(float radius);

// --- Finding a way through, for the tests ---

// The free parts of the road, each from x on the left to y on the right.
struct GapList {
    // Two shoulders and ten things on the road: each makes two parts of one at most. The original had room for 11. The rest is for the
    // free cars, of which there can be any number.
    static constexpr std::size_t MOST = 40;
    std::array<Vec2f, MOST> gaps;
    std::size_t count = 0;

    void add(const Vec2f& gap) {
        if (count < MOST) {
            gaps[count++] = gap;
        }
    }
    auto begin() const { return gaps.begin(); }
    auto end() const { return gaps.begin() + static_cast<std::ptrdiff_t>(count); }
};

// Takes the strip out of all gaps.
void RR_gapListCut(GapList& list, const Vec2f& strip);
// The offset to ride at. `offset` is where they are, `wanted` where they would like to be; `clear_gaps` leave more room.
// `last_strip` is what the last thing in the way takes up: it only counts if there is no gap at all.
float RR_cpuPickGap(CpuRider& self, float offset, float wanted, const GapList& gaps, const GapList& clear_gaps, const Vec2f& last_strip);
// `may_leave_road`: `wanted` can also be beside its edges.
float RR_cpuAvoidTraffic(CpuRider& self, float offset, float wanted, bool may_leave_road = false);
