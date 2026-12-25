// The search for the ground, which also proves the triangles of our world map.
#include "calls.hpp"
#include "game/physics/ground.hpp"

namespace {

// Somewhere near, from any height.
void movePoint(Call& call, Random& random) {
    GroundPoint& point = call.point(0);
    const float distance = RR_randI(random, 4) == 0 ? 2000.0f : 60.0f;
    vary(random, point.x, 0);
    vary(random, point.y, 0);
    point.x += RR_randF(random, 2 * distance) - distance;
    point.y += RR_randF(random, 2 * distance) - distance;
    point.z += RR_randF(random, 200) - 100;
}

}  // namespace

int main() {
    return runCallTest("ground_calls_test", {
        {.function = "RR_objInit", .ours = [](Call& call) { RR_objInit(call.point(0)); }},
        {.function = "RR_objReset", .ours = [](Call& call) { RR_objReset(call.point(0)); }},
        {.function = "RR_objCopy", .ours = [](Call& call) { RR_objCopy(call.point(0), call.point(1)); }},
        {.function = "RR_objUpdateGround",
         .ours = [](Call& call) { call.result(RR_objUpdateGround(call.ride().ground, call.point(0))); },
         .variations = 3,
         .vary = movePoint},
        {.function = "RR_objUpdateGroundReset",
         .ours = [](Call& call) { call.result(RR_objUpdateGroundReset(call.ride().ground, call.point(0), call.integer(1) != 0)); },
         .variations = 1,
         .vary = movePoint},
    });
}
