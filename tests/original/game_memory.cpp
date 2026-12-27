#include "game_memory.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <type_traits>

#include "assets/asset_names.hpp"
#include "assets/rider_tables.hpp"
#include "game/core/float_mode.hpp"
#include "game/race/race_content.hpp"
#include "game/race/rules.hpp"
#include "original_buttons.hpp"
#include "original_constants.hpp"


// --- One value ---

namespace {

// Our enums that don't have the original's numbers: the original's number of each of ours, in order.
template <typename Enum>
struct OriginalNumbers {};
template <>
struct OriginalNumbers<BikeState> {
    static constexpr int NUMBERS[] = {
        original::BIKE_STATE_STOPPED,  original::BIKE_STATE_RIDING,       original::BIKE_STATE_REAR_SLIDE, original::BIKE_STATE_FRONT_SLIDE, original::BIKE_STATE_SLIDING,
        original::BIKE_STATE_BURNOUT,  original::BIKE_STATE_AIRBORNE,     original::BIKE_STATE_WHEELIE,    original::BIKE_STATE_STOPPIE,     original::BIKE_STATE_WHEELIE_SLIDE,
        original::BIKE_STATE_STOPPIE_SLIDE, original::BIKE_STATE_DOWN_BODY, original::BIKE_STATE_DOWN_FRONT, original::BIKE_STATE_DOWN_REAR,
    };
};
template <>
struct OriginalNumbers<WheelState> {
    static constexpr int NUMBERS[] = {original::WHEEL_STATE_STOPPED, original::WHEEL_STATE_ROLLING, original::WHEEL_STATE_SLIDING, original::WHEEL_STATE_AIR};
};
template <>
struct OriginalNumbers<RiderState> {
    static constexpr int NUMBERS[] = {original::RIDER_STATE_GROUND, original::RIDER_STATE_AIR};
};
template <>
struct OriginalNumbers<RiderControl> {
    static constexpr int NUMBERS[] = {0, 1};  // Racer.is_cpu
};
template <>
struct OriginalNumbers<GameMode> {
    static constexpr int NUMBERS[] = {original::GAME_MODE_THRASH,   original::GAME_MODE_1_LAP,      original::GAME_MODE_3_LAPS, original::GAME_MODE_7_LAPS,
                                      original::GAME_MODE_PED_HUNT, original::GAME_MODE_DEATHMATCH, original::GAME_MODE_TAG,    original::GAME_MODE_COP};
};
template <typename Enum>
concept HasOwnNumbers = requires { OriginalNumbers<Enum>::NUMBERS; };

// These do have the original's.
static_assert(static_cast<int>(FallPose::FLYING) == original::FALL_POSE_FLYING && static_cast<int>(FallPose::AT_REST) == original::FALL_POSE_AT_REST);
static_assert(static_cast<int>(BikePoint::FRONT_WHEEL) == original::BIKE_POINT_FRONT_WHEEL && static_cast<int>(BikePoint::REAR_WHEEL) == original::BIKE_POINT_REAR_WHEEL &&
              static_cast<int>(BikePoint::BODY) == original::BIKE_POINT_BODY && static_cast<int>(BikePoint::FRONT_END) == original::BIKE_POINT_FRONT_END &&
              static_cast<int>(BikePoint::REAR_END) == original::BIKE_POINT_REAR_END && BIKE_POINT_COUNT == original::BIKE_POINT_COUNT);
static_assert(static_cast<int>(SeatKind::SPORT) == original::RIDER_KIND_SPORT && static_cast<int>(SeatKind::CRUISER) == original::RIDER_KIND_CRUISER);
static_assert(static_cast<int>(Surface::BUILDING) == original::SURFACE_BUILDING && static_cast<int>(Surface::DIRT_ROAD) == original::SURFACE_DIRT_ROAD);
static_assert(static_cast<int>(RaceLevel::SCOOTER) == original::LEVEL_SCOOTER && static_cast<int>(RaceLevel::COP) == original::LEVEL_COP_MODE);

template <typename T>
T load(Cpu& cpu, u32 address) {
    if constexpr (std::is_same_v<T, f32>) {
        return cpu.readFloat(address);
    } else if constexpr (std::is_same_v<T, Vec3f>) {
        return {cpu.readFloat(address), cpu.readFloat(address + 4), cpu.readFloat(address + 8)};
    } else if constexpr (std::is_same_v<T, Quat>) {
        return {cpu.readFloat(address), cpu.readFloat(address + 4), cpu.readFloat(address + 8), cpu.readFloat(address + 12)};
    } else if constexpr (std::is_same_v<T, Pointer>) {
        return {};
    } else if constexpr (sizeof(T) == 4) {
        return static_cast<T>(cpu.read32(address));
    } else if constexpr (sizeof(T) == 2) {
        return static_cast<T>(cpu.read16(address));
    } else {
        return static_cast<T>(cpu.read8(address));
    }
}

template <typename T>
void store(Cpu& cpu, u32 address, const T& value) {
    if constexpr (std::is_same_v<T, f32>) {
        cpu.writeFloat(address, value);
    } else if constexpr (std::is_same_v<T, Vec3f>) {
        cpu.writeFloat(address, value.x);
        cpu.writeFloat(address + 4, value.y);
        cpu.writeFloat(address + 8, value.z);
    } else if constexpr (std::is_same_v<T, Quat>) {
        store(cpu, address, Vec3f{value.x, value.y, value.z});
        cpu.writeFloat(address + 12, value.w);
    } else if constexpr (sizeof(T) == 4) {
        cpu.write32(address, static_cast<u32>(value));
    } else if constexpr (sizeof(T) == 2) {
        cpu.write16(address, static_cast<u16>(value));
    } else {
        cpu.write8(address, static_cast<u8>(value));
    }
}

template <typename Ours, typename Stored>
Ours fromStored(const Stored& stored) {
    if constexpr (std::is_same_v<Ours, Stored>) {
        return stored;
    } else if constexpr (std::is_same_v<Ours, bool>) {
        return stored != 0;
    } else if constexpr (HasOwnNumbers<Ours>) {
        const auto& numbers = OriginalNumbers<Ours>::NUMBERS;
        const auto found = std::find(std::begin(numbers), std::end(numbers), static_cast<int>(stored));
        return found == std::end(numbers) ? Ours() : static_cast<Ours>(found - std::begin(numbers));
    } else {
        return static_cast<Ours>(static_cast<int>(stored));
    }
}

template <typename Stored, typename Ours>
Stored toStored(const Ours& ours) {
    if constexpr (std::is_same_v<Ours, Stored>) {
        return ours;
    } else if constexpr (HasOwnNumbers<Ours>) {
        return static_cast<Stored>(OriginalNumbers<Ours>::NUMBERS[static_cast<int>(ours)]);
    } else {
        return static_cast<Stored>(static_cast<int>(ours));
    }
}

// The same bits; but any two that aren't numbers are the same, as processors differ in their bits.
bool isSame(f32 a, f32 b) { return std::bit_cast<u32>(a) == std::bit_cast<u32>(b) || (std::isnan(a) && std::isnan(b)); }
bool isSame(const Vec3f& a, const Vec3f& b) { return isSame(a.x, b.x) && isSame(a.y, b.y) && isSame(a.z, b.z); }
bool isSame(const Quat& a, const Quat& b) { return isSame(a.x, b.x) && isSame(a.y, b.y) && isSame(a.z, b.z) && isSame(a.w, b.w); }
template <typename T>
    requires std::is_integral_v<T>
bool isSame(T a, T b) {
    return a == b;
}

std::string text(f32 value) { return std::format("{:.9g}", value); }
std::string text(const Vec3f& v) { return std::format("({:.9g}, {:.9g}, {:.9g})", v.x, v.y, v.z); }
std::string text(const Quat& q) { return std::format("({:.9g}, {:.9g}, {:.9g}, {:.9g})", q.x, q.y, q.z, q.w); }
template <typename T>
    requires std::is_integral_v<T>
std::string text(T value) {
    return std::to_string(static_cast<int>(value));
}
std::string text(RiderId id) { return id ? std::format("racer {}", id.index) : "nobody"; }
std::string text(const GroundTriangle& triangle) {
    return triangle ? std::format("cell {}, corners {} {} {}", triangle.cell, triangle.corners[0], triangle.corners[1], triangle.corners[2]) : "none";
}

}  // namespace

// --- Reading, writing or comparing, whichever is wanted ---

class Exchange {
public:
    enum class Way { READ, WRITE, COMPARE, FIND };

    Exchange(GameMemory& memory, Way way, u32 address, std::string name = "")
        : m_memory(memory), m_cpu(memory.console().cpu), m_way(way), m_address(address), m_name(std::move(name)) {}

    // One value.
    template <typename Stored, typename Ours>
    void operator()(Member<Stored> member, Ours& ours) {
        value<Stored>(m_address + member.offset, member.name, -1, ours);
    }
    // Number `index` of an array of values.
    template <typename Stored, typename Ours>
    void item(Member<Part> member, int index, Ours& ours) {
        constexpr u32 SIZE = sizeof(Stored);
        value<Stored>(m_address + member.offset + static_cast<u32>(index) * SIZE, member.name, index, ours);
    }
    // A struct in the struct, or number `index` of an array of them.
    template <typename Function>
    void part(Member<Part> member, Function exchange_it, int index = -1, u32 size = 0) {
        const u32 address = m_address;
        const std::size_t depth = m_path.size();
        m_address += member.offset + static_cast<u32>(std::max(index, 0)) * size;
        m_path.push_back({member.name, index});
        exchange_it();
        m_path.resize(depth);
        m_address = address;
    }
    // A pointer into an array, for us the number of the element.
    template <typename Ours>
    void address(Member<Pointer> member, u32 array, u32 element_size, int count, Ours& ours) {
        const u32 stored = m_cpu.read32(m_address + member.offset);
        const u32 number = (stored - array) / element_size;
        const bool is_set = number < static_cast<u32>(count);  // not yet, in a struct that was only just taken
        if (m_way == Way::READ) {
            ours = is_set ? static_cast<Ours>(number) : Ours();
        } else if (m_way == Way::WRITE) {
            m_cpu.write32(m_address + member.offset, array + static_cast<u32>(ours) * element_size);
        } else if (m_way == Way::COMPARE && is_set && stored != array + static_cast<u32>(ours) * element_size) {
            report(member.name, -1, std::format("number {}", number), std::format("number {}", static_cast<int>(ours)));
        }
    }
    void rider(Member<Pointer> member, RiderId& ours) {
        const u32 address = m_address + member.offset;
        switch (m_way) {
            case Way::READ: ours = m_memory.riderAt(m_cpu.read32(address)); break;
            case Way::WRITE: m_cpu.write32(address, ours ? m_memory.racerAddress(static_cast<int>(ours.index)) : 0); break;
            case Way::COMPARE: {
                const RiderId original = m_memory.riderAt(m_cpu.read32(address));
                if (original != ours) {
                    report(member.name, -1, text(original), text(ours));
                }
                break;
            }
            case Way::FIND: break;
        }
    }
    // Number `index` of an array of pointers.
    void vehicle(Member<Part> member, int index, const World& world, VehicleId& ours) {
        const u32 address = m_address + member.offset + 4 * static_cast<u32>(index);
        if (m_way == Way::READ) {
            ours = m_memory.vehicleAt(world, m_cpu.read32(address));
        } else if (m_way == Way::WRITE) {
            m_cpu.write32(address, m_memory.vehicleAddress(world, ours));
        } else if (m_way == Way::COMPARE) {
            const VehicleId original = m_memory.vehicleAt(world, m_cpu.read32(address));
            const VehicleId still_there = world.vehicles.find(ours) != nullptr ? ours : VehicleId();
            if (!(original == still_there)) {
                report(member.name, index, std::to_string(original.index), std::to_string(ours.index));
            }
        }
    }
    void triangle(Member<Part> member, GroundTriangle& ours) {
        const u32 address = m_address + member.offset;
        if (m_way == Way::FIND) {
            return;
        }
        if (m_way == Way::WRITE) {
            if (!ours) {
                m_cpu.write32(address, 0);
            }
            return;
        }
        const GroundTriangle original = m_memory.triangleAt(address);
        if (m_way == Way::READ) {
            ours = original;
        } else if (original.cell != ours.cell || (original && original.corners != ours.corners)) {
            report(member.name, -1, text(original), text(ours));
        }
    }

