#include "mods/lua_things.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

#include "game/cars/beside_road.hpp"
#include "game/core/angles.hpp"
#include "game/race/road_place.hpp"
#include "mods/lua_motion.hpp"
#include "mods/lua_people.hpp"
#include "mods/lua_vehicles.hpp"

namespace {

// Its upvalues are the state, the entry in the list, the key, the thing's name and the list of all tables of its kind.
int callThingFunction(lua_State* lua) {
    return runForLua(lua, [lua] {
        ScriptState& state = *static_cast<ScriptState*>(lua_touserdata(lua, lua_upvalueindex(1)));
        const auto& function = *static_cast<const ThingFunction*>(lua_touserdata(lua, lua_upvalueindex(2)));
        const auto key = static_cast<std::uint64_t>(lua_tointeger(lua, lua_upvalueindex(3)));
        const auto* const what = static_cast<const char*>(lua_touserdata(lua, lua_upvalueindex(4)));
        const auto& things = *static_cast<const LuaThings*>(lua_touserdata(lua, lua_upvalueindex(5)));
        const auto self = things.tables.find(key);
        return function.run(state, key, Args(lua, what, function.name, self != things.tables.end() ? self->second.pointer() : nullptr));
    });
}

}  // namespace

sol::object thingForLua(ScriptState& state, LuaThings& things, const char* what, std::uint64_t key, std::span<const ThingFunction> functions) {
    if (const auto found = things.tables.find(key); found != things.tables.end()) {
        return found->second;
    }
    sol::state_view lua = state.sandbox.lua();
    // Made when a script first asks for them, as most are never used.
    const sol::object missing = sol::make_object(lua, sol::as_function([&state, &things, what, key, functions](sol::table made, const sol::object& name) -> sol::object {
        const std::string wanted = name.get_type() == sol::type::string ? name.as<std::string>() : "";
        const auto function = std::ranges::find_if(functions, [&](const ThingFunction& each) { return wanted == each.name; });
        if (function == functions.end()) {
            fail("a {} has no {}", what, describe(name));
        }
        lua_State* const raw = made.lua_state();
        lua_pushlightuserdata(raw, &state);
        lua_pushlightuserdata(raw, const_cast<ThingFunction*>(&*function));
        lua_pushinteger(raw, static_cast<lua_Integer>(key));
        lua_pushlightuserdata(raw, const_cast<char*>(what));
        lua_pushlightuserdata(raw, &things);
        lua_pushcclosure(raw, callThingFunction, 5);
        const sol::object object(raw, -1);
        lua_pop(raw, 1);
        made.raw_set(wanted, object);
        return object;
    }));
    const sol::table table = strictTable(lua, what, lua.create_table(), missing);
    things.tables.emplace(key, table);
    things.keys.emplace(table.pointer(), key);
    return table;
}

std::uint64_t thingFromLua(const LuaThings& things, const sol::object& given) {
    if (given.get_type() != sol::type::table) {
        return 0;
    }
    const auto found = things.keys.find(given.pointer());
    return found != things.keys.end() ? found->second : 0;
}

void forgetOldThings(LuaThings& things, const std::function<bool(std::uint64_t key)>& is_there) {
    std::erase_if(things.tables, [&](const auto& entry) {
        if (is_there(entry.first)) {
            return false;
        }
        things.keys.erase(entry.second.pointer());
        return true;
    });
}

Aim aimFromLua(const ScriptState& state, const CallName& call, const sol::object& given) {
    const World& world = raceFor(state, call);
    Aim aim;
    if (const RiderId rider = riderFromLua(state, given)) {
        aim.kind = AimKind::RIDER;
        aim.rider = rider;
        if (world.riders.find(rider) == nullptr) {
            fail("{}: this rider is no longer in the race", call.text());
        }
    } else if (const std::uint64_t person = thingFromLua(state.people, given)) {
        aim.kind = AimKind::PERSON;
        aim.person = idOf<Person>(person);
        if (world.people.find(aim.person) == nullptr) {
            fail("{}: this person is no longer in the race", call.text());
        }
    } else if (const std::uint64_t vehicle = thingFromLua(state.vehicles, given)) {
        aim.kind = AimKind::VEHICLE;
        aim.vehicle = idOf<Vehicle>(vehicle);
        if (world.vehicles.find(aim.vehicle) == nullptr) {
            fail("{}: this vehicle is no longer in the race", call.text());
        }
    } else if (const std::uint64_t key = thingFromLua(state.objects, given)) {
        // Where it is now: nobody follows an object.
        const MovingObject* const object = world.objects.find(idOf<MovingObject>(key));
        if (object == nullptr) {
            fail("{}: this object is no longer in the race", call.text());
        }
        aim.kind = AimKind::PLACE;
        aim.place = object->pos;
    } else if (given.get_type() == sol::type::table && !given.as<sol::table>()[sol::metatable_key].valid()) {
        const Options options(call, given, {"x", "y", "z"});
        aim.kind = AimKind::PLACE;
        const auto read = [&](const char* name, float& value) {
            value = options.has(name) ? toFloat(options.placeOf(name), "a number", options.get(name)) : 0;
            if (!(std::abs(value) <= FARTHEST_ORDER)) {
                fail("{} must be from {} to {}, got {}", options.placeOf(name).text(), -FARTHEST_ORDER, FARTHEST_ORDER, value);
            }
        };
        read("x", aim.place.x);
        read("y", aim.place.y);
        read("z", aim.place.z);
    } else {
        fail("{} needs a rider, a person, a vehicle or a place like {{ x = 1, y = 2, z = 3 }}, got {}", call.text(), describe(given));
    }
    return aim;
}

