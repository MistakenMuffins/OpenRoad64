#include "game/things/taken_things.hpp"

#include <algorithm>

#include "assets/world_map.hpp"

ObjectId takeThing(World& world, std::uint32_t number) {
    const auto place = std::ranges::lower_bound(world.taken_things, number);
    if (!world.content.things || number >= world.content.things->standing.size() || (place != world.taken_things.end() && *place == number)) {
        return {};
    }
    world.taken_things.insert(place, number);
    const StandingThing& thing = world.content.things->standing[number];
    const ObjectId id = addObject(world, thing.kind, thing.position, 0);
    MovingObject& object = *world.objects.find(id);
    object.turn = object.turn_next = thing.rotation;
    object.scale = thing.scale.x;
    object.taken_thing = number;
    object.lights = world.signals.rulesOf(number);
    world.signals.setRules(number, {});
    return id;
}

bool putThingBack(World& world, ObjectId id) {
    const MovingObject* const object = world.objects.find(id);
    if (object == nullptr || object->taken_thing == NO_THING) {
        return false;
    }
    std::erase(world.taken_things, object->taken_thing);
    world.signals.setRules(object->taken_thing, object->lights);
    removeObject(world, id);
    return true;
}

// It may be in the lists of several squares and cells, but nothing else of that kind stands in the same place.
bool isTakenItem(const World& world, const SceneryItem& item) {
    return std::ranges::any_of(world.taken_things, [&](std::uint32_t number) {
        const StandingThing& thing = world.content.things->standing[number];
        const Vec3f& place = thing.position;
        return thing.kind == item.kind && place.x == item.position.x && place.y == item.position.y && place.z == item.position.z;
    });
}