    Way way() const { return m_way; }
    u32 address() const { return m_address; }
    GameMemory& memory() { return m_memory; }
    void report(const char* name, int index, std::string original, std::string ours) {
        std::string member = m_name;
        for (const Step& step : m_path) {
            member += (member.empty() || member.back() == ' ' ? "" : ".") + stepText(step);
        }
        member += (member.empty() || member.back() == ' ' ? "" : ".") + stepText({name, index});
        differences.push_back({std::move(member), std::move(original), std::move(ours)});
    }

    std::vector<Difference> differences;
    // For FIND: the address, and then our member there.
    u32 wanted_address = 0;
    Vec3f* found_vec3 = nullptr;
    float* found_number = nullptr;

private:
    struct Step {
        const char* name;
        int index;
    };
    static std::string stepText(const Step& step) { return step.index < 0 ? step.name : std::format("{}[{}]", step.name, step.index); }

    template <typename Stored, typename Ours>
    void value(u32 address, const char* name, int index, Ours& ours) {
        switch (m_way) {
            case Way::READ: ours = fromStored<Ours>(load<Stored>(m_cpu, address)); break;
            case Way::WRITE: store(m_cpu, address, toStored<Stored>(ours)); break;
            case Way::COMPARE: {
                const Stored original = load<Stored>(m_cpu, address);
                const Stored stored = toStored<Stored>(ours);
                // A bike that isn't set up yet has 0 as its state, which means nothing.
                const bool is_unset = HasOwnNumbers<Ours> && isSame(original, Stored());
                if (!is_unset && !isSame(original, stored)) {
                    report(name, index, text(original), text(stored));
                }
                break;
            }
            case Way::FIND:
                if constexpr (std::is_same_v<Ours, Vec3f>) {
                    found_vec3 = address == wanted_address ? &ours : found_vec3;
                } else if constexpr (std::is_same_v<Ours, float>) {
                    found_number = address == wanted_address ? &ours : found_number;
                }
        }
    }

    GameMemory& m_memory;
    Cpu& m_cpu;
    Way m_way;
    u32 m_address;
    std::string m_name;
    std::vector<Step> m_path;
};

// --- Which member is which ---

