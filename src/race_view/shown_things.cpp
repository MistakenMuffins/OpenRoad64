#include "shown_things.hpp"

#include <algorithm>
#include <utility>

namespace {

ThingPlace pathBetween(const ShownThing& thing, float part) {
    return {RR_vec3Lerp(thing.before.place, thing.now.place, part), RR_quatSlerp(part, thing.before.rotation, thing.now.rotation)};
}

// The things are in the order of their slots, so that a crowd is found quickly too.
template <class Shown>
const Shown* findShown(std::span<const Shown> things, decltype(Shown::id) id) {
    const auto found = std::ranges::lower_bound(things, id.index, {}, [](const Shown& thing) { return thing.id.index; });
    return found != things.end() && found->id == id ? &*found : nullptr;
}

// `note` fills in what only this kind of thing has; it gets how it was shown last, if it was.
template <class Shown, class Thing, class Note>
void updateShown(std::vector<Shown>& things, const SlotList<Thing>& list, float step_seconds, Note note) {
    const std::vector<Shown> last = std::exchange(things, {});
    for (const auto [id, thing] : list) {
        Shown& shown = things.emplace_back();
        shown.id = id;
        shown.now = {thing.body.pos, thing.body.quat};
        shown.before = shown.now;
        const Shown* const known = findShown(std::span(last), id);
        if (known != nullptr && RR_vec3Distance(known->now.place, shown.now.place) <= FASTEST_SHOWN * step_seconds) {
            shown.before = known->now;
            shown.catch_up = known->catch_up;
            shown.gap = known->gap;
            shown.catch_up.nextStep();
        }
        note(shown, thing, known);
    }
}

template <class Shown, class Update>
void redoShown(std::vector<Shown>& things, std::span<const Shown> before, float part, Update update) {
    const std::vector<Shown> replaced = std::exchange(things, {before.begin(), before.end()});
    update();
    for (Shown& thing : things) {
        if (const Shown* const last = findShown(std::span(replaced), thing.id)) {
            const ThingPlace shown = last->placeAt(part);
            const ThingPlace path = pathBetween(thing, part);
            thing.gap.place = RR_vec3Sub(shown.place, path.place);
            thing.gap.rotation = RR_quatMul(shown.rotation, {-path.rotation.x, -path.rotation.y, -path.rotation.z, path.rotation.w});
            thing.catch_up.begin = part;
        }
    }
}

}  // namespace

ThingPlace ShownThing::placeAt(float part) const {
    ThingPlace shown = pathBetween(*this, part);
    if (const float left = catch_up.left(part); left > 0) {
        shown.place = RR_vec3Add(shown.place, RR_vec3Scale(gap.place, left));
        shown.rotation = RR_quatMul(RR_quatSlerp(left, Quat{}, gap.rotation), shown.rotation);
    }
    return shown;
}

float ShownPerson::animAt(float part) const {
    const float now = anim_now < anim_before ? anim_now + 1 : anim_now;
    const float at = anim_before + (now - anim_before) * part;
    return at > 1 ? at - 1 : at;
}

void updateShownVehicles(std::vector<ShownVehicle>& vehicles, const World& world) {
    updateShown(vehicles, world.vehicles, world.rules.stepSeconds(), [&world](ShownVehicle& shown, const Vehicle& vehicle, const ShownVehicle* known) {
        constexpr float STANDS = 0.5f, BRAKES = 1.5f;  // metres a second, and that each second
        shown.speed = vehicle.body.speed;
        shown.brakes = shown.speed < STANDS || (known != nullptr && known->speed - shown.speed > BRAKES * world.rules.stepSeconds());
        shown.object_kind = vehicle.object_kind;
        shown.color = vehicle.obj[0].color;
    });
}

void updateShownPeople(std::vector<ShownPerson>& people, const World& world) {
    updateShown(people, world.people, world.rules.stepSeconds(), [](ShownPerson& shown, const Person& person, const ShownPerson* known) {
        shown.skin = person.skin;
        shown.color = person.obj[BodyEnd::FEET].color;
        if (person.isUpright()) {
            const bool stands = person.state == PersonState::STANDING;
            shown.animation = stands ? ANIM_PEDESTRIAN_STAND : person.walk_kind == WalkKind::RUN ? ANIM_PEDESTRIAN_RUN : ANIM_PEDESTRIAN_WALK;
            shown.anim_now = person.anim_time;
            shown.anim_before = known != nullptr && known->animation == shown.animation ? known->anim_now : shown.anim_now;
        } else if (known != nullptr) {
            shown.animation = known->animation;
            shown.anim_now = shown.anim_before = known->anim_now;
        }
    });
}

void redoShownVehicles(std::vector<ShownVehicle>& vehicles, std::span<const ShownVehicle> before, const World& world, float part) {
    redoShown(vehicles, before, part, [&] { updateShownVehicles(vehicles, world); });
}

void redoShownPeople(std::vector<ShownPerson>& people, std::span<const ShownPerson> before, const World& world, float part) {
    redoShown(people, before, part, [&] { updateShownPeople(people, world); });
}
