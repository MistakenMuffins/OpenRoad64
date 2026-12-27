#include "ride_tuning.hpp"

#include <array>

namespace {

// The tables of the decomp's src/physics/body.c, bike.c and attack.c, src/ai/route.c and draft.c and src/race/race_setup.c. They are loaded to
// the memory address that is this much higher than their place in the ROM.
constexpr std::int64_t DATA_ADDRESS = 0x7FFFF400;
constexpr std::int64_t BIKE_STATS = 0x8009DE30 - DATA_ADDRESS;          // s_bike_stats
constexpr std::int64_t PHYSICS = 0x8009F260 - DATA_ADDRESS;             // g_physics
constexpr std::int64_t SURFACES = 0x8009F2B0 - DATA_ADDRESS;            // g_surface_props
constexpr std::int64_t BIKE_HEALTH = 0x8009F500 - DATA_ADDRESS;         // s_bike_max_health
constexpr std::int64_t LEAN_SPRING_SCALE = 0x8009F520 - DATA_ADDRESS;   // s_lean_spring_scale
constexpr std::int64_t LEAN_SPRING_AIR = 0x8009F540 - DATA_ADDRESS;     // s_lean_spring_air
constexpr std::int64_t SLIDE_TIME_SCALE = 0x8009F560 - DATA_ADDRESS;    // s_slide_time_scale
constexpr std::int64_t EXTRA_SLIP_ANGLE = 0x8009F580 - DATA_ADDRESS;    // s_extra_slip_angle
constexpr std::int64_t TIRES = 0x8009F5A0 - DATA_ADDRESS;               // s_tire_kind
constexpr std::int64_t TOP_SPEED = 0x800A6458 - DATA_ADDRESS;           // g_class_top_speed
constexpr std::int64_t RUBBER_BAND_GAP = 0x800A76C0 - DATA_ADDRESS;     // s_rubber_band_gap
constexpr std::int64_t GRIP = 0x800A76E0 - DATA_ADDRESS;                // s_class_grip
constexpr std::int64_t WEAPON_PUSH = 0x800A550C - DATA_ADDRESS;         // s_weapon_push
constexpr std::int64_t WEAPON_DAMAGE = 0x800A5548 - DATA_ADDRESS;       // s_weapon_damage
constexpr std::int64_t ATTACK_MOVES = 0x800A5584 - DATA_ADDRESS;        // g_attack_moves
constexpr std::int64_t FIRST_WEAPON = 0x800A6620 - DATA_ADDRESS;        // g_level_weapon
constexpr std::int64_t BIKE_PARAMS = 0x8009F680 - DATA_ADDRESS;         // g_bike_param_table
constexpr std::int64_t BIKE_PARAMS_SIZE = 0x8C;
constexpr std::int64_t BODY_PARAMS = 0x800A0804 - DATA_ADDRESS;         // s_body_param_table
constexpr std::int64_t BODY_PARAMS_SIZE = 0x60;

constexpr const char* BIKE_NAMES[BIKE_KIND_COUNT] = {
    "bike_dumoto_500",      "bike_firecracker_400", "bike_firecracker_650",  "bike_dumoto_600",
    "bike_firecracker_700", "bike_dumoto_750",      "bike_firecracker_900",  "bike_dumoto_959",
    "bike_firecracker_1300", "bike_dumoto_1100",    nullptr,                 nullptr,
    "bike_rattler_600",     "bike_razorback_650",   "bike_rattler_800",      "bike_razorback_750",
    "bike_rattler_950",     "bike_razorback_900",   "bike_rattler_1100",     "bike_razorback_1200",
    "bike_rattler_1500",    "bike_razorback_1600",  nullptr,                 "bike_scootster_125",
    "bike_dmg_750",         "bike_executioner",     "bike_hammerhead",       "bike_police_scooter",
    "bike_police_city",     "bike_police",          "bike_police_cruiser",   "bike_police_sport",
};

void check(bool is_right, const char* what) {
    if (!is_right) {
        throw DamagedData(what);
    }
}

Vec3f vector(RomReader& reader) {
    const float x = reader.f32();
    const float y = reader.f32();
    const float z = reader.f32();
    return {x, y, z};
}

FrictionKind frictionKind(std::int32_t number) {
    check(number >= 0 && number < static_cast<int>(FRICTION_KIND_COUNT), "a kind of friction that doesn't exist");
    return static_cast<FrictionKind>(number);
}

BikeParams bikeParams(RomReader reader) {
    BikeParams params;
    params.max_rpm = reader.f32();
    params.peak_rpm = reader.f32();
    params.max_torque = reader.f32();
    params.idle_torque = reader.f32();
    params.redline_torque = reader.f32();
    params.max_braking_torque = reader.f32();
    params.max_braking_time = reader.f32();
    params.cg_height = reader.f32();
    params.nose_height = reader.f32();
    params.tail_height = reader.f32();
    params.nose_radius = reader.f32();
    params.tail_radius = reader.f32();
    params.wheelbase = reader.f32();
    params.rider_x = reader.f32();
    reader.skip(4);  // the rider's y, never used
    params.rider_height = reader.f32();
    params.reduction = reader.f32();
    params.min_gear = reader.s32();
    params.max_gear = reader.s32();
    for (float& ratio : params.gear_ratio) {
        ratio = reader.f32();
    }
    params.wheelie_spring = reader.f32();
    params.wheelie_angle = reader.f32();
    params.stoppie_spring = reader.f32();
    params.stoppie_angle = reader.f32();
    params.air_roll_spring = reader.f32();
    params.air_pitch_spring = reader.f32();
    params.air_yaw_spring = reader.f32();
    reader.skip(4);  // an angle, never used
    params.max_slide_time = reader.f32();
    check(params.wheelbase > 0, "a bike without a length");
    check(params.min_gear >= 1 && params.min_gear <= params.max_gear && params.max_gear < BikeParams::GEAR_COUNT, "gears that don't exist");
    return params;
}

BodyParams bodyParams(RomReader reader) {
    BodyParams params;
    params.mass = reader.f32();
    params.radius = reader.f32();
    params.max_radius = reader.f32();
    params.inertia = vector(reader);
    params.inv_inertia = vector(reader);
    params.friction_kind = frictionKind(reader.s32());
    params.drag_scale = reader.f32();
    params.sphere_count = reader.s32();
    for (Sphere& sphere : params.spheres) {
        sphere.middle = vector(reader);
    }
    for (Sphere& sphere : params.spheres) {
        sphere.radius = reader.f32();
    }
    check(params.mass > 0 && params.inertia.x > 0 && params.inertia.y > 0 && params.inertia.z > 0, "a body without a mass");
    check(params.sphere_count >= 0 && params.sphere_count <= BodyParams::MAX_SPHERES, "a body with too many spheres");
    return params;
}

// AttackMove in the decomp's bike.h.
AttackMoveTuning attackMove(RomReader& reader, int number) {
    AttackMoveTuning move;
    check(reader.s32() == number, "an attack in the wrong place");
    reader.skip(4);  // the animation: ATTACK_ANIMS in rider_animation.cpp
    move.speed = reader.f32();
    move.windup_end = reader.f32();
    move.next_from = reader.f32();
    move.hit_start = reader.f32();
    move.hit_end = reader.f32();
    const std::int32_t tap = reader.s32();
    check(tap >= 0 && tap < ATTACK_MOVE_COUNT, "an attack that turns into one that doesn't exist");
    move.tap = static_cast<AttackMove>(tap);
    move.can_hold = reader.u16() != 0;
    reader.skip(2);
    move.reach = vector(reader);
    move.angle_start = reader.f32();
    move.angle_end = reader.f32();
    move.radius = reader.f32();
    reader.skip(2);  // the weapon's animation
    move.jams_wheel = reader.u16() != 0;
    move.hits_rider = reader.u16() != 0;
    reader.skip(2);  // never used
    move.hold_time = reader.f32();
    move.stuns = reader.u16() != 0;
    move.blinds = reader.u16() != 0;
    check(move.speed > 0, "an attack that never ends");
    return move;
}

}  // namespace

