#include "game/object_lights.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"

LightColor colorOf(const ObjectLight& light) {
    if (!light.color.isUsual()) {
        return light.color;
    }
    switch (light.kind) {
        using enum LightKind;
        case HEAD: return {0xFF, 0xF0, 0xC8};
        case TAIL: return {0xFF, 0x1C, 0x14};
        case STREET: return {0xFF, 0xB4, 0x5A};
        case LANTERN:
        case GLOW:
        case SPOT: return {0xFF, 0xE6, 0xB4};
        case GREEN: return {0x34, 0xFF, 0x78};
        case AMBER:
        case WARNING:
        case ARROW: return {0xFF, 0x94, 0x20};
        case RED:
        case CROSSING_LEFT:
        case CROSSING_RIGHT:
        case BLINKER: break;
    }
    return {0xFF, 0x24, 0x14};
}

Vec3f turnLeft(const Vec3f& vector, float degrees) {
    const float angle = degrees * PI / 180;
    return {vector.x * std::cos(angle) - vector.y * std::sin(angle), vector.x * std::sin(angle) + vector.y * std::cos(angle), vector.z};
}

Vec3f directionOf(const ObjectLight& light) {
    if (light.kind == LightKind::SPOT) {
        return light.way;
    }
    if (light.kind == LightKind::HEAD) {
        return turnLeft({0.9703f, 0, -0.2419f}, light.turn);  // 14 degrees down, so that the beam ends on the road
    }
    if (light.kind == LightKind::TAIL) {
        return turnLeft({-0.8660f, 0, -0.5f}, light.turn);  // 30 degrees down
    }
    return isSignal(light.kind) ? turnLeft({0.9397f, 0, -0.3420f}, light.turn) : Vec3f{0, 0, -1};  // 20 degrees down
}

void LightRules::set(LightKinds kinds, std::optional<bool> is_on) {
    has_rule = static_cast<LightKinds>(is_on ? has_rule | kinds : has_rule & ~kinds);
    on = static_cast<LightKinds>(is_on.value_or(false) ? on | kinds : on & ~kinds);
}

LightRules Signals::rulesOf(std::uint32_t thing) const {
    const auto found = std::ranges::lower_bound(of_things, thing, {}, &OfThing::thing);
    return found != of_things.end() && found->thing == thing ? found->rules : LightRules();
}

void Signals::setAll(LightKind kind, bool is_on) {
    on = static_cast<LightKinds>(is_on ? on | lightBit(kind) : on & ~lightBit(kind));
    std::erase_if(of_things, [&](OfThing& each) {
        each.rules.set(lightBit(kind), std::nullopt);
        return each.rules == LightRules();
    });
}

void Signals::setAt(std::uint32_t thing, LightKinds kinds, std::optional<bool> is_on) {
    LightRules rules = rulesOf(thing);
    rules.set(kinds, is_on);
    setRules(thing, rules);
}

void Signals::setRules(std::uint32_t thing, const LightRules& rules) {
    const auto place = std::ranges::lower_bound(of_things, thing, {}, &OfThing::thing);
    const bool is_there = place != of_things.end() && place->thing == thing;
    if (is_there && rules == LightRules()) {
        of_things.erase(place);
    } else if (is_there) {
        place->rules = rules;
    } else if (!(rules == LightRules())) {
        of_things.insert(place, {thing, rules});
    }
}
