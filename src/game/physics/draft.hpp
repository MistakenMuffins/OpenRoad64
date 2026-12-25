// Two riders near each other, whether they touch or not. From the decomp's src/ai/draft.c; what keeps the
// field together (RR_racerRubberBand) isn't here.
//
// `way` is the direction from b to a, `distance` how far apart their bikes are.
#pragma once

#include "game/world.hpp"

// Slipstream: the one in front, of all people, has up to 10 % less drag.
void RR_racersDraft(Rider& a, Rider& b, const Vec3f& way, float distance);
// Pushes the one who is further back in the race away from the other, so that they don't bunch up.
void RR_racersRepel(Rider& a, Rider& b, const Vec3f& way, float distance);
// The same between two players, stronger.
void RR_playersRepel(Rider& a, Rider& b, const Vec3f& way, float distance);