TextId bikeId(int kind) {
    if (kind < 0 || kind >= BIKE_KIND_COUNT || BIKE_NAMES[kind] == nullptr) {
        return {};
    }
    return *TextId::parse(std::string("base:") + BIKE_NAMES[kind]);
}

int bikeNumber(const TextId& id) {
    constexpr std::string_view BASE = "base:";
    const std::string_view text = id.text();
    for (int kind = 0; kind < BIKE_KIND_COUNT; kind++) {
        if (BIKE_NAMES[kind] != nullptr && text.starts_with(BASE) && text.substr(BASE.size()) == BIKE_NAMES[kind]) {
            return kind;
        }
    }
    return -1;
}

BikeTuning convertBikeTuning(RomBytes rom, int kind) {
    BikeTuning tuning;
    tuning.bike = bikeParams(RomReader(rom, BIKE_PARAMS + kind * BIKE_PARAMS_SIZE));
    tuning.body = bodyParams(RomReader(rom, BODY_PARAMS + kind * BODY_PARAMS_SIZE));
    // As in RR_bikeInit.
    tuning.extra_health = (kind & 1) != 0 ? 20.0f : 0.0f;
    tuning.air_gravity_scale = (kind & 3) == 0 ? 0.9f : (kind & 3) == 3 ? 1.1f : 1.0f;
    // As in RR_instAddRider: the cruisers, and two of the police's bikes.
    constexpr int CRUISERS = 12;
    constexpr int SPECIAL_BIKES = 24;
    constexpr int POLICE_SCOOTER = 27;
    constexpr int POLICE_CRUISER = 30;
    tuning.is_cruiser = (kind >= CRUISERS && kind < SPECIAL_BIKES) || kind == POLICE_SCOOTER || kind == POLICE_CRUISER;
    // As in RR_raceSetupSingle (GANG_BY_BIKE).
    tuning.gang = kind < CRUISERS ? Gang::SOLO_THRASHER_BIKE : kind < SPECIAL_BIKES ? Gang::SOLO_RUMBLER_BIKE : Gang::NONE;
    return tuning;
}

