// How long one step of the physics is. The original measures its frames and works these out for each;
// we make them all as long as RaceRules says. The physics gets them as a parameter, so that a test can
// give it the original's.
#pragma once

struct StepLength {
    float seconds = 0;
    float seconds_sq = 0;
    float rate = 0;  // steps per second
};

// The same sums as in the original's RR_frameDtSmooth.
constexpr StepLength makeStepLength(float seconds) { return {seconds, seconds * seconds, 1 / seconds}; }
