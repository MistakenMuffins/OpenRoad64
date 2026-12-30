// What the menus call the weapons.
#pragma once

#include <array>

#include "game/physics/weapon.hpp"

struct NamedWeapon {
    Weapon weapon;
    const char* name_key;
};
// All that can be carried.
inline constexpr std::array<NamedWeapon, 13> NAMED_WEAPONS = {{
    {Weapon::SPIKED_CLUB, "race.weapon.spiked_club"}, {Weapon::LEAD_PIPE, "race.weapon.lead_pipe"}, {Weapon::BASEBALL_BAT, "race.weapon.baseball_bat"},
    {Weapon::BATON, "race.weapon.baton"}, {Weapon::HAMMER, "race.weapon.hammer"}, {Weapon::POOL_CUE, "race.weapon.pool_cue"},
    {Weapon::PIPE_WRENCH, "race.weapon.pipe_wrench"}, {Weapon::BANANA, "race.weapon.banana"}, {Weapon::CATTLE_PROD, "race.weapon.cattle_prod"},
    {Weapon::TAZER, "race.weapon.tazer"}, {Weapon::MACE_SPRAY, "race.weapon.mace_spray"}, {Weapon::NUNCHAKU, "race.weapon.nunchaku"},
    {Weapon::CHAIN, "race.weapon.chain"},
}};
