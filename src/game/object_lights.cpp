#include "game/object_lights.hpp"

#include <algorithm>

namespace {

void setBit(std::uint16_t& bits, LightKind kind, bool is_on) {
    bits = static_cast<std::uint16_t>(is_on ? bits | signalBit(kind) : bits & ~signalBit(kind));
}

}  // namespace

std::uint16_t Signals::onAt(std::uint32_t thing) const {
    const auto found = std::ranges::lower_bound(of_things, thing, {}, &OfThing::thing);
    return found != of_things.end() && found->thing == thing ? found->on : on;
}

void Signals::setAll(LightKind kind, bool is_on) {
    setBit(on, kind, is_on);
    for (OfThing& each : of_things) {
        setBit(each.on, kind, is_on);
    }
}

void Signals::setAt(std::uint32_t thing, LightKind kind, bool is_on) {
    auto found = std::ranges::lower_bound(of_things, thing, {}, &OfThing::thing);
    if (found == of_things.end() || found->thing != thing) {
        found = of_things.insert(found, {thing, on});
    }
    setBit(found->on, kind, is_on);
}
