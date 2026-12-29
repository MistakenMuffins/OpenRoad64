// The game's characters as riders: bent into the pose in which our riders sit, and cut into the parts that they are moved by.
#pragma once

#include <optional>
#include <string>

#include "game_disc.hpp"
#include "scene.hpp"

enum class Seat : std::uint8_t { SPORT, CRUISER };

class CharacterReader {
public:
    explicit CharacterReader(GameDisc& disc);
    // `name`: of its file, such as "homer". Null if it doesn't have a person's skeleton.
    std::optional<std::string> read(const std::string& name, Seat seat) const;

private:
    GameDisc& m_disc;
    p3d::File m_common;  // the pictures that all of them share
};
