// One of the game's levels: everything that stands there becomes the ground of a map, and what one crashes into a second,
// unseen one.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "game_disc.hpp"
#include "importers/glb_writer.hpp"
#include "importers/pictures.hpp"
#include "pure3d.hpp"

class Level {
public:
    // `number` from 1.
    Level(GameDisc& disc, int number);

    const std::vector<p3d::File>& files() const { return m_files; }

    GlbWriter seenGround() const;
    // Its materials have the names of what they are: "road", "wall". Its colours are the light on whoever rides there: like that of
    // the `seen` ground, but less dark, as the game has lamps of its own for people and cars.
    GlbWriter solidGround(const GlbWriter& seen) const;
    // From above, with the roads lighter. `ways` in metres of the game, as places from which the lines go to the next.
    Picture overview(const std::vector<std::vector<Vec3f>>& ways) const;

private:
    std::vector<p3d::File> m_files;
};
