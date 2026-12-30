#include "mods/lua_lights.hpp"

#include <algorithm>

#include "mods/lua_enum.hpp"

namespace {

bool isNil(const sol::object& value) { return value.get_type() == sol::type::lua_nil; }

LightKinds readKinds(const Args& args, int number) { return isNil(args[number]) ? ALL_LAMPS : lightBit(toEnum<LightKind>(args.call(), args[number])); }

}  // namespace

LightOrder readLights(const Args& args, int first) {
    if (args.count() != first + 2) {
        args.expectCount(first + 1);
    }
    const sol::object on = args[first];
    return {isNil(on) ? std::nullopt : std::optional(toBool(args.call(), "true, false or nil", on)), readKinds(args, first + 1)};
}

int setLights(const Args& args, LightRules& rules) {
    const LightOrder order = readLights(args);
    rules.set(order.kinds, order.is_on);
    return 0;
}

int giveLights(const Args& args, LightKinds lit, int first) {
    if (args.count() != first + 1) {
        args.expectCount(first);
    }
    return giveBack(args, (lit & readKinds(args, first)) != 0);
}

sol::table lightForLua(ScriptState& state, const PlacedLight& placed) {
    constexpr int STEPS_PER_LIGHT = 100;  // for its tables
    state.sandbox.useSteps(STEPS_PER_LIGHT);
    sol::state_view lua = state.sandbox.lua();
    const ObjectLight& light = placed.light;
    const LightColor color = colorOf(light);
    sol::table table = lua.create_table_with("kind", enumToText(light.kind), "x", placed.place.x, "y", placed.place.y, "z", placed.place.z, "on", placed.is_on, "glow", light.glow, "halo", light.halo,
                                             "intensity", light.kind == LightKind::GLOW ? 0 : light.intensity, "color",
                                             lua.create_table_with("red", color.red / 255.0f, "green", color.green / 255.0f, "blue", color.blue / 255.0f));
    if (RR_vec3Dot(placed.direction, placed.direction) > 0) {
        table["direction"] = lua.create_table_with("x", placed.direction.x, "y", placed.direction.y, "z", placed.direction.z);
    }
    if (light.kind == LightKind::SPOT) {
        table["reach"] = light.reach > 0 ? light.reach : USUAL_SPOT_REACH;
        table["angle"] = light.angle > 0 ? light.angle : USUAL_SPOT_ANGLE;
    }
    return table;
}

sol::table lightsForLua(ScriptState& state, std::span<const PlacedLight> lights) {
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(lights.size()));
    std::ranges::for_each(lights, [&](const PlacedLight& light) { list.add(lightForLua(state, light)); });
    return list;
}