namespace {

void exchangeBodyParams(Exchange& x, BodyParams& params) {
    using namespace at::BodyParams;
    x(mass, params.mass);
    x(radius, params.radius);
    x(max_radius, params.max_radius);
    x(inertia, params.inertia);
    x(inv_inertia, params.inv_inertia);
    x(friction_kind, params.friction_kind);
    x(drag_scale, params.drag_scale);
    x.part(spheres, [&] {
        x(at::BodySpheres::count, params.sphere_count);
        for (int i = 0; i < BodyParams::MAX_SPHERES; i++) {
            x.item<Vec3f>(at::BodySpheres::p, i, params.spheres[i].middle);
            x.item<f32>(at::BodySpheres::r, i, params.spheres[i].radius);
        }
    });
}

void exchangeBody(Exchange& x, Body& body) {
    x.part(at::Body::params, [&] { exchangeBodyParams(x, body.params); });
    int flags = (body.at_rest ? BODY_FLAG_AT_REST : 0) | (body.no_rest ? BODY_FLAG_NO_REST : 0);
    x(at::Body::flags, flags);
    if (x.way() == Exchange::Way::READ) {
        body.at_rest = (flags & BODY_FLAG_AT_REST) != 0;
        body.no_rest = (flags & BODY_FLAG_NO_REST) != 0;
    }
    x(at::Body::pos, body.pos);
    x(at::Body::vel, body.vel);
    x(at::Body::speed, body.speed);
    x(at::Body::accel, body.accel);
    x(at::Body::euler, body.euler);
    x(at::Body::axis_x, body.axes.x);
    x(at::Body::axis_y, body.axes.y);
    x(at::Body::axis_z, body.axes.z);
    x(at::Body::quat, body.quat);
    x(at::Body::ang_vel, body.ang_vel);
    x(at::Body::ang_mom, body.ang_mom);
    x(at::Body::pos_next, body.pos_next);
    x(at::Body::vel_next, body.vel_next);
    x(at::Body::speed_next, body.speed_next);
    x(at::Body::ang_vel_next, body.ang_vel_next);
    x(at::Body::euler_next, body.euler_next);
    x(at::Body::axis_x_next, body.axes_next.x);
    x(at::Body::axis_y_next, body.axes_next.y);
    x(at::Body::axis_z_next, body.axes_next.z);
    x(at::Body::quat_next, body.quat_next);
    x(at::Body::force, body.force);
    x(at::Body::torque, body.torque);
    x(at::Body::impulse, body.impulse);
    x(at::Body::ang_impulse, body.ang_impulse);
    x(at::Body::step, body.step);
    x(at::Body::spheres_ready, body.spheres_ready);
    x.part(at::Body::prev, [&] {
        for (int i = 0; i < BodyParams::MAX_SPHERES; i++) {
            x.item<Vec3f>(at::SphereSet::p, i, body.spheres_now[i]);
        }
    });
    x.part(at::Body::cur, [&] {
        for (int i = 0; i < BodyParams::MAX_SPHERES; i++) {
            x.item<Vec3f>(at::SphereSet::p, i, body.spheres_next[i]);
        }
    });
}

void exchangeBlame(Exchange& x, Blame& blame) {
    x.rider(at::HitInfo::last_hitter, blame.last_hitter);
    x.rider(at::HitInfo::racer, blame.racer);
    x(at::HitInfo::time, blame.time);
    x(at::HitInfo::chain, blame.chain);
}

void exchangeWheel(Exchange& x, BikeWheel& wheel) {
    x(at::BikeWheel::is_front, wheel.is_front);
    x(at::BikeWheel::radius, wheel.radius);
    x(at::BikeWheel::hit_radius, wheel.hit_radius);
    x(at::BikeWheel::moment, wheel.moment);
    x(at::BikeWheel::max_sin_slip_angle, wheel.max_sin_slip_angle);
    x(at::BikeWheel::slide_friction, wheel.slide_friction);
    x(at::BikeWheel::grip_friction, wheel.grip_friction);
    x(at::BikeWheel::state, wheel.state);
    x(at::BikeWheel::new_state, wheel.new_state);
    x(at::BikeWheel::omega, wheel.omega);
    x(at::BikeWheel::theta, wheel.theta);
    x(at::BikeWheel::torque, wheel.torque);
    x(at::BikeWheel::prev_pos, wheel.prev_pos);
    x(at::BikeWheel::pos, wheel.pos);
    x(at::BikeWheel::pos_next, wheel.pos_next);
    x(at::BikeWheel::arm, wheel.arm);
    x(at::BikeWheel::arm_next, wheel.arm_next);
    x(at::BikeWheel::vel, wheel.vel);
    x(at::BikeWheel::vel_next, wheel.vel_next);
    x(at::BikeWheel::speed_next, wheel.speed_next);
    x(at::BikeWheel::force, wheel.force);
    x(at::BikeWheel::normal_axis, wheel.normal_axis);
    x(at::BikeWheel::side_axis, wheel.side_axis);
    x(at::BikeWheel::sliding_fract, wheel.sliding_fract);
    x(at::BikeWheel::slide_timer, wheel.slide_timer);
    x(at::BikeWheel::slide_side_drag, wheel.slide_side_drag);
    x(at::BikeWheel::grip_side_drag, wheel.grip_side_drag);
    x(at::BikeWheel::jam_timer, wheel.jam_timer);
    x(at::BikeWheel::jammed, wheel.jammed);
}

void exchangeBikeParams(Exchange& x, BikeParams& params) {
    x(at::BikeParams::max_rpm, params.max_rpm);
    x(at::BikeParams::peak_rpm, params.peak_rpm);
    x(at::BikeParams::max_torque, params.max_torque);
    x(at::BikeParams::idle_torque, params.idle_torque);
    x(at::BikeParams::redline_torque, params.redline_torque);
    x(at::BikeParams::max_braking_torque, params.max_braking_torque);
    x(at::BikeParams::max_braking_time, params.max_braking_time);
    x(at::BikeParams::cg_height, params.cg_height);
    x(at::BikeParams::nose_height, params.nose_height);
    x(at::BikeParams::tail_height, params.tail_height);
    x(at::BikeParams::nose_radius, params.nose_radius);
    x(at::BikeParams::tail_radius, params.tail_radius);
    x(at::BikeParams::wheelbase, params.wheelbase);
    x(at::BikeParams::rider_x, params.rider_x);
    x(at::BikeParams::rider_height, params.rider_height);
    x(at::BikeParams::reduction, params.reduction);
    x(at::BikeParams::min_gear, params.min_gear);
    x(at::BikeParams::max_gear, params.max_gear);
    for (int i = 0; i < BikeParams::GEAR_COUNT; i++) {
        x.item<f32>(at::BikeParams::gear_ratio, i, params.gear_ratio[i]);
    }
    x(at::BikeParams::wheelie_spring, params.wheelie_spring);
    x(at::BikeParams::wheelie_angle, params.wheelie_angle);
    x(at::BikeParams::stoppie_spring, params.stoppie_spring);
    x(at::BikeParams::stoppie_angle, params.stoppie_angle);
    x(at::BikeParams::air_roll_spring, params.air_roll_spring);
    x(at::BikeParams::air_pitch_spring, params.air_pitch_spring);
    x(at::BikeParams::air_yaw_spring, params.air_yaw_spring);
    x(at::BikeParams::max_slide_time, params.max_slide_time);
}

void exchangeColor(Exchange& x, std::array<std::uint8_t, 3>& color) {
    for (int i = 0; i < 3; i++) {
        x.item<u8>(at::Obj::color, i, color[i]);
    }
}

void exchangePoint(Exchange& x, GroundPoint& point) {
    x(at::Obj::x, point.x);
    x(at::Obj::y, point.y);
    x(at::Obj::z, point.z);
    x.triangle(at::Obj::tri, point.now.triangle);
    x(at::Obj::normal, point.now.normal);
    x(at::Obj::surface, point.now.surface);
    x.triangle(at::Obj::prev_tri, point.before.triangle);
    // Of what was found before, the original forgets only the triangle; the rest then means nothing.
    if (point.before.triangle || x.way() == Exchange::Way::READ) {
        x(at::Obj::prev_normal, point.before.normal);
        x(at::Obj::prev_surface, point.before.surface);
    }
    exchangeColor(x, point.color);
    if (x.way() == Exchange::Way::WRITE || x.way() == Exchange::Way::FIND) {
        return;
    }
    // It says whether the triangle was in the point's own cell. Without one it means nothing.
    if (!point.now.triangle) {
        return;
    }
    Cpu& cpu = x.memory().console().cpu;
    const int width = x.memory().map().width;
    const int searched_cell = cpu.read8(x.address() + at::Obj::cell_x.offset) * width + cpu.read8(x.address() + at::Obj::cell_y.offset);
    if (x.way() == Exchange::Way::READ) {
        point.searched_cell = searched_cell;
    } else if (point.searched_cell != searched_cell) {
        x.report("searched_cell", -1, text(searched_cell), text(point.searched_cell));
    }
}

void exchangeVehicle(Exchange& x, Vehicle& vehicle) {
    using namespace at::Traffic;
    x(kind, vehicle.kind);
    x(number, vehicle.number);
    x(at::Traffic::offset, vehicle.offset);
    x(dir, vehicle.dir);
    x(lane_side, vehicle.lane_side);
    x(node, vehicle.node);
    x(t, vehicle.t);
    x(node_length, vehicle.node_length);
    x(node_dist, vehicle.node_dist);
    x(dist, vehicle.dist);
    if (x.way() != Exchange::Way::COMPARE) {
        x(index, vehicle.order);  // compared by exchangeTraffic, with the whole order
    }
    x(wheelbase, vehicle.wheelbase);
    x(height, vehicle.height);
    x(width, vehicle.width);
    x(length, vehicle.length);
    x(drive_mode, vehicle.mode);
    x(new_drive_mode, vehicle.new_mode);
    x.part(body, [&] { exchangeBody(x, vehicle.body); });
    for (int i = 0; i < 2; i++) {
        x.part(obj, [&] { exchangePoint(x, vehicle.obj[static_cast<std::size_t>(i)]); }, i, at::Obj::SIZE);
    }
    x(ground_normal, vehicle.ground_normal);
    x(level_side, vehicle.level_side);
    x(target_speed, vehicle.target_speed);
    x(accel, vehicle.accel);
    x(chase_time, vehicle.chase_time);
    x(is_driving, vehicle.is_driving);
    x(off_world, vehicle.off_world);
    x(pass_dist_sq, vehicle.pass_dist_sq);
}

void exchangePerson(Exchange& x, Person& person) {
    using namespace at::Prop;
    x(number, person.number);
    x(state, person.state);
    x(new_state, person.new_state);
    x(walk_kind, person.walk_kind);
    x(walk_timer, person.walk_timer);
    x(stand_timer, person.stand_timer);
    x(state_time, person.state_time);
    x(anim_time, person.anim_time);
    x(off_world, person.off_world);
    x(health, person.health);
    x(height, person.height);
    x.part(body, [&] { exchangeBody(x, person.body); });
    for (int i = 0; i < static_cast<int>(BODY_END_COUNT); i++) {
        x.item<f32>(depth, i, person.depth.values[i]);
        x.part(obj, [&] { exchangePoint(x, person.obj.values[i]); }, i, at::Obj::SIZE);
    }
}

void exchangeBike(Exchange& x, const World& world, Bike& bike) {
    x.rider(at::Bike::racer, bike.racer);
    x.part(at::Bike::params, [&] { exchangeBikeParams(x, bike.params); });
    x(at::Bike::speed_scale, bike.speed_scale);
    x(at::Bike::gravity_scale, bike.gravity_scale);
    x(at::Bike::air_gravity_scale, bike.air_gravity_scale);
    x(at::Bike::grip, bike.grip);
    x.part(at::Bike::blame, [&] { exchangeBlame(x, bike.blame); });
    x(at::Bike::forward_axis, bike.forward_axis);
    x(at::Bike::normal_axis, bike.normal_axis);
    x(at::Bike::side_axis, bike.side_axis);
    x(at::Bike::level_side, bike.level_side);
    x(at::Bike::wheel_force, bike.wheel_force);
    x(at::Bike::state, bike.state);
    x(at::Bike::new_state, bike.new_state);
    x.part(at::Bike::body, [&] { exchangeBody(x, bike.body); });
    for (int i = 0; i < static_cast<int>(WHEEL_COUNT); i++) {
        x.part(at::Bike::wheel, [&] { exchangeWheel(x, bike.wheel.values[i]); }, i, at::BikeWheel::SIZE);
    }
    x(at::Bike::gear, bike.gear);
    x(at::Bike::rpm, bike.rpm);
    x(at::Bike::desired_rpm, bike.desired_rpm);
    x(at::Bike::avg_rpm, bike.avg_rpm);
    x(at::Bike::engine_off, bike.engine_off);
    x(at::Bike::start_timer, bike.start_timer);
    x(at::Bike::brake_timer, bike.brake_timer);
    x(at::Bike::auto_shift, bike.auto_shift);
    x(at::Bike::desired_roll, bike.desired_roll);
    x(at::Bike::safe_angle, bike.safe_angle);
    x(at::Bike::safe_center, bike.safe_center);
    x(at::Bike::max_turn_angle, bike.max_turn_angle);
    x(at::Bike::turn_angle, bike.turn_angle);
    x(at::Bike::lean_spring_fract, bike.lean_spring_fract);
    x(at::Bike::drag_factor, bike.drag_factor);
    x(at::Bike::terrain_pitch, bike.terrain_pitch);
    x(at::Bike::bank_angle, bike.bank_angle);
    x(at::Bike::sin_bank_angle, bike.sin_bank_angle);
    x(at::Bike::cos_bank_angle, bike.cos_bank_angle);
    x(at::Bike::sin_slip_angle, bike.sin_slip_angle);
    x(at::Bike::cos_slip_angle, bike.cos_slip_angle);
    for (int i = 0; i < static_cast<int>(BIKE_POINT_COUNT); i++) {
        x.part(at::Bike::obj, [&] { exchangePoint(x, bike.obj.values[i]); }, i, at::Obj::SIZE);
        x.item<f32>(at::Bike::depth, i, bike.depth.values[i]);
        x.item<f32>(at::Bike::prev_surface, i, bike.prev_surface.values[i]);
        x.item<u16>(at::Bike::on_top, i, bike.on_top.values[i]);
        x.vehicle(at::Bike::vehicle_under, i, world, bike.vehicle_under.values[i]);
    }
    x(at::Bike::front_wheel_top, bike.top[BikePoint::FRONT_WHEEL]);
    x(at::Bike::rear_wheel_top, bike.top[BikePoint::REAR_WHEEL]);
    x(at::Bike::body_top, bike.top[BikePoint::BODY]);
    x(at::Bike::front_top, bike.top[BikePoint::FRONT_END]);
    x(at::Bike::rear_top, bike.top[BikePoint::REAR_END]);
    x(at::Bike::off_world, bike.off_world);
    x(at::Bike::water_depth, bike.water_depth);
    x(at::Bike::front_arm, bike.front_arm);
    x(at::Bike::rear_arm, bike.rear_arm);
    x(at::Bike::front_pos, bike.front_pos);
    x(at::Bike::rear_pos, bike.rear_pos);
    x(at::Bike::front_reach, bike.front_reach);
    x(at::Bike::rear_reach, bike.rear_reach);
    x(at::Bike::rear_dx, bike.rear_dx);
    x(at::Bike::rear_dz, bike.rear_dz);
    x(at::Bike::rear_ground_z, bike.rear_ground_z);
    x(at::Bike::front_sus_travel, bike.front_sus_travel);
    x(at::Bike::rear_sus_travel, bike.rear_sus_travel);
    x(at::Bike::wheelie_timer, bike.wheelie_timer);
    x(at::Bike::crash_timer, bike.crash_timer);
    x(at::Bike::crash_anim_timer, bike.crash_anim_timer);
    x(at::Bike::airborne_timer, bike.airborne_timer);
    x(at::Bike::ground_timer, bike.ground_timer);
    x(at::Bike::slide_timer, bike.slide_timer);
    x(at::Bike::extend_crash, bike.extend_crash);
    x(at::Bike::tumbling, bike.tumbling);
    x(at::Bike::rider_on, bike.rider_on);
    x(at::Bike::on_side, bike.on_side);
    x(at::Bike::hit_hard, bike.hit_hard);
    x(at::Bike::hop_step, bike.hop_step);
    x(at::Bike::spin_angles, bike.spin_angles);
    x(at::Bike::health, bike.health);
    x(at::Bike::max_health, bike.max_health);
    x(at::Bike::speed_factor, bike.speed_factor);
    x(at::Bike::odometer, bike.odometer);
    for (int i = 0; i < WEAPON_COUNT; i++) {
        x.item<s16>(at::Bike::weapon_count, i, bike.weapon_count.values[i]);
    }
    x(at::Bike::speedometer, bike.speedometer);
    x(at::Bike::anim_lean, bike.anim_lean);
    x(at::Bike::slide_anim, bike.slide_anim);
    x(at::Bike::stick_pitch, bike.stick_pitch);
    x(at::Bike::draw_pos, bike.draw_pos);
    x(at::Bike::draw_rear_pos, bike.draw_rear_pos);
}

// `moves` is where g_attack_moves is. The original keeps the address of the move, we keep its number.
void exchangeAttack(Exchange& x, RiderAttack& attack, SeatKind seat, u32 moves) {
    x.part(at::Rider::attack, [&] {
        x(at::RiderAttack::move, attack.move);
        x.part(at::RiderAttack::weapon, [&] { exchangeBody(x, attack.body); });
        x(at::RiderAttack::damage, attack.damage);
        x(at::RiderAttack::push, attack.push);
    });
    const u32 moves_of_seat = moves + static_cast<u32>(seat) * ATTACK_MOVE_COUNT * at::AttackMove::SIZE;
    x.address(at::Rider::move, moves_of_seat, at::AttackMove::SIZE, ATTACK_MOVE_COUNT, attack.timing);
    x(at::Rider::weapon_placed, attack.is_placed);
    x(at::Rider::blow_dir, attack.direction);
    x(at::Rider::blow_speed, attack.blow_speed);
    x(at::Rider::attack_side, attack.side);
    x(at::Rider::hold_from, attack.hold_from);
    x(at::Rider::attack_timer, attack.timer);
    x(at::Rider::attack_time, attack.time);
    x(at::Rider::attack_anim_time, attack.anim_time);
    u16 button = toOriginal(attack.button);
    x(at::Rider::attack_button, button);
    attack.button = fromOriginal(button);
    x(at::Rider::weapon, attack.weapon);
    x(at::Rider::combo_window, attack.combo_window);
    x(at::Rider::attacking, attack.attacking);
    x(at::Rider::can_attack, attack.can_attack);
    x(at::Rider::blow_released, attack.blow_released);
    x(at::Rider::blow_live, attack.blow_live);
    x(at::Rider::blow_done, attack.blow_done);
    x(at::Rider::has_hit, attack.has_hit);
    x(at::Rider::weapon_selected, attack.selected);
    x(at::Rider::show_weapon, attack.shows_weapon);
    x(at::Rider::power_up, attack.power_up);
    x(at::Rider::power_up_time, attack.power_up_time);
}

void exchangeRiderBody(Exchange& x, RiderBody& rider, u32 attack_moves) {
    x.rider(at::Rider::racer, rider.racer);
    x(at::Rider::kind, rider.seat);
    x.part(at::Rider::blame, [&] { exchangeBlame(x, rider.blame); });
    x(at::Rider::state, rider.state);
    x(at::Rider::new_state, rider.new_state);
    x.part(at::Rider::body, [&] { exchangeBody(x, rider.body); });
    x(at::Rider::ground_normal, rider.ground_normal);
    for (int i = 0; i < static_cast<int>(BODY_END_COUNT); i++) {
        x.item<f32>(at::Rider::depth, i, rider.depth.values[i]);
        x.part(at::Rider::obj, [&] { exchangePoint(x, rider.obj.values[i]); }, i, at::Obj::SIZE);
    }
    x(at::Rider::off_world, rider.off_world);
    x(at::Rider::max_health, rider.max_health);
    x(at::Rider::health, rider.health);
    x.rider(at::Rider::nearest, rider.nearest);
    x(at::Rider::nearest_dist, rider.nearest_distance);
    x.rider(at::Rider::next_nearest, rider.next_nearest);
    x(at::Rider::next_nearest_dist, rider.next_nearest_distance);
    x(at::Rider::on_bike, rider.on_bike);
    x(at::Rider::launch_me, rider.launch_me);
    x(at::Rider::lying, rider.lying);
    x(at::Rider::fall_pose, rider.fall_pose);
    x(at::Rider::daze_timer, rider.daze_timer);
    x(at::Rider::blind_time, rider.blind_time);
    x(at::Rider::stun_time, rider.stun_time);
    exchangeAttack(x, rider.attack, rider.seat, attack_moves);
    x(at::Rider::draw_pos, rider.draw_pos);
}

}  // namespace

