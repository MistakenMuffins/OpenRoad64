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

template <class Thing>
ThingPlace placeOf(const Thing& thing) { return {thing.body.pos, thing.body.quat}; }
ThingPlace placeOf(const MovingObject& object) { return {object.pos, object.turn}; }

// `note` fills in what only this kind of thing has; it gets how it was shown last, if it was.
template <class Shown, class Thing, class Note>
void updateShown(std::vector<Shown>& things, const SlotList<Thing>& list, float step_seconds, Note note) {
    const std::vector<Shown> last = std::exchange(things, {});
    for (const auto [id, thing] : list) {
        Shown& shown = things.emplace_back();
        shown.id = id;
        shown.now = placeOf(thing);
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

namespace {

// A free one has pedals to look at. Of the traffic only its speed tells.
bool brakesNow(const Vehicle& vehicle) {
    const CarControls& controls = vehicle.state.motion.controls;
    return controls.brake > 0 || controls.has_handbrake;
}

// What somebody sits in is corrected with them, once however many they are: all in there have the same correction. It turns about
// its rear end, as RiderCorrection::bike_place is of that.
template <typename Shown>
void correct(std::vector<Shown>& all, const World& world, decltype(Shown::id) Seat::* sits_in, std::span<const RiderCorrection> corrections) {
    std::vector<decltype(Shown::id)> done;
    for (const RiderCorrection& by : corrections) {
        const Rider* const rider = world.riders.find(by.id);
        const auto shown = rider != nullptr && rider->seat.*sits_in ? std::ranges::find(all, rider->seat.*sits_in, &Shown::id) : all.end();
        if (shown == all.end() || std::ranges::find(done, shown->id) != done.end()) {
            continue;
        }
        done.push_back(shown->id);
        ThingPlace& now = shown->now;
        const Vec3f& rear = rider->machine.draw_rear_pos;
        const Vec3f to_foot = RR_vec3Sub(now.place, rear);
        now = {RR_vec3Add(RR_vec3Add(rear, by.bike_place), RR_quatRotate(by.bike_turn, to_foot)), RR_quatMul(by.bike_turn, now.rotation)};
    }
}

void updateTracks(ShownVehicle& shown, const Vehicle& vehicle, const ShownVehicle* known) {
    constexpr float LEAST_FOR_MARK = 0.5f;
    shown.has_tracks = vehicle.is_free;
    shown.jumped = known == nullptr || !known->has_tracks || RR_vec3Distance(shown.before.place, known->now.place) > 0;
    if (!vehicle.is_free) {
        return;
    }
    shown.slide = tireSlideOf(vehicle);
    const std::array<Vec3f, CAR_WHEELS> places = tirePlacesOf(vehicle);
    for (std::size_t i = 0; i < CAR_WHEELS; i++) {
        const bool is_rear = i < 2;
        const GroundPoint& ground = vehicle.obj[is_rear ? 1 : 0];
        const bool takes_marks = ground.now.surface != Surface::WATER;
        const bool slides = (is_rear ? shown.slide.rear : shown.slide.front) >= LEAST_FOR_MARK;
        shown.wheels[i] = {places[i], vehicle.ground_normal, slides && takes_marks, takes_marks && vehicle.state.motion.wheels_down == static_cast<int>(CAR_WHEELS), ground.color};
    }
    shown.wheels_before = shown.jumped ? shown.wheels : known->wheels;
}

}  // namespace

void updateShownVehicles(std::vector<ShownVehicle>& vehicles, const World& world, std::span<const RiderCorrection> corrections) {
    updateShown(vehicles, world.vehicles, world.rules.stepSeconds(), [&world](ShownVehicle& shown, const Vehicle& vehicle, const ShownVehicle* known) {
        constexpr float STANDS = 0.5f, BRAKES = 1.5f;  // metres a second, and that each second
        shown.speed = vehicle.body.speed;
        shown.brakes = vehicle.is_free ? brakesNow(vehicle) : shown.speed < STANDS || (known != nullptr && known->speed - shown.speed > BRAKES * world.rules.stepSeconds());
        shown.leaves_when_far = !vehicle.is_kept && !vehicle.is_free;
        shown.object_kind = vehicle.object_kind;
        shown.added = vehicle.added;
        shown.lights = vehicle.lights;
        shown.color = vehicle.obj[0].color;
        shown.velocity = vehicle.body.vel;
        updateTracks(shown, vehicle, known);
    });
    correct(vehicles, world, &Seat::vehicle, corrections);
}

void updateShownPeople(std::vector<ShownPerson>& people, const World& world) {
    updateShown(people, world.people, world.rules.stepSeconds(), [&world](ShownPerson& shown, const Person& person, const ShownPerson* known) {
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
        const Gestures& gestures = world.content.gestures;
        if (const std::optional<std::uint32_t> number = person.gesture.kind.empty() ? std::nullopt : gestures.kinds.numberOf(person.gesture.kind)) {
            shown.gesture = static_cast<int>(*number);
            shown.gesture_now = world.step > person.gesture.start_step ? gestureSeconds(world, person.gesture) : 0;
            shown.gesture_before = std::max(shown.gesture_now - world.rules.stepSeconds(), 0.0f);
            shown.gesture_end = gestures.kinds[*number].value.end;
        }
    });
}

void redoShownVehicles(std::vector<ShownVehicle>& vehicles, std::span<const ShownVehicle> before, const World& world, float part,
                       std::span<const RiderCorrection> corrections) {
    redoShown(vehicles, before, part, [&] { updateShownVehicles(vehicles, world, corrections); });
}

void redoShownPeople(std::vector<ShownPerson>& people, std::span<const ShownPerson> before, const World& world, float part) {
    redoShown(people, before, part, [&] { updateShownPeople(people, world); });
}

// --- Objects of mods ---

void updateShownObjects(std::vector<ShownObject>& objects, const World& world, std::span<const RiderCorrection> corrections) {
    const float step_seconds = world.rules.stepSeconds();
    updateShown(objects, world.objects, step_seconds, [&](ShownObject& shown, const MovingObject& object, const ShownObject*) {
        shown.kind = object.kind;
        shown.scale = object.scale;
        shown.lights = object.lights;
        shown.velocity = object.vel;
        shown.animation = object.animation;
        // An online guest may hear of a movement a little before it begins.
        const std::uint32_t steps = world.step > object.animation_step ? world.step - object.animation_step : 0;
        const double speed = static_cast<double>(object.animation_speed) * static_cast<double>(step_seconds), start = object.animation_start;
        shown.animation_now = start + steps * speed;
        shown.animation_before = std::max(shown.animation_now - speed, start);
        shown.animation_stays = object.animation_stays;
        shown.skin = object.skin;
        shown.rider = object.rider;
        shown.hidden_pieces = object.hidden_pieces;
        shown.is_in_pieces = object.isInPieces();
        shown.pieces_middle = object.pieces_middle;
    });
    correct(objects, world, &Seat::object, corrections);
}

void redoShownObjects(std::vector<ShownObject>& objects, std::span<const ShownObject> before, const World& world, float part,
                      std::span<const RiderCorrection> corrections) {
    redoShown(objects, before, part, [&] { updateShownObjects(objects, world, corrections); });
}
