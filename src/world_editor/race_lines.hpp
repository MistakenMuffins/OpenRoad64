// The way of a race through the world, for the World Editor to draw, and where its traffic, people and police come from.
// These three have no places of their own in the original: they come by chance, some distance ahead of the leading player.
#pragma once

#include <memory>
#include <vector>

#include "assets/assets.hpp"
#include "game/race/track_path.hpp"

struct RaceLines {
    struct Way {
        std::vector<Vec3f> places;  // about every EACH metres
        std::vector<bool> goes_on;  // from each place to the next one
    };
    // Across the road, from its left edge to its right one.
    struct Gate {
        Vec3f left, right;
    };
    static constexpr float EACH = 8;

    std::shared_ptr<const TrackPath> path;
    Way middle;
    Way with_race, against_race;     // the lanes of the traffic
    Way people_left, people_right;   // also on the middle line now and then
    std::vector<Vec3f> police;       // where one may wait, every now and then
    Gate start, finish;
};

// Without a path if the track's roads don't lead to its finish.
RaceLines raceLines(const Assets& assets, const Track& track);
