#include "gestures.hpp"

#include <algorithm>

#include "game/world.hpp"

namespace {

bool fits(const GestureMember& member, const Rider& rider) {
    const float speed = std::max(rider.machine.speedometer, 0.0f);
    return speed >= member.min_speed && speed <= member.max_speed && (rider.body.seat == SeatKind::CRUISER ? member.on_cruiser : member.on_sport);
}

bool hasEnded(const World& world, const Gesture& gesture) {
    const GestureKind* const kind = world.content.gestures.kinds.find(gesture.kind);
    const bool goes_on = kind != nullptr && (gesture.use == GestureUse::FINISH || (gesture.use == GestureUse::PLAIN && kind->end != GestureEnd::STOPS));
    return kind == nullptr || (!goes_on && gestureSeconds(world, gesture) >= kind->seconds);
}

bool isOver(const World& world, const Rider& rider) {
    const Gesture& gesture = rider.gesture;
    const RiderBody& body = rider.body;
    const bool is_attacking = body.attack.time != 0;
    const bool is_shaking = is_attacking && gesture.use == GestureUse::TAUNT && isTaunt(body.attack.move);
    if (rider.machine.tumbling || body.blind_time != 0 || body.stun_time != 0 || (is_attacking && !is_shaking)) {
        return true;
    }
    return !is_shaking && hasEnded(world, gesture);
}

}  // namespace

float gestureSeconds(const World& world, const Gesture& gesture) { return static_cast<float>(world.step - gesture.start_step) * world.rules.stepSeconds(); }

void startGesture(const World& world, Rider& rider, const TextId& kind, GestureUse use) { rider.gesture = {kind, world.step, use}; }

void startGesture(const World& world, Person& person, const TextId& kind) { person.gesture = {kind, world.step, GestureUse::PLAIN}; }

std::optional<TextId> pickGesture(const World& world, const Rider& rider, Random& random, const TextId& group, int originals) {
    const auto found = world.content.gestures.groups.find(group);
    if (found == world.content.gestures.groups.end()) {
        return std::nullopt;
    }
    float all = 0;
    for (const GestureMember& member : found->second) {
        all += fits(member, rider) ? member.weight : 0;
    }
    if (!(all > 0)) {
        return std::nullopt;
    }
    float left = RR_randF(random, all + static_cast<float>(originals)) - static_cast<float>(originals);
    if (left < 0) {
        return std::nullopt;
    }
    std::optional<TextId> picked;
    for (const GestureMember& member : found->second) {
        if (fits(member, rider)) {
            picked = member.gesture;
            left -= member.weight;
            if (left < 0) {
                break;
            }
        }
    }
    return picked;
}

bool startFromGroup(const World& world, Rider& rider, Random& random, std::string_view group, int originals, GestureUse use) {
    if (world.content.gestures.groups.empty()) {
        return false;
    }
    const std::optional<TextId> id = TextId::parse(group);
    const std::optional<TextId> picked = id ? pickGesture(world, rider, random, *id, originals) : std::nullopt;
    if (picked) {
        startGesture(world, rider, *picked, use);
    }
    return picked.has_value();
}

void stepGestures(World& world) {
    if (world.content.gestures.kinds.size() == 0) {
        return;
    }
    for (auto [id, rider] : world.riders) {
        if (!rider.gesture.kind.empty() && isOver(world, rider)) {
            rider.gesture = {};
        }
    }
    for (auto [id, person] : world.people) {
        if (!person.gesture.kind.empty() && (!person.isUpright() || hasEnded(world, person.gesture))) {
            person.gesture = {};
        }
    }
}