RiderId toRider(const ScriptState& state, const CallName& call, const sol::object& given) {
    const Aim aim = aimFromLua(state, call, given);
    if (aim.kind != AimKind::RIDER) {
        fail("{} needs a rider, got {}", call.text(), describe(given));
    }
    return aim.rider;
}

sol::object aimForLua(ScriptState& state, const Aim& aim) {
    switch (aim.kind) {
        case AimKind::RIDER: return riderForLua(state, aim.rider);
        case AimKind::PERSON: return personForLua(state, aim.person);
        case AimKind::VEHICLE: return vehicleForLua(state, aim.vehicle);
        case AimKind::PLACE: return state.sandbox.lua().create_table_with("x", aim.place.x, "y", aim.place.y, "z", aim.place.z);
        case AimKind::NOTHING: break;
    }
    return sol::make_object(state.sandbox.lua(), sol::lua_nil);
}

// --- What is nearest ahead ---

const TrackPath* roadPathOf(const World& world) {
    const TrackPath* const path = racePathOf(world);
    return path != nullptr && path->nodeCount() >= 3 ? path : nullptr;
}

SearchAhead::SearchAhead(const World& world, const Rider& rider, float metres)
    : m_path(roadPathOf(world)), m_rider(rider), m_own(RR_vec3ToVec2(rider.machine.body.pos)), m_own_dist(std::clamp(rider.info.t, 0.0f, 1.0f) * rider.info.node_length), m_ahead(metres) {}

bool SearchAhead::isNearer(const Vec2f& pos) {
    constexpr float ARM = 1;                   // so far beyond the shoulder a blow still reaches
    // The road is never shorter than the straight way.
    if (m_path == nullptr || RR_vec2DistanceSq(pos, m_own) > (m_ahead + FARTHEST_FROM_ROAD) * (m_ahead + FARTHEST_FROM_ROAD)) {
        return false;
    }
    m_looked_up++;
    const std::optional<RoadPlace> place = findRoadPlace(*m_path, pos, m_rider.info.node, m_own_dist + m_ahead);
    if (!place || place->dist < m_own_dist || place->dist - m_own_dist > m_ahead) {
        return false;
    }
    const PathNode& road = m_path->nodes[static_cast<std::size_t>(place->node)];
    if (place->offset < -roadWidth(road.left_width) - innerShoulder(road.left_shoulder) - ARM || place->offset > roadWidth(road.right_width) + innerShoulder(road.right_shoulder) + ARM) {
        return false;
    }
    m_ahead = place->dist - m_own_dist;
    m_to_right = place->offset - m_rider.path.road_offset;
    return true;
}

// --- Options ---

float readCoordinate(const Options& options, const char* name) {
    if (!options.has(name)) {
        fail("{} needs a number, got nil", options.placeOf(name).text());
    }
    return options.number(name, -FARTHEST_ORDER, FARTHEST_ORDER);
}

int giveVector(const Args& args, const Vec3f& vec) {
    giveBack(args, vec.x);
    giveBack(args, vec.y);
    giveBack(args, vec.z);
    return 3;
}
Vec3f readVector(const Args& args, float most, float most_z) {
    args.expectCount(3);
    const auto read = [&](int number, float farthest) {
        const float value = toFloat(args.call(), "three numbers", args[number]);
        if (!(std::fabs(value) <= farthest)) {
            fail("{}: {} must be from {} to {}, got {}", args.call().text(), "xyz"[number], -farthest, farthest, value);
        }
        return value;
    };
    const float x = read(0, most), y = read(1, most);
    return {x, y, read(2, most_z)};
}
float readHeading(const Args& args) {
    const float degrees = args.number("a number of degrees");
    if (!(std::fabs(degrees) <= MOST_DEGREES)) {
        fail("{} must be from {} to {} degrees, got {}", args.call().text(), -MOST_DEGREES, MOST_DEGREES, degrees);
    }
    return toRadians(degrees);
}
float toRadians(float degrees) { return degrees * PI / 180; }

float toMetres(const CallName& call, const sol::object& given) {
    const float metres = toFloat(call, "a number of metres", given);
    if (!(metres >= 0 && metres <= FARTHEST_ORDER)) {
        fail("{} must be from 0 to {} metres, got {}", call.text(), FARTHEST_ORDER, metres);
    }
    return metres;
}
