// The weapons that a rider carries, and what else lies on the road for him. From the decomp's src/physics/rider.c.
#pragma once

#include "assets/world_map.hpp"  // for PickupKind
#include "game/physics/ride.hpp"

// One more of a kind, and he has it in his hand. False if he carries as many as he can (WEAPON_MAX_CARRIED).
bool RR_riderAddWeapon(Rider& rider, Weapon weapon);
// He has one less. If it was the last of the one in his hand, he takes the next one he has, or his fists.
void removeWeapon(Rider& rider, Weapon weapon);
// By the button for it.
void selectNextWeapon(Ride& ride, Rider& rider);
// What he starts the race with: one of that kind, in his hand.
void giveFirstWeapon(const Ride& ride, Rider& rider);

// The Weapon in it, or NONE.
Weapon weaponOf(PickupKind kind);
// Takes it if he touches it in this step. False if not, or if he can't. Changes its height by a last digit, see there.
bool RR_riderTouchPickup(Ride& ride, Rider& rider, PickupPlace& pickup);
// False if he can't take it.
bool RR_riderTakePickup(Ride& ride, Rider& rider, PickupKind kind);
