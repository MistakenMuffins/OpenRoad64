// How keys, gamepad buttons and the N64's inputs are called on the screen, in the chosen language.
#pragma once

#include <string>

#include "settings/controls.hpp"

std::string inputLabel(int input);  // with what it does in a race
std::string keyLabel(SDL_Scancode key);
std::string padLabel(PadInput pad);
std::string shoulderLabel(bool right);  // short, as it is printed on the gamepad
