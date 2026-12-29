// People and vehicles in Lua: each is a table with functions of its own, as a rider is, and the same one every time. And who or
// what a script means when it names somebody to go for.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "game/race/track_path.hpp"
#include "game/riders/orders.hpp"
#include "mods/lua_api.hpp"

template <typename T>
std::uint64_t keyOf(Id<T> id) { return static_cast<std::uint64_t>(id.index) << 32 | id.generation; }
template <typename T>
Id<T> idOf(std::uint64_t key) { return {static_cast<std::uint32_t>(key >> 32), static_cast<std::uint32_t>(key)}; }

// `what` is its name in errors, such as "person". The list has to stay.
sol::object thingForLua(ScriptState& state, LuaThings& things, const char* what, std::uint64_t key, std::span<const ThingFunction> functions);
// 0 if it is none of these.
std::uint64_t thingFromLua(const LuaThings& things, const sol::object& given);

// Null if the race's track has none.
const TrackPath* pathOf(const World& world);
// The same, but also null if it is too short for a road.
const TrackPath* roadPathOf(const World& world);

constexpr float FARTHEST_FROM_ROAD = 100;  // metres: further away nobody is beside it

// Looks for what is nearest ahead of a rider on the road or its shoulders, where they can get to: give it one place after the other.
class SearchAhead {
public:
    SearchAhead(const World& world, const Rider& rider, float metres);
    // Whether this one is nearer than all before. Then the next ones are compared with it.
    bool isNearer(const Vec2f& pos);
    float ahead() const { return m_ahead; }        // metres along the road to the nearest one
    float toRight() const { return m_to_right; }   // of the rider's place on the road
    int lookedUp() const { return m_looked_up; }   // so many were near enough to look for their place on the road, which takes a while

private:
    const TrackPath* m_path;
    const Rider& m_rider;
    Vec2f m_own;
    float m_own_dist;
    float m_ahead, m_to_right = 0;
    int m_looked_up = 0;
};

// The rest of a function's options that say where to put something: `x` and `y`, and `heading` in degrees as in race.things. And how far.
constexpr float MOST_DEGREES = 3600;
float readCoordinate(const Options& options, const char* name);  // which has to be there
float toRadians(float degrees);
float toMetres(const CallName& call, const sol::object& given);

// Drops the tables of those that `is_there` doesn't know any more.
void forgetOldThings(LuaThings& things, const std::function<bool(std::uint64_t key)>& is_there);

// A rider, a person, a vehicle, or a place as { x =, y =, z = }. Anything else, and whoever has left the race, is an error.
Aim aimFromLua(const ScriptState& state, const CallName& call, const sol::object& given);
// Only a rider.
RiderId toRider(const ScriptState& state, const CallName& call, const sol::object& given);
// The other way round. nil for nobody.
sol::object aimForLua(ScriptState& state, const Aim& aim);
