// What riders fight with. The numbers are the original's, so they come straight out of its tables.
#pragma once

#include <cstddef>
#include <cstdint>

enum class Weapon : std::uint8_t {
    NONE, HANDS, SPIKED_CLUB, LEAD_PIPE, BASEBALL_BAT, BATON, HAMMER, POOL_CUE, PIPE_WRENCH, BANANA, CATTLE_PROD, TAZER, MACE_SPRAY,
    NUNCHAKU, CHAIN
};
constexpr int WEAPON_COUNT = 15;
// Of each kind. It decides who can take a pickup, so it is the original's.
constexpr int WEAPON_MAX_CARRIED = 4;

// The ones that are swung: only they can jam a wheel or be waved about.
constexpr bool isSwung(Weapon weapon) { return weapon >= Weapon::SPIKED_CLUB && weapon <= Weapon::BANANA; }
// The ones that can be carried, lost and taken.
constexpr bool isCarried(Weapon weapon) { return weapon > Weapon::HANDS; }

// With _BACK for somebody on the side where the arm has to go across. A TAP is what becomes of a punch or kick whose
// button is let go at once.
enum class AttackMove : std::uint8_t {
    NONE, PUNCH_TAP, BACKHAND_TAP, PUNCH, BACKHAND, KICK_TAP, KICK, WEAPON, WEAPON_BACK, WHEEL_JAM, NUNCHAKU, NUNCHAKU_BACK, CHAIN,
    CHAIN_BACK, TAUNT_1, TAUNT_2, TAUNT_3, TAUNT_4, CATTLE_PROD, CATTLE_PROD_BACK, TAZER, TAZER_BACK, MACE_SPRAY, MACE_SPRAY_BACK
};
constexpr int ATTACK_MOVE_COUNT = 24;

constexpr bool isBetween(AttackMove move, AttackMove first, AttackMove last) { return move >= first && move <= last; }
constexpr bool isSpray(AttackMove move) { return isBetween(move, AttackMove::MACE_SPRAY, AttackMove::MACE_SPRAY_BACK); }
constexpr bool isZap(AttackMove move) { return isBetween(move, AttackMove::CATTLE_PROD, AttackMove::TAZER_BACK); }
constexpr bool isTaunt(AttackMove move) { return isBetween(move, AttackMove::TAUNT_1, AttackMove::TAUNT_4); }

// Makes blows harder, for a while.
enum class PowerUp : std::uint8_t { NONE, DOUBLE_DAMAGE, QUAD_DAMAGE };
constexpr int POWER_UP_COUNT = 3;