BikeStats convertBikeStats(RomBytes rom, int kind) {
    constexpr int SIZE = 3;
    RomReader reader(rom, BIKE_STATS + kind * SIZE);
    BikeStats stats;
    stats.acceleration = reader.u8();
    stats.handling = reader.u8();
    stats.durability = reader.u8();
    return stats;
}

RideTuning convertRideTuning(RomBytes rom) {
    RideTuning tuning;
    RomReader physics(rom, PHYSICS);
    tuning.gravity = physics.f32();
    tuning.air_gravity = physics.f32();
    tuning.drag = physics.f32();
    tuning.drag_sq = physics.f32();
    for (Friction& friction : tuning.friction) {
        friction.grip = physics.f32();
    }
    for (Friction& friction : tuning.friction) {
        friction.slide = physics.f32();
    }
    RomReader surfaces(rom, SURFACES);
    for (SurfaceTuning& surface : tuning.surfaces) {
        surface.friction.grip = surfaces.f32();
        surface.friction.slide = surfaces.f32();
        surface.roll_drag = surfaces.f32();
        surface.height = surfaces.f32();
        surface.bounce = surfaces.f32();
    }
    // Each of these is a table of its own, by level.
    RomReader health(rom, BIKE_HEALTH);
    RomReader lean_spring_scale(rom, LEAN_SPRING_SCALE);
    RomReader lean_spring_air(rom, LEAN_SPRING_AIR);
    RomReader slide_time_scale(rom, SLIDE_TIME_SCALE);
    RomReader extra_slip_angle(rom, EXTRA_SLIP_ANGLE);
    RomReader tires(rom, TIRES);
    RomReader grip(rom, GRIP);
    RomReader top_speed(rom, TOP_SPEED);
    RomReader rubber_band_gap(rom, RUBBER_BAND_GAP);
    for (LevelTuning& level : tuning.levels) {
        level.bike_health = health.f32();
        level.lean_spring_scale = lean_spring_scale.f32();
        level.lean_spring_air = lean_spring_air.f32();
        level.slide_time_scale = slide_time_scale.f32();
        level.extra_slip_angle = extra_slip_angle.f32();
        level.tire = frictionKind(tires.s32());
        level.grip = grip.f32();
        level.top_speed = top_speed.f32();
        level.rubber_band_gap = rubber_band_gap.f32();
    }
    RomReader first_weapon(rom, FIRST_WEAPON);
    for (LevelTuning& level : tuning.levels) {
        for (Weapon& weapon : level.first_weapon) {
            const std::int32_t number = first_weapon.s32();
            check(number >= 0 && number < WEAPON_COUNT, "a weapon that doesn't exist");
            weapon = static_cast<Weapon>(number);
        }
    }
    RomReader push(rom, WEAPON_PUSH);
    RomReader damage(rom, WEAPON_DAMAGE);
    for (WeaponTuning& weapon : tuning.weapons) {
        weapon.push = push.f32();
        weapon.damage = damage.f32();
    }
    RomReader moves(rom, ATTACK_MOVES);
    for (auto& moves_of_seat : tuning.attack_moves) {
        int number = 0;
        for (AttackMoveTuning& move : moves_of_seat) {
            move = attackMove(moves, number++);
        }
    }
    return tuning;
}
