#include "mods/lua_args.hpp"

#include <cfloat>

std::string describe(lua_State* lua, int index) {
    const std::string text = luaToText(lua, index).substr(0, 60);
    switch (lua_type(lua, index)) {
    case LUA_TNONE:
    case LUA_TNIL: return "nil";
    case LUA_TNUMBER: return "number " + text;
    case LUA_TSTRING: return "'" + text + "'";
    default: return text;
    }
}

std::string describe(const sol::object& object) {
    object.push();
    std::string text = describe(object.lua_state(), -1);
    lua_pop(object.lua_state(), 1);
    return text;
}

float toFloat(const CallName& call, const char* what, const sol::object& value) {
    const double number = value.get_type() == sol::type::number ? value.as<double>() : NAN;
    if (!(std::abs(number) <= FLT_MAX)) {  // also false for "not a number", which would spread through the race
        fail("{} needs {}, got {}", call.text(), what, describe(value));
    }
    return static_cast<float>(number);
}

std::string toText(const CallName& call, const char* what, const sol::object& value) {
    if (value.get_type() != sol::type::string) {
        fail("{} needs {}, got {}", call.text(), what, describe(value));
    }
    return value.as<std::string>();
}

TextId toId(const CallName& call, const char* what, const sol::object& value) {
    const std::string text = toText(call, what, value);
    const std::optional<TextId> id = TextId::parse(text);
    if (!id) {
        fail("{} needs {} such as 'my_mod:name', got {}", call.text(), what, describe(value));
    }
    return *id;
}

bool toBool(const CallName& call, const char* what, const sol::object& value) {
    if (value.get_type() != sol::type::boolean) {
        fail("{} needs {}, got {}", call.text(), what, describe(value));
    }
    return value.as<bool>();
}

void expectFunction(const CallName& call, const sol::object& value) {
    if (value.get_type() != sol::type::function) {
        fail("{} needs a function, got {}", call.text(), describe(value));
    }
}
