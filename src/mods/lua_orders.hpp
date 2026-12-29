// What the computer's riders decide, and what a mod makes of it, in Lua: docs/modding.md. See game/riders/orders.hpp.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "game/ride_buttons.hpp"
#include "mods/lua_api.hpp"

std::span<const RiderFunction> orderRiderFunctions();
std::span<const GameFunction> orderFunctions();

// Of a RiderInput: { steer = 0.5, pitch = 0, throttle = 1, buttons = { RideButton.BRAKE } }.
sol::table controlsForLua(sol::state_view lua, std::int8_t steer, std::int8_t pitch, std::uint8_t throttle, RideButtons buttons);
