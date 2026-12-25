// Bodies and bikes against each other, walls, boxes and posts: ours against the original's collide.c.
#include "collision_setups.hpp"
#include "game/physics/collide.hpp"

namespace {

Wall sheetAt(Call& call) { return {.kind = WallKind::SHEET, .a = call.vec3(1), .b = call.vec3(2), .c = {}, .height = call.real(3)}; }
Wall boxAt(Call& call) {
    return {.kind = WallKind::BOX, .a = call.vec3(1), .b = call.vec3(2), .c = {}, .height = call.real(3), .thickness = call.real(4)};
}
Wall triangleAt(Call& call) { return {.kind = WallKind::TRIANGLE, .a = call.vec3(1), .b = call.vec3(2), .c = call.vec3(3)}; }
Post postAt(Call& call) { return {.place = call.vec3(1), .radius = call.real(2), .height = call.real(3), .hardness = call.real(4)}; }

// Where the original's Hit has its members.
constexpr u32 HIT_PLACE = 0x10;
constexpr u32 HIT_NORMAL = 0x1C;

Hit hitAt(Call& call, int argument) {
    const u32 address = call.raw(argument);
    Cpu& cpu = call.memory().console().cpu;
    Hit hit;
    hit.time = cpu.readFloat(address);
    hit.depth = cpu.readFloat(address + 4);
    hit.place = call.vec3At(address + HIT_PLACE, argument);
    hit.normal = call.vec3At(address + HIT_NORMAL, argument);
    return hit;
}

float anyPart(Random& random) { return RR_randF(random, 1.6f) - 0.3f; }

// A place on the wall between the first two corners, or beside it.
Vec3f placeOnWall(Call& call, Random& random, float height) {
    Vec3f place = RR_vec3Lerp(call.vec3(1), call.vec3(2), RR_randI(random, 3) == 0 ? static_cast<float>(RR_randI(random, 2)) : anyPart(random));
    place.z += RR_randF(random, 1.4f) * (height > 3 ? 3 : height);
    return place;
}

void bodyToWall(Call& call, Random& random) { throwBody(random, call.body(0), placeOnWall(call, random, call.real(3)), 1.5f); }
void bikeToWall(Call& call, Random& random) { throwBike(random, call.bike(0), placeOnWall(call, random, call.real(3)), 1.5f); }
void bodyToTriangle(Call& call, Random& random) {
    throwBody(random, call.body(0), RR_vec3Lerp(placeOnWall(call, random, 0), call.vec3(3), anyPart(random)), 1.2f);
}
void bodyToPost(Call& call, Random& random) {
    Vec3f place = call.vec3(1);
    place.z += RR_randF(random, call.real(3) * 1.3f > 4 ? 4 : call.real(3) * 1.3f);
    throwBody(random, call.body(0), place, 1.5f);
}
void bikeToPost(Call& call, Random& random) {
    Vec3f place = call.vec3(1);
    place.z += RR_randF(random, call.real(3) * 1.3f > 4 ? 4 : call.real(3) * 1.3f);
    throwBike(random, call.bike(0), place, 1.5f);
}
void bodyToBody(Call& call, Random& random) { throwBody(random, call.body(0), call.body(1).pos, 1); }
void bikeToBody(Call& call, Random& random) { throwBike(random, call.bike(0), call.body(1).pos, 1); }

// The sphere of a sweep is put near the wall's first two corners, which are the arguments 3 and 4.
void sphereToWall(Call& call, Random& random) {
    const Vec3f place = RR_vec3Lerp(call.vec3(3), call.vec3(4), RR_randI(random, 2) == 0 ? static_cast<float>(RR_randI(random, 2)) : anyPart(random));
    const auto near_it = [&](float most) {
        return Vec3f{place.x + RR_randF(random, 2 * most) - most, place.y + RR_randF(random, 2 * most) - most, place.z + RR_randF(random, 2) - 0.5f};
    };
    call.vec3(0) = near_it(1.5f);
    call.vec3(1) = near_it(1.5f);
}
void sphereToSphere(Call& call, Random& random) {
    vary(random, call.vec3(0), 1);
    vary(random, call.vec3(1), 1);
    vary(random, call.vec3(3), 1);
}

void triangleSweep(Call& call) {
    const Sweep sweep = RR_sphereTriSweepTime(call.ride(), call.vec3(0), call.vec3(1), call.real(2), {.a = call.vec3(3), .b = call.vec3(4), .c = call.vec3(5)});
    call.number(6) = sweep.depth;
    call.result(sweep.time);
}
void boxSweep(Call& call) {
    const BoxSweep sweep = RR_sphereBoxSweepTime(call.ride(), call.vec3(0), call.vec3(1), call.real(2), {.a = call.vec3(3), .b = call.vec3(4), .c = {}, .thickness = call.real(5)});
    call.vec3(6) = sweep.normal;
    call.number(7) = sweep.depth;
    call.result(sweep.time);
}

}  // namespace