// --- The game ---

std::shared_ptr<const OriginalGame> loadOriginalGame(const std::string& elf_path, const std::string& names_path, const std::string& rom_path) {
    std::optional<Assets> assets = loadAssets(readFile(rom_path));
    if (!assets) {
        throw std::runtime_error(rom_path + " isn't Road Rash 64 (USA)");
    }
    auto game = std::make_shared<OriginalGame>(OriginalGame{Program(elf_path, names_path), rom_path, std::move(assets->world), {}});
    for (WorldCell& cell : game->map.cells) {
        cell.mesh = {};
    }
    game->content.ride_tuning = assets->ride_tuning;
    game->content.riders = std::move(assets->riders);
    game->content.vehicles = vehicleModels(game->map);
    for (const auto& [id, tuning] : assets->bike_tunings) {
        BikeKind kind;
        kind.name_key = id.text();
        kind.tuning = tuning;
        game->content.bikes.add(id, kind);
    }
    const ConsoleFloats float_mode;
    const Ground ground = {game->map, game->content.ride_tuning.surfaces};
    for (const auto& [id, track] : assets->tracks) {
        TrackKind kind;
        kind.name_key = id.text();
        kind.path = buildTrackPath(track, ground);
        game->content.tracks.add(id, kind);
    }
    return game;
}

GameMemory::GameMemory(Console& console, const OriginalGame& game)
    : m_console(console),
      m_game(game),
      m_map(game.map),
      m_cell_data(game.map.cells.size()),
      m_scenery_data(game.map.cells.size()),
      m_corners(Cpu::RAM_SIZE / 8),
      m_racers(global("g_racers")),
      m_scenery_cells(global("g_scenery_cells")),
      m_object_insts(global("g_object_insts")),
      m_grid_cells(global("g_grid_cells")),
      m_rand_seed(global("s_rand_seed")),
      m_speed_class(global("g_speed_class")),
      m_game_mode(global("g_race_setup") + at::RaceSetup::mode.offset),
      m_attack_moves(global("g_attack_moves")),
      m_damage_x2_all(global("g_damage_x2_all")),
      m_damage_x4_all(global("g_damage_x4_all")),
      m_most_pickups(global("g_pickup_max")),
      m_frame_dt(global("g_frame_dt")),
      m_frame_dt_sq(global("g_frame_dt_sq")),
      m_frame_rate(global("g_frame_rate")),
      m_state_time(global("g_state_time")),
      m_state_frames(global("g_state_frames")),
      m_standing{.way_angle = global("s_way_angle"),
                 .race_order = global("g_race_order"),
                 .race = global("g_race"),
                 .score_order = global("g_score_order"),
                 .clock = global("g_clock"),
                 .last_finish_time = global("g_last_finish_time"),
                 .can_put_back = global("g_can_put_back"),
                 .track_index = global("g_track_index"),
                 .racer_count = global("g_racer_count"),
                 .player_count = global("g_player_count"),
                 .state = global("g_state"),
                 .state_next = global("s_state_next")},
      m_riders{.frame_count = global("g_frame_count"),
               .attacks = global("g_cpu_attacks"),
               .stuck_checks = global("s_stuck_checks"),
               .smooth_speed = global("s_smooth_speed"),
               .smooth_accel = global("s_smooth_accel"),
               .next_obstacle = global("g_next_obstacle"),
               .obstacles = global("g_obstacles"),
               .profiles = global("g_racer_profiles"),
               .drive_styles = global("g_drive_styles"),
               .fight_styles = global("g_fight_styles"),
               .pace_styles = global("g_pace_styles")},
      m_traffic{.insts = global("g_traffic_insts"),
                .order = global("g_traffic_order"),
                .count = global("g_traffic_count"),
                .spawned = global("s_traffic_spawned"),
                .police_share = global("s_police_car_share"),
                .race_setup = global("g_race_setup"),
                .pickup_plan = global("s_pickup_spawns"),
                .police_plan = global("s_cop_spawns"),
                .people_plan = global("s_pedestrian_spawns"),
                .vehicle_plan = global("s_traffic_spawns")},
      m_people{.insts = global("g_prop_insts"), .spawned = global("s_props_spawned"), .finish_events = global("s_front_events")} {
    for (WorldCell& cell : m_map.cells) {
        cell.exists = false;
        for (CellSquare& square : cell.squares) {
            square.scenery = {};
        }
    }
}

RaceCopy GameMemory::makeCopy() const {
    RaceCopy copy;
    copy.world.content = m_game.content;
    for (int i = 0; i < MAX_RACERS; i++) {
        copy.world.riders.add({});
    }
    copy.m_known.resize(MAX_RACERS);
    return copy;
}

bool GameMemory::isKnownSame(const RaceCopy& copy, int racer, u32 bike, u32 body) {
    const RaceCopy::Known& known = copy.m_known[racer];
    const ::Rider& rider = *copy.world.riders.find({static_cast<u32>(racer), 1});
    Cpu& cpu = m_console.cpu;
    return known.is_same && std::memcmp(known.original.data(), cpu.ramAt(bike, 1), at::Bike::SIZE) == 0 &&
           std::memcmp(known.original.data() + at::Bike::SIZE, cpu.ramAt(body, 1), at::Rider::SIZE) == 0 &&
           std::memcmp(&known.machine, &rider.machine, sizeof(Bike)) == 0 && std::memcmp(&known.body, &rider.body, sizeof(RiderBody)) == 0;
}

void GameMemory::setKnownSame(RaceCopy& copy, int racer, u32 bike, u32 body) {
    static_assert(std::is_trivially_copyable_v<Bike> && std::is_trivially_copyable_v<RiderBody>);
    RaceCopy::Known& known = copy.m_known[racer];
    const ::Rider& rider = *copy.world.riders.find({static_cast<u32>(racer), 1});
    Cpu& cpu = m_console.cpu;
    known.is_same = true;
    known.original.resize(at::Bike::SIZE + at::Rider::SIZE);
    std::memcpy(known.original.data(), cpu.ramAt(bike, 1), at::Bike::SIZE);
    std::memcpy(known.original.data() + at::Bike::SIZE, cpu.ramAt(body, 1), at::Rider::SIZE);
    // With the bytes between the members, which an assignment may leave out.
    std::memcpy(static_cast<void*>(&known.machine), &rider.machine, sizeof(Bike));
    std::memcpy(static_cast<void*>(&known.body), &rider.body, sizeof(RiderBody));
}

RiderId GameMemory::riderAt(u32 racer_address) const {
    const u32 offset = racer_address - m_racers;
    if (racer_address < m_racers || offset % at::Racer::SIZE != 0 || offset / at::Racer::SIZE >= MAX_RACERS) {
        return {};
    }
    return {offset / at::Racer::SIZE, 1};
}

RiderId GameMemory::riderOfBike(u32 bike_address) {
    for (int i = 0; i < MAX_RACERS; i++) {
        if (m_console.cpu.read32(racerAddress(i) + at::Racer::bike.offset) == bike_address) {
            return {static_cast<u32>(i), 1};
        }
    }
    return {};
}

RiderId GameMemory::riderOfBody(u32 rider_address) {
    for (int i = 0; i < MAX_RACERS; i++) {
        if (m_console.cpu.read32(racerAddress(i) + at::Racer::rider.offset) == rider_address) {
            return {static_cast<u32>(i), 1};
        }
    }
    return {};
}

template <typename T>
T* GameMemory::findMember(World& world, u32 address) {
    Cpu& cpu = m_console.cpu;
    for (auto [id, rider] : world.riders) {
        const u32 racer = racerAddress(static_cast<int>(id.index));
        const u32 bike = cpu.read32(racer + at::Racer::bike.offset);
        const u32 body = cpu.read32(racer + at::Racer::rider.offset);
        const bool is_in_bike = bike != 0 && address - bike < at::Bike::SIZE;
        if (!is_in_bike && (body == 0 || address - body >= at::Rider::SIZE)) {
            continue;
        }
        Exchange exchange(*this, Exchange::Way::FIND, is_in_bike ? bike : body);
        exchange.wanted_address = address;
        is_in_bike ? exchangeBike(exchange, world, rider.machine) : exchangeRiderBody(exchange, rider.body, m_attack_moves);
        if constexpr (std::is_same_v<T, Vec3f>) {
            return exchange.found_vec3;
        } else {
            return exchange.found_number;
        }
    }
    const auto find_in = [&](u32 base, auto exchange_it) {
        Exchange exchange(*this, Exchange::Way::FIND, base);
        exchange.wanted_address = address;
        exchange_it(exchange);
        if constexpr (std::is_same_v<T, Vec3f>) {
            return exchange.found_vec3;
        } else {
            return exchange.found_number;
        }
    };
    for (const u32 base : vehicleAddresses()) {
        Vehicle* const ours = address - base < at::Traffic::SIZE ? world.vehicles.find(vehicleAt(world, base)) : nullptr;
        if (ours != nullptr) {
            return find_in(base, [&](Exchange& exchange) { exchangeVehicle(exchange, *ours); });
        }
    }
    for (const u32 base : personAddresses()) {
        Person* const ours = address - base < at::Prop::SIZE ? world.people.find(personAt(world, base)) : nullptr;
        if (ours != nullptr) {
            return find_in(base, [&](Exchange& exchange) { exchangePerson(exchange, *ours); });
        }
    }
    return nullptr;
}

Vec3f* GameMemory::findVec3(World& world, u32 address) { return findMember<Vec3f>(world, address); }
float* GameMemory::findNumber(World& world, u32 address) { return findMember<float>(world, address); }

GameMemory::GroundState GameMemory::groundAt(const Vec3f& place) const {
    const auto column = [&](float metres) {
        return static_cast<u32>(metres * GROUND_UNITS_PER_METRE / static_cast<float>(m_map.cell_size) + static_cast<float>(m_map.width) / 2);
    };
    const u32 number = column(place.x) * static_cast<u32>(m_map.width) + column(place.y);
    const int state = m_console.cpu.read8(m_console.cpu.read32(m_grid_cells) + number * at::GridCell::SIZE + at::GridCell::type.offset);
    return state == original::LOAD_STATE_LOADED                                                ? GroundState::LOADED
           : state == original::LOAD_STATE_WANTED || state == original::LOAD_STATE_LOADING ? GroundState::COMING
                                                                                           : GroundState::MISSING;
}

bool GameMemory::isRacing(int racer) { return m_console.cpu.read32(racerAddress(racer) + at::Racer::bike.offset) != 0; }

StepLength GameMemory::stepLength() {
    Cpu& cpu = m_console.cpu;
    return {cpu.readFloat(m_frame_dt), cpu.readFloat(m_frame_dt_sq), cpu.readFloat(m_frame_rate)};
}

