// Whoever sits in a free car: what its task and its orders make of the wheel and the pedals. The bikes' own are in riders/tasks.hpp.
#pragma once

#include "game/cars/car_state.hpp"
#include "game/physics/ride.hpp"

// Begins a task. The same task with the same aim again changes nothing, so a script may say it in each step.
void giveTask(const World& world, Vehicle& car, CarTask task, const Aim& aim = {}, float distance = 0);
// What it does in this step. Only for free cars without controls of their own.
CarControls driveCar(Ride& ride, Vehicle& car);
