#include "game/physics/handling.hpp"

namespace {

constexpr double QUICK_STEPS = 60;

// 1 - (1 - part)^steps, for part below 0.5. Only from plain sums, so that it is the same on every PC: pow() isn't.
float partInSteps(float part, double steps) {
    double log_left = 0;  // of what is left after one step
    double power = 1;
    for (int i = 1; i <= 60; i++) {
        power *= part;
        log_left -= power / i;
    }
    double left = 1;
    double term = 1;
    for (int i = 1; i <= 40; i++) {
        term *= log_left * steps / i;
        left += term;
    }
    return static_cast<float>(1 - left);
}

}  // namespace

HandlingRates handlingRates(const RaceRules& rules) {
    HandlingRates rates;
    if (rules.handling == Handling::QUICK && rules.steps_per_second < QUICK_STEPS) {
        const double steps = QUICK_STEPS / rules.steps_per_second;
        for (float HandlingRates::* const rate : {&HandlingRates::throttle, &HandlingRates::steer, &HandlingRates::heading, &HandlingRates::heading_level}) {
            rates.*rate = partInSteps(rates.*rate, steps);
        }
    }
    if (rules.wheelie_steps > rules.steps_per_second) {
        rates.wheelie_tip = static_cast<float>(rules.wheelie_steps) / static_cast<float>(rules.steps_per_second);
        rates.wheelie_kick = static_cast<float>(rules.steps_per_second) / static_cast<float>(rules.wheelie_steps);
    }
    return rates;
}