// --- How the race stands ---

namespace {

void exchangeInfo(Exchange& x, Rider& rider) {
    using namespace at::RacerInfo;
    RacerInfo& info = rider.info;
    x(node, info.node);
    x(lap, info.lap);
    x(t, info.t);
    x(node_length, info.node_length);
    x(off_track_gain, info.off_track_gain);
    x(skipped, info.skipped);
    x(off_track_ridden, info.off_track_ridden);
    x(node_dist, info.node_dist);
    x(off_track, info.off_track);
    x.rider(nearest, info.nearest);
    x.rider(ahead, info.ahead);
    x.rider(behind, info.behind);
    x(nearest_gap, info.nearest_gap);
    x(ahead_gap, info.ahead_gap);
    x(behind_gap, info.behind_gap);
    x(order, rider.order);
    // The original counts places from 0.
    int from_0 = static_cast<int>(rider.place) - 1;
    x(place, from_0);
    x(racing, info.racing);
    x(is_cop, info.is_cop);
    x(busted, info.busted);
    x(wrecked, info.wrecked);
    x(finished, info.finished);
    x(cop_finished, info.cop_finished);
    x(is_it, info.is_it);
    x(score, rider.score);
    x(pose, rider.finish_pose);
    if (x.way() == Exchange::Way::READ) {
        rider.place = static_cast<std::uint32_t>(from_0 + 1);
        rider.is_out = info.busted || info.wrecked;
    }
}

void exchangePathPos(Exchange& x, PathPos& path) {
    using namespace at::PathPos;
    x(off_since, path.off_since);
    x(off_ridden, path.off_ridden);
    x(seg, path.seg);
    x(offset, path.offset);
    x(t, path.t);
    x.item<f32>(normal, 0, path.normal.x);
    x.item<f32>(normal, 1, path.normal.y);
    x.item<f32>(normal_ahead, 0, path.normal_ahead.x);
    x.item<f32>(normal_ahead, 1, path.normal_ahead.y);
    x(at_end, path.at_end);
}

// The original has a bit for each racer or gang to whom he did it.
void exchangeDeeds(Exchange& x, Deeds& deeds) {
    using namespace at::RacerStatus;
    std::array<Deed, GameMemory::MAX_RACERS> all;
    for (u32 i = 0; i < all.size(); i++) {
        const Deed* const known = findDeed(deeds, {i, 1});
        all[i] = known != nullptr ? *known : Deed{.victim = {i, 1}};
    }
    const auto exchange_bits = [&](auto member, auto& list, auto flag) {
        int bits = 0;
        for (std::size_t i = 0; i < std::size(list); i++) {
            bits |= (list[i].*flag ? 1 : 0) << i;
        }
        x(member, bits);
        for (std::size_t i = 0; i < std::size(list); i++) {
            list[i].*flag = ((bits >> i) & 1) != 0;
        }
    };
    exchange_bits(bumped, all, &Deed::bumped);
    exchange_bits(attacked, all, &Deed::attacked);
    exchange_bits(hit, all, &Deed::hit);
    exchange_bits(knocked_out, all, &Deed::knocked_out);
    exchange_bits(ever_bumped, all, &Deed::ever_bumped);
    exchange_bits(ever_attacked, all, &Deed::ever_attacked);
    exchange_bits(ever_hit, all, &Deed::ever_hit);
    for (int i = 0; i < static_cast<int>(all.size()); i++) {
        x.item<u8>(knockouts, i, all[i].knockouts);
    }
    auto& gangs = deeds.gangs.values;
    exchange_bits(gang_attacked, gangs, &GangDeed::attacked);
    exchange_bits(gang_hit, gangs, &GangDeed::hit);
    exchange_bits(gang_knocked_out, gangs, &GangDeed::knocked_out);
    exchange_bits(gang_ever_attacked, gangs, &GangDeed::ever_attacked);
    exchange_bits(gang_ever_hit, gangs, &GangDeed::ever_hit);
    for (int i = 0; i < GANG_COUNT; i++) {
        x.item<u8>(gang_knockouts, i, gangs[i].knockouts);
    }
    if (x.way() == Exchange::Way::READ) {
        deeds.riders.clear();
        for (const Deed& deed : all) {
            if (deed.ever_bumped || deed.ever_attacked || deed.ever_hit || deed.knockouts > 0) {
                deeds.riders.push_back(deed);
            }
        }
    }
}

constexpr struct {
    const char* function;
    ControlsFilter filter;
} FILTERS[] = {
    {"RR_racerNoControls", ControlsFilter::NO_CONTROLS},
    {"RR_racerControlsAtStart", ControlsFilter::AT_START},
    {"RR_cpuWaitControls", ControlsFilter::AT_START},  // the same for a computer rider
    {"RR_racerControlsRollOut", ControlsFilter::ROLL_OUT},
    {"RR_racerControlsWaitForLeader", ControlsFilter::WAIT_FOR_LEADER},
};

}  // namespace

ControlsFilter GameMemory::filterAt(u32 function) const {
    if (function == 0) {
        return ControlsFilter::NONE;
    }
    for (const auto& known : FILTERS) {
        if (function == global(known.function)) {
            return known.filter;
        }
    }
    return ControlsFilter::NONE;
}

// --- The computer's riders ---

// The original's list, whose order is that of our obstacles. It chose them while it loaded, with random numbers that ours
// don't know: ours gets the same ones. path_test compares how they are chosen.
void GameMemory::readObstacles(RaceCopy& copy) {
    Cpu& cpu = m_console.cpu;
    const u32 first = cpu.read32(m_riders.obstacles);
    TrackKind* const track = copy.world.content.tracks.find(copy.world.track);
    if (track == nullptr || !track->path || (first == copy.m_obstacles && !m_obstacles.empty())) {
        return;
    }
    copy.m_obstacles = first;
    m_obstacles.clear();
    std::vector<Obstacle> obstacles;
    for (u32 address = first; address != 0; address = cpu.read32(address + at::Obstacle::next.offset)) {
        m_obstacles.push_back(address);
        obstacles.push_back({.pos = {cpu.readFloat(address), cpu.readFloat(address + 4)},
                             .radius = cpu.readFloat(address + at::Obstacle::radius.offset),
                             .dist = cpu.readFloat(address + at::Obstacle::dist.offset)});
    }
    copy.world.race.obstacles = std::move(obstacles);
}

void GameMemory::exchangeCharacter(Exchange& x, World& world, ::Rider& rider, u32 racer) {
    Cpu& cpu = m_console.cpu;
    const RiderTables& tables = world.content.riders;
    const auto exchange_style = [&](Member<Pointer> member, u32 first, u32 size, const auto& list, TextId& ours) {
        const u32 style = cpu.read32(racer + member.offset);
        if (x.way() == Exchange::Way::READ) {
            ours = style == 0 ? TextId() : list[(style - first) / size].id;
        } else if (x.way() == Exchange::Way::WRITE && !ours.empty()) {
            u32 number = 0;
            while (!(list[number].id == ours)) {
                number++;
            }
            cpu.write32(racer + member.offset, first + number * size);
        }
    };
    exchange_style(at::Racer::profile, m_riders.profiles, at::RacerProfile::SIZE, tables.profiles, rider.character.profile);
    exchange_style(at::Racer::drive_style, m_riders.drive_styles, at::DriveStyle::SIZE, tables.drive_styles, rider.character.drive);
    exchange_style(at::Racer::fight_style, m_riders.fight_styles, at::FightStyle::SIZE, tables.fight_styles, rider.character.fight);
    exchange_style(at::Racer::pace_style, m_riders.pace_styles, at::PaceStyle::SIZE, tables.pace_styles, rider.character.pace);
}

// In the original it points into a table of attacks, each with its move first.
void GameMemory::exchangeNextAttack(Exchange& x, AttackMove& ours) {
    using Way = Exchange::Way;
    constexpr u32 SIZE = 8, COUNT = 7;
    Cpu& cpu = m_console.cpu;
    const u32 place = x.address() + at::CpuState::next_attack.offset;
    const u32 attack = cpu.read32(place);
    const AttackMove original = attack == 0 ? AttackMove::NONE : static_cast<AttackMove>(cpu.read32(attack));
    if (x.way() == Way::READ) {
        ours = original;
    } else if (x.way() == Way::COMPARE && ours != original) {
        x.report("next_attack", -1, std::to_string(static_cast<int>(original)), std::to_string(static_cast<int>(ours)));
    } else if (x.way() == Way::WRITE) {
        u32 found = 0;
        for (u32 i = 0; i < COUNT && ours != AttackMove::NONE; i++) {
            found = static_cast<AttackMove>(cpu.read32(m_riders.attacks + i * SIZE)) == ours ? m_riders.attacks + i * SIZE : found;
        }
        cpu.write32(place, found);
    }
}

void GameMemory::exchangeCpu(Exchange& x, const World& world, ::Rider& rider, u32 number) {
    using namespace at::CpuState;
    using Way = Exchange::Way;
    Cpu& cpu = m_console.cpu;
    CpuState& state = rider.cpu;
    x(steer_stiffness, state.steer_stiffness);
    x(start_offset, state.start_offset);
    x(cruise_offset, state.cruise_offset);
    x(easy_radius, state.easy_radius);
    x.rider(lead_player, state.lead_player);
    x.rider(main_target, state.main_target);
    x.rider(near_target, state.near_target);
    x(target_time, state.target_time);
    // The original keeps one for everybody, also where there was nothing to think about yet.
    std::vector<CpuDecision> decisions;
    for (u32 i = 0; i < MAX_RACERS; i++) {
        const auto known = std::ranges::find(state.decisions, RiderId{i, 1}, &CpuDecision::other);
        CpuDecision decision = known != state.decisions.end() ? *known : CpuDecision{.other = {i, 1}};
        x.item<f32>(decide_time, static_cast<int>(i), decision.next_time);
        x.item<u8>(wants_hit, static_cast<int>(i), decision.wants_hit);
        if (decision.wants_hit || decision.next_time != 0) {
            decisions.push_back(decision);
        }
    }
    if (x.way() == Way::READ) {
        state.decisions = std::move(decisions);
    }
    exchangeNextAttack(x, state.next_attack);
    x(attack_time, state.attack_time);
    x(win_taunt_time, state.win_taunt_time);
    x(taunt_time, state.taunt_time);
    x(cruise_time, state.cruise_time);
    x(wanted_offset, state.wanted_offset);
    x(wanted_lean, state.wanted_lean);
    x(slip_time, state.slip_time);
    x(left_edge, state.left_edge);
    x(left_shoulder, state.left_shoulder);
    x(right_edge, state.right_edge);
    x(right_shoulder, state.right_shoulder);
    // The brake is on two of the original's buttons.
    const auto exchange_buttons = [&](Member<u16> member, RideButtons& ours) {
        const RideButtons original = fromOriginal(cpu.read16(x.address() + member.offset));
        if (x.way() == Way::READ) {
            ours = original;
        } else if (x.way() == Way::WRITE) {
            cpu.write16(x.address() + member.offset, static_cast<u16>(toOriginal(ours) & ~CONTROLLER_BUTTON_B));
        } else if (x.way() == Way::COMPARE && !(original == ours)) {
            x.report(member.name, -1, std::to_string(original.bits()), std::to_string(ours.bits()));
        }
    };
    exchange_buttons(held_buttons, state.held_buttons);
    exchange_buttons(flip_buttons, state.flip_buttons);
    if (x.way() == Way::WRITE) {
        cpu.writeFloat(x.address() + top_speed.offset, world.content.ride_tuning.levels[world.rules.level].top_speed);
    }

    // The rest is in tables by the racer's number.
    const auto exchange_at = [&](u32 address, auto exchange_it) {
        Exchange part(*this, x.way(), address);
        exchange_it(part);
        for (const Difference& difference : part.differences) {
            x.report(difference.member.c_str(), -1, difference.original, difference.ours);
        }
    };
    exchange_at(m_riders.stuck_checks + 2 * number, [&](Exchange& part) { part(Member<s16>{0, "stuck_checks"}, state.stuck_checks); });
    exchange_at(m_riders.smooth_speed + 4 * number, [&](Exchange& part) { part(Member<f32>{0, "smooth_speed"}, state.smooth_speed); });
    exchange_at(m_riders.smooth_accel + 8 * number, [&](Exchange& part) {
        part(Member<f32>{0, "smooth_accel.x"}, state.smooth_accel.x);
        part(Member<f32>{4, "smooth_accel.y"}, state.smooth_accel.y);
    });
    const u32 next = m_riders.next_obstacle + 4 * number;
    if (x.way() == Way::WRITE) {
        cpu.write32(next, m_obstacles.empty() ? 0 : m_obstacles.at(state.next_obstacle));
    } else {
        const auto found = std::ranges::find(m_obstacles, cpu.read32(next));
        const std::uint32_t original = found == m_obstacles.end() ? 0 : static_cast<std::uint32_t>(found - m_obstacles.begin());
        if (x.way() == Way::READ) {
            state.next_obstacle = original;
        } else if (x.way() == Way::COMPARE && original != state.next_obstacle) {
            x.report("next_obstacle", -1, std::to_string(original), std::to_string(state.next_obstacle));
        }
    }
    if (x.way() == Way::READ) {
        state.is_ready = true;
        state.number = static_cast<int>(number) - static_cast<int>(cpu.read32(m_standing.player_count));
    }
}

