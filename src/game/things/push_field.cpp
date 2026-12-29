#include "game/things/push_field.hpp"

#include <algorithm>
#include <cmath>

#include "game/things/moving_object.hpp"
#include "game/physics/ride.hpp"
#include "game/world.hpp"

std::uint32_t addPushField(PushFields& fields, PushField field) {
    if (fields.all.size() >= MOST_PUSH_FIELDS) {
        return 0;
    }
    field.number = ++fields.last_number;
    fields.all.push_back(field);
    return field.number;
}

PushField* findPushField(PushFields& fields, std::uint32_t number) {
    const auto found = std::ranges::find(fields.all, number, &PushField::number);
    return found != fields.all.end() ? &*found : nullptr;
}

void removePushField(PushFields& fields, std::uint32_t number) {
    std::erase_if(fields.all, [&](const PushField& field) { return field.number == number; });
}

void pushAll(Ride& ride) {
    World& world = ride.world;
    std::erase_if(world.push_fields.all, [&](const PushField& field) {
        const bool has_lost_object = field.object && world.objects.find(field.object) == nullptr;
        return has_lost_object || (field.leave_step != 0 && world.step >= field.leave_step);
    });
}

bool isWhole(const PushFields& fields) {
    constexpr float MOST = 1e5f;  // metres, and metres a second in each second
    const auto isUpTo = [](float value) { return std::fabs(value) <= MOST; };  // not for NaN either
    return fields.all.size() <= MOST_PUSH_FIELDS && std::ranges::all_of(fields.all, [&](const PushField& field) {
        return field.number != 0 && field.number <= fields.last_number && isUpTo(field.pos.x) && isUpTo(field.pos.y) && isUpTo(field.pos.z) && field.radius > 0 && isUpTo(field.radius) &&
               field.height > 0 && isUpTo(field.height) && isUpTo(field.pull) && isUpTo(field.lift) && isUpTo(field.around) && isUpTo(field.push.x) && isUpTo(field.push.y) && isUpTo(field.push.z);
    });
}
