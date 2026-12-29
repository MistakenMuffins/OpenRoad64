#include "mods/lua_lights.hpp"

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