void GameMemory::exchangeStanding(Exchange& x, RaceCopy& copy) {
    using Way = Exchange::Way;
    Cpu& cpu = m_console.cpu;
    World& world = copy.world;
    RaceState& race = world.race;
    // `name` gives the words for a report: there is time for that only if something differs.
    const auto exchange_at = [&](u32 address, auto name, auto exchange_it) {
        Exchange part(*this, x.way(), address);
        exchange_it(part);
        for (Difference& difference : part.differences) {
            difference.member = name() + difference.member;
            x.differences.push_back(std::move(difference));
        }
    };
    const auto exchange_number = [&]<typename Stored>(u32 address, Member<Stored> member, auto& ours) {
        exchange_at(address, [] { return std::string("the race's "); }, [&](Exchange& part) { part(member, ours); });
    };
    if (x.way() == Way::READ) {
        const u32 track = cpu.read32(m_standing.track_index);
        if (track != copy.m_track) {
            copy.m_track = track;
            world.track = baseId(AssetKind::TRACK, static_cast<int>(track));
        }
        race.order.resize(cpu.read32(m_standing.racer_count));
        readObstacles(copy);
    }
    for (auto [id, rider] : world.riders) {
        const u32 racer = racerAddress(static_cast<int>(id.index));
        if (id.index >= race.order.size() || cpu.read32(racer + at::Racer::info.offset) == 0) {
            rider.info = {};
            rider.control = RiderControl::COMPUTER;
            rider.cpu = {};
            continue;
        }
        const auto name = [&](const char* part) { return [number = id.index, part] { return std::format("racer {} {}", number, part); }; };
        exchange_at(cpu.read32(racer + at::Racer::info.offset), name("info "), [&](Exchange& part) { exchangeInfo(part, rider); });
        exchange_at(cpu.read32(racer + at::Racer::path.offset), name("path "), [&](Exchange& part) { exchangePathPos(part, rider.path); });
        exchange_at(cpu.read32(racer + at::Racer::status.offset), name("status "), [&](Exchange& part) {
            part(at::RacerStatus::node, rider.path.node);
            part(at::RacerStatus::offset, rider.path.road_offset);
            exchangeDeeds(part, rider.deeds);
        });
        exchange_at(racer, name(""), [&](Exchange& part) {
            part(at::Racer::race_time, rider.info.race_time);
            part(at::Racer::gang, rider.gang);
            const ControlsFilter original_filter = filterAt(cpu.read32(racer + at::Racer::filter_controls.offset));
            if (part.way() == Way::READ) {
                rider.controls_filter = original_filter;
            } else if (part.way() == Way::COMPARE && original_filter != rider.controls_filter) {
                part.report("filter_controls", -1, std::to_string(static_cast<int>(original_filter)), std::to_string(static_cast<int>(rider.controls_filter)));
            }
            part.part(at::Racer::events, [&] {
                u16 count = rider.info.is_cheater ? 1 : 0;
                part.item<u16>(at::RacerEvents::count, original::RACER_EVENT_SHORTCUT_LARGE, count);
                rider.info.is_cheater = count != 0;
                // The original counts blows and those run over each for itself.
                u16 run_over = part.way() == Way::WRITE ? 0 : cpu.read16(racer + at::Racer::events.offset + at::RacerEvents::count.offset + 2 * original::RACER_EVENT_PED_RUN_OVER);
                part.item<u16>(at::RacerEvents::count, original::RACER_EVENT_PED_RUN_OVER, run_over);
                int struck = rider.people_hit - run_over;
                part.item<u16>(at::RacerEvents::count, original::RACER_EVENT_PED_HIT, struck);
                rider.people_hit = struck + run_over;
            });
        });
        exchange_at(racer, name(""), [&](Exchange& part) {
            part(at::Racer::gang, rider.gang);
            exchangeCharacter(part, world, rider, racer);
        });
        if (rider.control == RiderControl::COMPUTER) {
            exchange_at(cpu.read32(racer + at::Racer::cpu.offset), name("cpu "), [&](Exchange& part) { exchangeCpu(part, world, rider, id.index); });
        } else if (x.way() == Way::READ) {
            rider.cpu = {};
        }
        // Only players on the screen have an arrow.
        if (rider.control == RiderControl::PLAYER && id.index < MAX_PLAYERS) {
            exchange_at(m_standing.way_angle + id.index * 4, name(""), [&](Exchange& part) { part(Member<f32>{0, "way_angle"}, rider.path.way_angle); });
        }
    }
    for (std::size_t i = 0; i < race.order.size(); i++) {
        const auto name = [i] { return std::format("order[{}] ", i); };
        exchange_at(m_standing.race_order + static_cast<u32>(i) * at::TrackPos::SIZE, name, [&](Exchange& part) {
            part.rider(at::TrackPos::racer, race.order[i].rider);
            part(at::TrackPos::dist, race.order[i].dist);
        });
    }
    exchange_at(m_standing.race, [] { return std::string("the race's "); }, [&](Exchange& part) {
        using namespace at::RaceState;
        part(front, race.front);
        part(leader, race.leader);
        part(mean_player, race.mean_player);
        part(at::RaceState::time, race.time);
        part(over_time, race.over_time);
        part(is_over, race.is_over);
        // Ours are counted when they are needed.
        if (part.way() != Way::READ) {
            int players = playersLeft(world);
            int racers = racersLeft(world);
            int in_goal = finishedCount(world);
            part(players_left, players);
            part(racers_left, racers);
            part(finished, in_goal);
        }
    });
    // Whoever has that place by points; the order itself is all that the original keeps.
    std::vector<RiderId> by_score(race.order.size());
    for (const TrackPos& place : race.order) {
        const Rider* const rider = world.riders.find(place.rider);
        if (rider != nullptr && rider->score_place >= 0 && static_cast<std::size_t>(rider->score_place) < by_score.size()) {
            by_score[static_cast<std::size_t>(rider->score_place)] = place.rider;
        }
    }
    for (std::size_t i = 0; i < by_score.size(); i++) {
        exchange_at(m_standing.score_order + static_cast<u32>(i) * at::ScorePos::SIZE, [i] { return std::format("score_order[{}] ", i); }, [&](Exchange& part) {
            part.rider(at::ScorePos::racer, by_score[i]);
            if (Rider* const rider = world.riders.find(by_score[i]); rider != nullptr && part.way() == Way::READ) {
                rider->score_place = static_cast<int>(i);
            }
        });
    }
    exchange_at(m_standing.score_order, [] { return std::string("the race's best "); }, [&](Exchange& part) { part(at::ScorePos::score, race.best_score); });
    exchange_number(m_standing.clock, Member<f32>{0, "g_clock"}, race.clock);
    exchange_number(m_standing.last_finish_time, Member<f32>{0, "g_last_finish_time"}, race.last_finish_time);
    exchange_number(m_standing.can_put_back, Member<u16>{0, "g_can_put_back"}, race.can_put_back);
    if (x.way() == Way::WRITE) {
        // What a variation of the mode or of who is a player means.
        cpu.write32(m_standing.player_count, static_cast<u32>(playerCount(world)));
        for (u32 i = 0; i < MAX_PLAYERS; i++) {
            const ::Rider* const rider = world.riders.find({i, 1});
            cpu.write32(racerAddress(static_cast<int>(i)) + at::Racer::view.offset, rider != nullptr && rider->control == RiderControl::PLAYER ? i : ~0u);
        }
        const GameMode mode = world.rules.mode;
        const u32 state = m_standing.race;
        cpu.write16(state + at::RaceState::is_circuit.offset, isCircuit(mode));
        cpu.write16(state + at::RaceState::has_finish.offset, hasFinish(mode));
        cpu.write16(state + at::RaceState::has_score.offset, hasScore(mode));
        const TrackKind* const track = world.content.tracks.find(world.track);
        if (track != nullptr && track->path) {
            cpu.write32(state + at::RaceState::laps.offset, static_cast<u32>(lapsAfterFirst(*track->path, mode)));
            cpu.writeFloat(state + at::RaceState::finish_dist.offset, finishDist(*track->path, mode));
        }
        return;
    }
    const u32 state = cpu.read32(m_standing.state);
    const bool ends_phase = cpu.read32(m_standing.state_next) != state;
    if (x.way() == Way::READ) {
        race.is_set_up = true;
        race.ends_phase = ends_phase;
        race.phase = state == original::GAME_STATE_SINGLE_COUNTDOWN ? RacePhase::COUNTDOWN : state == original::GAME_STATE_SINGLE_RACE ? RacePhase::RACING : RacePhase::OVER;
    } else if (ends_phase != race.ends_phase) {
        x.report("the end of the phase", -1, text(ends_phase), text(race.ends_phase));
    }
}

// Written only when a variation moved them: one can't be added that way.
void GameMemory::exchangePickups(Exchange& x, RaceState& race) {
    Cpu& cpu = m_console.cpu;
    std::vector<PickupPlace> original;
    std::vector<u32> places;
    for (u32 inst = cpu.read32(m_object_insts); inst != 0; inst = cpu.read32(inst + at::Inst::next.offset)) {
        if (cpu.read32(inst + at::Inst::type.offset) == original::INST_TYPE_PICKUP) {
            places.push_back(cpu.read32(inst + at::Inst::owner.offset) + at::Link::pos.offset);
            original.push_back({static_cast<PickupKind>(cpu.read32(inst + at::Inst::index.offset)), load<Vec3f>(cpu, places.back())});
        }
    }
    if (x.way() == Exchange::Way::READ) {
        race.pickups = original;
        race.most_pickups = static_cast<int>(cpu.read32(m_most_pickups));
        return;
    }
    if (original.size() != race.pickups.size()) {
        if (x.way() == Exchange::Way::COMPARE) {
            x.report("the number of pickups", -1, std::to_string(original.size()), std::to_string(race.pickups.size()));
        }
        return;
    }
    for (std::size_t i = 0; i < original.size(); i++) {
        const PickupPlace& ours = race.pickups[i];
        if (x.way() == Exchange::Way::WRITE) {
            store(cpu, places[i], ours.position);
        } else if (ours.kind != original[i].kind || !isSame(ours.position, original[i].position)) {
            x.report("pickup", static_cast<int>(i), std::format("kind {} at {}", static_cast<int>(original[i].kind), text(original[i].position)),
                     std::format("kind {} at {}", static_cast<int>(ours.kind), text(ours.position)));
        }
    }
}

