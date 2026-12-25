// The buttons of the original's controller and ours. Includes the decomp's constants, so whoever needs it has the
// decomp's include folder in its CMakeLists line.
#pragma once

#include "game/world.hpp"
#include "original_constants.hpp"

#undef MAX_RACERS  // GameMemory has its own

inline constexpr struct {
    RideButton ours;
    u16 original;
} BUTTON_NAMES[] = {
    {RideButton::BRAKE, CONTROLLER_BUTTON_R},          {RideButton::BRAKE, CONTROLLER_BUTTON_B},
    {RideButton::WHEELIE, RACE_BUTTON_WHEELIE},        {RideButton::TAUNT, RACE_BUTTON_TAUNT},
    {RideButton::NEXT_WEAPON, RACE_BUTTON_NEXT_WEAPON}, {RideButton::PUNCH, RACE_BUTTON_PUNCH},
    {RideButton::BACKHAND, RACE_BUTTON_BACKHAND},      {RideButton::KICK, RACE_BUTTON_KICK},
};

inline RideButtons fromOriginal(u16 buttons) {
    RideButtons ours;
    for (const auto& button : BUTTON_NAMES) {
        if ((buttons & button.original) != 0) {
            ours.set(button.ours, true);
        }
    }
    return ours;
}

inline u16 toOriginal(RideButtons ours) {
    u16 buttons = 0;
    for (const auto& button : BUTTON_NAMES) {
        buttons |= ours.has(button.ours) ? button.original : 0;
    }
    return buttons;
}