// Variations are only tried for the outermost function, so those that call each other take turns.
int main() {
    int result = runCallTest("collide_calls_test: when they touch", {
        {.function = "RR_bodySpheresUpdate", .ours = [](Call& call) { RR_bodySpheresUpdate(call.body(0)); }, .only_every = 97},
        {.function = "RR_vec3Reject", .ours = [](Call& call) { call.vec3(2) = RR_vec3Reject(call.vec3(0), call.vec3(1)); }, .only_every = 97},
        {.function = "RR_bikeCanHopOver", .ours = [](Call& call) { call.result(RR_bikeCanHopOver(call.bike(0))); }, .variations = 4,
         .vary = [](Call& call, Random& random) { throwBike(random, call.bike(0), call.bike(0).body.pos, 1); }},
        {.function = "RR_sphereSweepTime",
         .ours = [](Call& call) { call.result(RR_sphereSweepTime(call.vec3(0), call.vec3(1), call.real(2), call.vec3(3), call.vec3(4), call.real(5))); },
         .variations = 3,
         .vary = sphereToSphere,
         .only_every = 97},
        {.function = "RR_circlePointSweepTime",
         .ours = [](Call& call) { call.result(RR_circlePointSweepTime(call.vec2(0), call.vec2(1), call.real(2), call.vec2(3), call.real(4))); },
         .variations = 4,
         .vary = [](Call& call, Random& random) {
             // The first two are the beginnings of a body's Vec3f.
             call.vec3(0).x = call.vec2(3).x + RR_randF(random, 4) - 2;
             call.vec3(0).y = call.vec2(3).y + RR_randF(random, 4) - 2;
             vary(random, call.vec3(1).x, 1);
             vary(random, call.vec3(1).y, 1);
         }},
        {.function = "RR_sphereWallSweepTime",
         .ours = [](Call& call) {
             const Sweep sweep = RR_sphereWallSweepTime(call.vec3(0), call.vec3(1), call.real(2), {.a = call.vec3(3), .b = call.vec3(4), .c = {}});
             call.number(5) = sweep.depth;
             call.result(sweep.time);
         },
         .variations = 3,
         .vary = sphereToWall,
         .only_every = 97},
        {.function = "RR_sphereTriSweepTime",
         .ours = triangleSweep,
         .variations = 20,
         .vary = sphereToWall,
         .only_every = 97},
        {.function = "RR_sphereBoxSweepTime",
         .ours = boxSweep,
         .variations = 6,
         .vary = sphereToWall,
         .only_every = 97},
        {.function = "RR_bodyNearBody", .ours = [](Call& call) { call.result(RR_bodyNearBody(call.body(0), call.body(1), call.real(2))); }, .only_every = 97},
        {.function = "RR_bikeNearBike", .ours = [](Call& call) { call.result(RR_bikeNearBike(call.body(0), call.body(1), call.vec3(2), call.real(3))); }, .only_every = 97},
        {.function = "RR_bikeNearRider", .ours = [](Call& call) { call.result(RR_bikeNearRider(call.body(0), call.body(1), call.vec3(2), call.real(3))); }, .only_every = 97},
        {.function = "RR_bodyPairImpulse",
         .ours = [](Call& call) { call.result(RR_bodyPairImpulse(call.body(0), call.body(1), hitAt(call, 2))); },
         .variations = 4,
         .vary = [](Call& call, Random& random) {
             vary(random, call.body(0).vel_next, 20);
             vary(random, call.body(1).ang_vel_next, 5);
         }},
        {.function = "RR_bodyImpulse",
         .ours = [](Call& call) { call.result(RR_bodyImpulse(call.body(0), hitAt(call, 1), call.real(2))); },
         .variations = 4,
         .vary = [](Call& call, Random& random) {
             vary(random, call.body(0).vel_next, 20);
             vary(random, call.body(0).ang_vel_next, 5);
         }},
    });
    result |= runCallTest("collide_calls_test: touches", {
        {.function = "RR_bodyFindHit",
         .ours = [](Call& call) {
             Hit hit = hitAt(call, 2);
             const bool is_found = RR_bodyFindHit(call.body(0), call.body(1), hit);
             call.vec3At(call.raw(2) + HIT_PLACE, 2) = hit.place;
             call.vec3At(call.raw(2) + HIT_NORMAL, 2) = hit.normal;
             call.result(is_found);
         },
         .variations = 20,
         .vary = bodyToBody},
        {.function = "RR_bodyHitBody", .ours = [](Call& call) { call.result(RR_bodyHitBody(call.body(0), call.body(1)).impulse); }, .variations = 20, .vary = bodyToBody, .only_every = 31},
        {.function = "RR_bodyHitPost", .ours = [](Call& call) { call.result(RR_bodyHitPost(call.body(0), postAt(call)).impulse); }, .variations = 10, .vary = bodyToPost, .only_every = 97},
        {.function = "RR_bodyHitWall", .ours = [](Call& call) { call.result(RR_bodyHitWall(call.body(0), sheetAt(call)).impulse); }, .variations = 3, .vary = bodyToWall, .only_every = 97},
        {.function = "RR_bodyHitTri", .ours = [](Call& call) { call.result(RR_bodyHitTri(call.ride(), call.body(0), triangleAt(call)).impulse); }, .variations = 20, .vary = bodyToTriangle, .only_every = 97},
        {.function = "RR_bodyHitBox", .ours = [](Call& call) { call.result(RR_bodyHitBox(call.ride(), call.body(0), boxAt(call)).impulse); }, .variations = 20, .vary = bodyToWall, .only_every = 97},
        {.function = "RR_bikeHitBody", .ours = [](Call& call) { call.result(RR_bikeHitBody(call.bike(0), call.body(1)).impulse); }, .variations = 30, .vary = bikeToBody, .only_every = 31},
        {.function = "RR_bikeHitPost", .ours = [](Call& call) { call.result(RR_bikeHitPost(call.bike(0), postAt(call)).impulse); }, .variations = 10, .vary = bikeToPost, .only_every = 97},
        {.function = "RR_bikeHitWall", .ours = [](Call& call) { call.result(RR_bikeHitWall(call.bike(0), sheetAt(call)).impulse); }, .variations = 3, .vary = bikeToWall, .only_every = 97},
        {.function = "RR_bikeHitWallBox", .ours = [](Call& call) { call.result(RR_bikeHitWallBox(call.ride(), call.bike(0), boxAt(call)).impulse); }, .variations = 20, .vary = bikeToWall, .only_every = 31},
        {.function = "RR_bikeHitBox", .ours = [](Call& call) { call.result(RR_bikeHitBox(call.ride(), call.bike(0), boxAt(call)).impulse); }, .variations = 20, .vary = bikeToWall, .only_every = 31},
    });
    // With the bugs' switches off only the edges of triangles are found at another time, and only what
    // touches a corner of a box already is pushed another way.
    result |= runCallTest("collide_calls_test: bugs off", {
        {.function = "RR_sphereTriSweepTime",
         .ours = triangleSweep,
         .variations = 20,
         .vary = sphereToWall,
         .only_every = 97,
         .without = OriginalBug::LATE_TRIANGLE_EDGES,
         .may_differ = {"the result"}},
        {.function = "RR_sphereBoxSweepTime",
         .ours = boxSweep,
         .variations = 6,
         .vary = sphereToWall,
         .only_every = 97,
         .without = OriginalBug::WALL_ENDS_PUSH_SIDEWAYS,
         .may_differ = {"argument 6", "argument 7"}},
    });
    return result;
}