// Ours has no number of times: the original's is 1000, more than any race needs.
void GameMemory::exchangePlans(Exchange& x, World& world) {
    const auto exchange_plan = [&](u32 address, const char* name, SpawnPlan& plan) {
        if (load<f32>(m_console.cpu, address + at::RepeatEvent::step.offset) == 0 && x.way() != Exchange::Way::WRITE) {
            if (x.way() == Exchange::Way::READ) {
                plan = {};  // none, or not planned yet
            }
            if (plan.step == 0) {
                return;
            }
        }
        Exchange part(*this, x.way(), address, name);
        part(at::RepeatEvent::step, plan.step);
        part(Member<f32>{at::RepeatEvent::event.offset, "next"}, plan.next);
        x.differences.insert(x.differences.end(), part.differences.begin(), part.differences.end());
    };
    RaceState& race = world.race;
    exchange_plan(m_traffic.pickup_plan, "the plan for pickups ", race.pickup_plan);
    exchange_plan(m_traffic.police_plan, "the plan for the police ", race.police_plan);
    exchange_plan(m_traffic.people_plan, "the plan for people ", race.people_plan);
    exchange_plan(m_traffic.vehicle_plan, "the plan for vehicles ", race.vehicle_plan);
    if (race.vehicle_plan.step == 0 && x.way() == Exchange::Way::COMPARE) {
        return;  // then the original doesn't set the share
    }
    Exchange share(*this, x.way(), m_traffic.police_share, "the share of police cars");
    share(Member<f32>{0, ""}, race.police_car_share);
    x.differences.insert(x.differences.end(), share.differences.begin(), share.differences.end());
}

// --- The traffic ---

std::vector<u32> GameMemory::ownersOf(u32 insts) const {
    Cpu& cpu = m_console.cpu;
    std::vector<u32> all;
    for (u32 inst = cpu.read32(insts); inst != 0; inst = cpu.read32(inst + at::Inst::next.offset)) {
        all.push_back(cpu.read32(inst + at::Inst::owner.offset));
    }
    return all;
}

namespace {

// Of ours the one with the same number.
template <typename T>
Id<T> sameOf(Cpu& cpu, const std::vector<u32>& addresses, const SlotList<T>& list, u32 address, u32 number_offset) {
    if (std::ranges::find(addresses, address) != addresses.end()) {
        const auto number = static_cast<int>(cpu.read32(address + number_offset));
        for (const auto [id, thing] : list) {
            if (thing.number == number) {
                return id;
            }
        }
    }
    return {};
}

template <typename T>
u32 addressOf(Cpu& cpu, const std::vector<u32>& addresses, const T* thing, u32 number_offset) {
    for (const u32 address : thing != nullptr ? addresses : std::vector<u32>()) {
        if (static_cast<int>(cpu.read32(address + number_offset)) == thing->number) {
            return address;
        }
    }
    return 0;
}

}  // namespace

VehicleId GameMemory::vehicleAt(const World& world, u32 address) const {
    return sameOf(m_console.cpu, vehicleAddresses(), world.vehicles, address, at::Traffic::number.offset);
}
u32 GameMemory::vehicleAddress(const World& world, VehicleId id) const {
    return addressOf(m_console.cpu, vehicleAddresses(), world.vehicles.find(id), at::Traffic::number.offset);
}
PersonId GameMemory::personAt(const World& world, u32 address) const {
    return sameOf(m_console.cpu, personAddresses(), world.people, address, at::Prop::number.offset);
}
u32 GameMemory::personAddress(const World& world, PersonId id) const {
    return addressOf(m_console.cpu, personAddresses(), world.people.find(id), at::Prop::number.offset);
}

// As exchangeTraffic: those whom nothing can hit any more only wait until they are out of sight, and ours are gone. Which
// skin somebody has shows only in the model.
void GameMemory::exchangePeople(Exchange& x, World& world) {
    using Way = Exchange::Way;
    Cpu& cpu = m_console.cpu;
    Exchange spawned(*this, x.way(), m_people.spawned, "the people spawned");
    spawned(Member<s32>{0, ""}, world.race.people_spawned);
    x.differences.insert(x.differences.end(), spawned.differences.begin(), spawned.differences.end());
    // The only events by the first racer are those that bring the people at the finish of a ped hunt.
    const bool is_racing = cpu.read32(m_standing.state) != static_cast<u32>(original::GAME_STATE_SINGLE_COUNTDOWN);
    const bool has_come = is_racing && cpu.read32(m_people.finish_events) == 0;
    if (x.way() == Way::READ) {
        world.people = {};
        world.race.has_finish_people = has_come;
    } else if (x.way() == Way::COMPARE && world.rules.mode == GameMode::PED_HUNT && world.race.has_finish_people != has_come) {
        x.report("the people at the finish", -1, has_come ? "came" : "not yet", world.race.has_finish_people ? "came" : "not yet");
    }
    std::size_t count = 0;
    for (const u32 address : personAddresses()) {
        if (cpu.read16(address + at::Prop::can_be_hit.offset) == 0) {
            continue;
        }
        const std::uint32_t number = cpu.read32(address + at::Prop::number.offset);
        if (x.way() == Way::READ) {
            Person person;
            person.number = static_cast<int>(number);
            world.people.put({static_cast<std::uint32_t>(count), number + 1}, person);
        }
        count++;
        Person* const ours = world.people.find(personAt(world, address));
        if (ours == nullptr) {
            if (x.way() == Way::COMPARE) {
                x.report("person", static_cast<int>(number), "there", "gone");
            }
            continue;
        }
        Exchange part(*this, x.way(), address, x.way() == Way::COMPARE ? std::format("person {} ", number) : "");
        exchangePerson(part, *ours);
        x.differences.insert(x.differences.end(), part.differences.begin(), part.differences.end());
    }
    if (x.way() == Way::COMPARE && count != world.people.size()) {
        x.report("the number of people", -1, std::to_string(count), std::to_string(world.people.size()));
    }
}

// Written only where both have the same vehicles: a variation can't add one that way. The original keeps a vehicle that has
// stopped driving until its model is out of sight, ours is gone at once; so only those that drive are compared.
void GameMemory::exchangeTraffic(Exchange& x, World& world) {
    using Way = Exchange::Way;
    Cpu& cpu = m_console.cpu;
    RaceState& race = world.race;
    const auto exchange_number = [&](u32 address, const char* name, int& ours) {
        Exchange part(*this, x.way(), address, name);
        part(Member<s32>{0, ""}, ours);
        x.differences.insert(x.differences.end(), part.differences.begin(), part.differences.end());
    };
    exchange_number(m_traffic.spawned, "the vehicles spawned", race.vehicles_spawned);
    // Which of our models it is shows only in the Inst.
    const auto model_at = [&](u32 inst) { return baseId(AssetKind::MODEL, static_cast<int>(cpu.read32(inst + at::Inst::index.offset))); };
    const auto model_of = [&](int object_kind) -> const TextId& { return m_game.map.object_kinds[static_cast<std::size_t>(object_kind)].model; };
    if (x.way() == Way::READ) {
        world.vehicles = {};
    }
    std::size_t count = 0;
    for (u32 inst = cpu.read32(m_traffic.insts); inst != 0; inst = cpu.read32(inst + at::Inst::next.offset)) {
        count++;
        const u32 address = cpu.read32(inst + at::Inst::owner.offset);
        const std::uint32_t number = cpu.read32(address + at::Traffic::number.offset);
        if (x.way() == Way::READ) {
            Vehicle vehicle;
            for (const VehicleModel& model : world.content.vehicles) {
                if (model_of(model.object_kind) == model_at(inst)) {
                    vehicle.object_kind = model.object_kind;
                    break;
                }
            }
            world.vehicles.put({static_cast<std::uint32_t>(count) - 1, number + 1}, vehicle);
            Exchange part(*this, x.way(), address);
            exchangeVehicle(part, *world.vehicles.find({static_cast<std::uint32_t>(count) - 1, number + 1}));
            continue;
        }
        Vehicle* const ours = world.vehicles.find(vehicleAt(world, address));
        const bool is_driving = cpu.read16(address + at::Traffic::is_driving.offset) != 0;
        if (x.way() == Way::COMPARE && !is_driving && (ours == nullptr || !ours->is_driving)) {
            count--;
            continue;
        }
        if (ours == nullptr) {
            if (x.way() == Way::COMPARE) {
                x.report("vehicle", static_cast<int>(number), "there", "gone");
            }
            continue;
        }
        Exchange part(*this, x.way(), address, x.way() == Way::COMPARE ? std::format("vehicle {} ", number) : "");
        exchangeVehicle(part, *ours);
        if (x.way() == Way::COMPARE && !(model_of(ours->object_kind) == model_at(inst))) {
            part.report("model", -1, model_at(inst).text(), model_of(ours->object_kind).text());
        }
        x.differences.insert(x.differences.end(), part.differences.begin(), part.differences.end());
    }
    const u32 in_order = cpu.read32(m_traffic.count);
    const auto original_at = [&](std::size_t i) { return cpu.read32(m_traffic.order + 4 * static_cast<u32>(i)); };
    if (x.way() == Way::READ) {
        race.traffic.clear();
        for (u32 i = 0; i < in_order; i++) {
            race.traffic.push_back(vehicleAt(world, original_at(i)));
        }
    } else if (x.way() == Way::WRITE) {
        for (std::size_t i = 0; i < race.traffic.size() && i < in_order; i++) {
            cpu.write32(m_traffic.order + 4 * static_cast<u32>(i), vehicleAddress(world, race.traffic[i]));
        }
    } else {
        std::string original, ours;
        for (u32 i = 0; i < in_order; i++) {
            const u32 address = original_at(i);
            if (address != 0 && cpu.read16(address + at::Traffic::is_driving.offset) != 0) {
                original += std::format("{} ", cpu.read32(address + at::Traffic::number.offset));
            }
            if (address != 0 && cpu.read32(address + at::Traffic::index.offset) != i) {
                original += "(wrongly numbered) ";
            }
        }
        for (std::size_t i = 0; i < race.traffic.size(); i++) {
            const Vehicle& vehicle = *world.vehicles.find(race.traffic[i]);
            ours += vehicle.is_driving ? std::format("{} ", vehicle.number) : "";
            ours += vehicle.order != static_cast<int>(i) ? "(wrongly numbered) " : "";
        }
        if (original != ours) {
            x.report("the order of the vehicles", -1, original, ours);
        }
        if (count != static_cast<std::size_t>(std::ranges::count_if(race.traffic, [&](VehicleId id) { return world.vehicles.find(id)->is_driving; }))) {
            x.report("the number of vehicles", -1, std::to_string(count), std::to_string(world.vehicles.size()));
        }
    }
}

