#include "game/physics/lying.hpp"

#include "game/physics/bike_parts.hpp"
#include "game/physics/forces.hpp"

namespace {

constexpr float END_OFFSET = 0.6f;
constexpr float END_RADIUS = 0.3f;

}  // namespace

Vec3f endPlace(const Vec3f& pos, const Axes& axes, BodyEnd end) {
    return RR_vec3Add(pos, RR_vec3Scale(axes.z, end == BodyEnd::FEET ? -END_OFFSET : END_OFFSET));
}

bool findGroundBelow(const Ride& ride, const Body& body, GroundPoint& obj, const Vec3f& place) {
    obj.x = place.x * METRES_TO_GROUND;
    obj.y = place.y * METRES_TO_GROUND;
    obj.z = (place.z + body.params.max_radius) * METRES_TO_GROUND;
    return RR_objUpdateGround(ride.ground, obj);
}

float endDepth(const GroundPoint& obj, bool is_found, const Vec3f& place) {
    return depthBelow(is_found ? obj.z * GROUND_TO_METRES : 0, place, END_RADIUS);
}

Vec3f LyingBody::groundArm(BodyEnd end) const {
    const Vec3f& pos = body.pos_next;
    return {obj[end].x * GROUND_TO_METRES - pos.x, obj[end].y * GROUND_TO_METRES - pos.y, obj[end].z * GROUND_TO_METRES - pos.z};
}

float LyingBody::bodyFriction() const { return ride.tuning().friction[body.params.friction_kind].slide; }
float LyingBody::frictionAt(BodyEnd end) const { return ride.ground.surfaces[obj[end].now.surface].friction.slide * bodyFriction(); }

void LyingBody::addEndSpring(BodyEnd end) {
    if (!(depth[end] > GROUND_DEPTH_AIR)) {
        return;
    }
    const Vec3f arm = groundArm(end);
    const Vec3f& normal = obj[end].now.normal;
    const float spring = RR_groundSpringForce(ride, depth[end], normal, body.params.mass);
    addForceAt(body, arm, RR_vec3Scale(normal, spring));
    if (spring > 0) {
        addForceAt(body, arm, RR_vec3Scale(slideDirection(body, arm, normal), -(frictionAt(end) * spring)));
    }
}

void LyingBody::addForcesOfOneEnd(float load_friction) {
    const BodyEnd end = deeperEnd();
    const Vec3f normal = obj[end].now.normal;
    const Vec3f arm = groundArm(end);
    const float friction = frictionAt(end);
    const Vec3f slide = slideDirection(body, arm, normal);
    const Vec3f torque_x_arm = RR_vec3Cross(body.torque, arm);

    const float mass_per_inertia = body.params.mass * body.params.inv_inertia.y;
    const float arm_sq = mass_per_inertia * RR_vec3Dot(arm, arm);
    const float normal_arm = RR_vec3Dot(normal, arm);
    const float slide_arm = RR_vec3Dot(slide, arm);
    const float down_by_load = normal.z - friction * slide.z + arm_sq * normal.z - mass_per_inertia * normal_arm * arm.z -
                               arm_sq * friction * slide.z + mass_per_inertia * friction * slide_arm * arm.z;
    float load = -body.force.z - mass_per_inertia * torque_x_arm.z;
    if (down_by_load != 0) {
        load /= down_by_load;
    }
    if (load < 0) {
        load = 0;
    }
    addForceAt(body, arm, RR_vec3Scale(normal, load));
    addForceAt(body, arm, RR_vec3Scale(slide, -(load_friction * load)));
    addEndSpring(BodyEnd::FEET);
    addEndSpring(BodyEnd::HEAD);
}
