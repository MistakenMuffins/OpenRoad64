#include "game/object_lights.hpp"

#include <algorithm>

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