void GameMemory::exchangeRace(Exchange& x, RaceCopy& copy) {
    Cpu& cpu = m_console.cpu;
    World& world = copy.world;
    const auto exchange_at = [&](u32 address, const std::string& name, auto exchange_it) {
        Exchange part(*this, x.way(), address, name);
        exchange_it(part);
        x.differences.insert(x.differences.end(), part.differences.begin(), part.differences.end());
    };
    exchange_at(m_rand_seed, "the random seed", [&](Exchange& part) { part(Member<u32>{0, ""}, world.random.seed); });
    exchange_at(m_speed_class, "the level", [&](Exchange& part) { part(Member<s32>{0, ""}, world.rules.level); });
    exchange_at(m_game_mode, "the mode", [&](Exchange& part) { part(Member<u32>{0, ""}, world.rules.mode); });
    exchange_at(m_state_time, "the time", [&](Exchange& part) { part(Member<f32>{0, ""}, world.phase_seconds); });
    exchange_at(m_state_frames, "the steps", [&](Exchange& part) { part(Member<u32>{0, ""}, world.phase_steps); });
    exchange_at(m_riders.frame_count, "the race's steps", [&](Exchange& part) { part(Member<u32>{0, ""}, world.step); });
    bool is_double = world.race.everybodys_power == PowerUp::DOUBLE_DAMAGE;
    bool is_quad = world.race.everybodys_power == PowerUp::QUAD_DAMAGE;
    exchange_at(m_damage_x2_all, "double damage for all", [&](Exchange& part) { part(Member<u16>{0, ""}, is_double); });
    exchange_at(m_damage_x4_all, "quad damage for all", [&](Exchange& part) { part(Member<u16>{0, ""}, is_quad); });
    if (x.way() == Exchange::Way::READ) {
        world.rules.police.per_km = load<f32>(cpu, m_traffic.race_setup + at::RaceSetup::cops_per_km.offset);
        world.rules.vehicles_per_km = load<f32>(cpu, m_traffic.race_setup + at::RaceSetup::traffic_per_km.offset);
        world.rules.people_per_km = load<f32>(cpu, m_traffic.race_setup + at::RaceSetup::peds_per_km.offset);
    }
    exchangePickups(x, world.race);
    exchangePlans(x, world);
    exchangePeople(x, world);
    exchangeTraffic(x, world);  // before the bikes, which may stand on a vehicle
    if (x.way() == Exchange::Way::READ) {
        world.race.everybodys_power = is_double ? PowerUp::DOUBLE_DAMAGE : is_quad ? PowerUp::QUAD_DAMAGE : PowerUp::NONE;
    }
    for (auto [id, rider] : world.riders) {
        const u32 racer = racerAddress(static_cast<int>(id.index));
        const u32 bike = cpu.read32(racer + at::Racer::bike.offset);
        const u32 body = cpu.read32(racer + at::Racer::rider.offset);
        if (bike == 0 || body == 0) {
            rider.is_active = false;
            continue;
        }
        exchange_at(racer, "a racer's ", [&](Exchange& part) {
            part(at::Racer::is_cpu, rider.control);
            part(at::Racer::active, rider.is_active);
        });
        const int racer_number = static_cast<int>(id.index);
        if (isKnownSame(copy, racer_number, bike, body)) {
            continue;
        }
        const std::size_t differences = x.differences.size();
        if (x.way() == Exchange::Way::READ) {
            rider.bike = bikeId(static_cast<int>(cpu.read32(bike + at::Bike::kind.offset)));
        }
        exchange_at(bike, x.way() == Exchange::Way::COMPARE ? std::format("racer {} bike ", id.index) : "", [&](Exchange& part) { exchangeBike(part, world, rider.machine); });
        exchange_at(body, x.way() == Exchange::Way::COMPARE ? std::format("racer {} rider ", id.index) : "", [&](Exchange& part) { exchangeRiderBody(part, rider.body, m_attack_moves); });
        if (x.differences.size() == differences) {
            setKnownSame(copy, racer_number, bike, body);
        }
    }
    exchangeStanding(x, copy);
}

void GameMemory::read(RaceCopy& copy) {
    map();
    if (copy.m_map_version != m_map_version) {
        // The triangles of the ground lie elsewhere now.
        copy.m_map_version = m_map_version;
        for (RaceCopy::Known& known : copy.m_known) {
            known.is_same = false;
        }
    }
    Exchange exchange(*this, Exchange::Way::READ, 0);
    exchangeRace(exchange, copy);
    readPlacedObjects(copy.world);
}

void GameMemory::write(RaceCopy& copy) {
    Exchange exchange(*this, Exchange::Way::WRITE, 0);
    exchangeRace(exchange, copy);
}

std::vector<Difference> GameMemory::compare(RaceCopy& copy) {
    Exchange exchange(*this, Exchange::Way::COMPARE, 0);
    exchangeRace(exchange, copy);
    return exchange.differences;
}

void GameMemory::readBody(u32 address, Body& body) {
    Exchange exchange(*this, Exchange::Way::READ, address);
    exchangeBody(exchange, body);
}

void GameMemory::writeBody(u32 address, Body& body) {
    Exchange exchange(*this, Exchange::Way::WRITE, address);
    exchangeBody(exchange, body);
}

std::vector<Difference> GameMemory::compareBody(u32 address, Body& body, const std::string& name) {
    Exchange exchange(*this, Exchange::Way::COMPARE, address, name);
    exchangeBody(exchange, body);
    return exchange.differences;
}

void GameMemory::readPoint(u32 address, GroundPoint& point) {
    Exchange exchange(*this, Exchange::Way::READ, address);
    exchangePoint(exchange, point);
}

void GameMemory::writePoint(u32 address, GroundPoint& point) {
    Exchange exchange(*this, Exchange::Way::WRITE, address);
    exchangePoint(exchange, point);
}

std::vector<Difference> GameMemory::comparePoint(u32 address, GroundPoint& point, const std::string& name) {
    Exchange exchange(*this, Exchange::Way::COMPARE, address, name);
    exchangePoint(exchange, point);
    return exchange.differences;
}

// --- The ground ---

// A cell's scenery is there without the cell and the other way round; without it, its lists are empty.
void GameMemory::findScenery() {
    Cpu& cpu = m_console.cpu;
    const u32 cells = cpu.read32(m_scenery_cells);
    for (std::size_t i = 0; cells != 0 && i < m_scenery_data.size(); i++) {
        const u32 data = cpu.read32(cells + static_cast<u32>(i) * at::SceneryCell::SIZE + at::SceneryCell::data.offset);
        if ((data != 0) != (m_scenery_data[i] != 0)) {
            std::vector<CellSquare>& squares = m_map.cells[i].squares;
            for (std::size_t j = 0; j < squares.size(); j++) {
                squares[j].scenery = data != 0 ? m_game.map.cells[i].squares[j].scenery : ListPart();
            }
        }
        m_scenery_data[i] = data;
    }
}

void GameMemory::readPlacedObjects(World& world) {
    Cpu& cpu = m_console.cpu;
    world.placed_objects.clear();
    for (u32 inst = cpu.read32(m_object_insts); inst != 0; inst = cpu.read32(inst + at::Inst::next.offset)) {
        const u32 link = cpu.read32(inst + at::Inst::owner.offset);
        if (cpu.read32(inst + at::Inst::type.offset) != original::INST_TYPE_SIGN || link == 0) {
            continue;
        }
        const u32 xform = cpu.read32(cpu.read32(inst + at::Inst::model.offset) + at::Node::xform.offset);
        world.placed_objects.push_back({.kind = static_cast<int>(cpu.read32(inst + at::Inst::index.offset)),
                                        .position = load<Vec3f>(cpu, link + at::Link::pos.offset),
                                        .rotation = xform == 0 ? Quat() : load<Quat>(cpu, xform + at::Xform::rot.offset)});
    }
}

bool GameMemory::isCellLoaded(std::size_t cell) const {
    const u32 cells = m_console.cpu.read32(m_grid_cells);
    return cells != 0 && m_console.cpu.read8(cells + static_cast<u32>(cell) * at::GridCell::SIZE + at::GridCell::type.offset) == original::LOAD_STATE_LOADED;
}

const WorldMap& GameMemory::map() {
    Cpu& cpu = m_console.cpu;
    findScenery();
    const u32 cells = cpu.read32(m_grid_cells);
    if (cells == 0 || !cpu.wasWritten(cells, static_cast<u32>(m_cell_data.size()) * at::GridCell::SIZE)) {
        return m_map;
    }
    for (std::size_t i = 0; i < m_cell_data.size(); i++) {
        const u32 cell = cells + static_cast<u32>(i) * at::GridCell::SIZE;
        const bool is_loaded = cpu.read8(cell + at::GridCell::type.offset) == original::LOAD_STATE_LOADED;
        const u32 data = is_loaded ? cpu.read32(cell + at::GridCell::data.offset) : 0;
        if (data != m_cell_data[i]) {
            m_map_version++;
            m_cell_data[i] = data;
            m_map.cells[i].exists = data != 0 && m_game.map.cells[i].exists;
            if (data != 0) {
                addCorners(static_cast<int>(i), data);
            }
        }
    }
    return m_map;
}

// Notes where each corner of a cell lies in RAM. Our map numbers them in the order of the cell's file.
void GameMemory::addCorners(int cell_number, u32 data) {
    constexpr u32 PART_REF_SIZE = 12;
    constexpr u32 PART_MESH_COUNT = 0xC;  // of all meshes; GridPart.count leaves out those that are only for the physics
    constexpr u32 MESH_VERTEX_COUNT = 2;
    constexpr u32 MESH_SIZE = 4;
    constexpr u32 MESH_VERTICES = 8;
    constexpr u32 VERTEX_SIZE = 16;
    Cpu& cpu = m_console.cpu;
    const std::vector<GroundCorner>& corners = m_game.map.cells[cell_number].ground_corners;
    std::uint32_t number = 0;
    for (u32 i = 0; i < cpu.read16(data + at::GridCellData::part_count.offset); i++) {
        const u32 ref = data + at::GridCellData::parts.offset + i * PART_REF_SIZE;
        const u32 part = ref + cpu.read32(ref);
        u32 mesh = part + at::GridPart::meshes.offset;
        for (u32 j = 0; j < cpu.read16(part + PART_MESH_COUNT); j++) {
            for (u32 k = 0; k < cpu.read16(mesh + MESH_VERTEX_COUNT); k++, number++) {
                const u32 vertex = mesh + MESH_VERTICES + k * VERTEX_SIZE;
                if (number >= corners.size() || corners[number].x != static_cast<s16>(cpu.read16(vertex)) ||
                    corners[number].y != static_cast<s16>(cpu.read16(vertex + 2)) || corners[number].z != static_cast<s16>(cpu.read16(vertex + 4))) {
                    throw Fault(std::format("corner {} of cell {} isn't the same in our map", number, cell_number));
                }
                m_corners[(vertex & (Cpu::RAM_SIZE - 1)) / 8] = {cell_number, number, data};
            }
            mesh += cpu.read16(mesh + MESH_SIZE);
        }
    }
    if (number != corners.size()) {
        throw Fault(std::format("cell {} has {} corners, in our map {}", cell_number, number, corners.size()));
    }
}

GroundTriangle GameMemory::triangleAt(u32 address) {
    Cpu& cpu = m_console.cpu;
    GroundTriangle triangle;
    if (cpu.read32(address) == 0) {
        return triangle;
    }
    for (u32 i = 0; i < 3; i++) {
        const Corner corner = m_corners[(cpu.read32(address + 4 * i) & (Cpu::RAM_SIZE - 1)) / 8];
        if (corner.cell == GroundTriangle::NO_CELL || m_cell_data[corner.cell] != corner.data) {
            return {};
        }
        triangle.cell = corner.cell;
        triangle.corners[i] = corner.number;
    }
    return triangle;
}
