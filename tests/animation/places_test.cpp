// The named places on bikes and riders: on a bike and a rider made here, and, with the ROM, on all of the game's.
#include <algorithm>
#include <cmath>
#include <format>
#include <string>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "animation/pose.hpp"
#include "assets/assets.hpp"
#include "assets/model_places.hpp"

namespace {

bool isNear(const Vec3f& a, const Vec3f& b, float distance) { return RR_vec3Distance(a, b) <= distance; }

// A place in the model at rest.
struct Seen {
    Vec3f point, x, z;
};
Seen look(const Model& model, const ModelPlace& place) {
    const DetailLevel& level = model.levels.front();
    const auto at = [&](const Vec3f& offset) { return placeAtRest(level, place.bone, RR_vec3Add(place.position, RR_quatRotate(place.rotation, offset))); };
    const Vec3f point = at({});
    return {point, RR_vec3Sub(at({1, 0, 0}), point), RR_vec3Sub(at({0, 0, 1}), point)};
}

void addBox(DetailLevel& level, int bone, const Vec3f& low, const Vec3f& high) {
    const auto first = static_cast<std::uint32_t>(level.vertices.size());
    for (int i = 0; i < 8; i++) {
        level.vertices.push_back({{i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z}, {}, 0, 0});
    }
    const std::uint32_t corners[] = {0, 1, 3, 0, 3, 2, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 3, 7, 1, 7, 5};
    level.parts.push_back({bone, {}, SkinPicture::NONE, static_cast<std::uint32_t>(level.indices.size()), 36});
    for (const std::uint32_t corner : corners) {
        level.indices.push_back(first + corner);
    }
}

bool hasAll(std::span<const ModelPlace> places, std::span<const std::string_view> names) {
    return places.size() == names.size() && std::ranges::all_of(names, [&](std::string_view name) { return findPlace(places, name) != nullptr; });
}

// Two wheels, a body, a seat lower than the tank.
Model simpleBike(bool has_wheels) {
    DetailLevel level;
    level.bones.push_back({});
    addBox(level, 0, {-0.3f, -0.1f, 0.6f}, {1.5f, 0.1f, 0.7f});
    addBox(level, 0, {0.7f, -0.15f, 0.7f}, {1.1f, 0.15f, 0.9f});
    for (const float x : {0.0f, 1.4f}) {
        const int bone = has_wheels ? static_cast<int>(level.bones.size()) : 0;
        if (has_wheels) {
            level.bones.push_back({0, {x, 0, 0.3f}, {}, true});
        }
        const Vec3f middle = has_wheels ? Vec3f{} : Vec3f{x, 0, 0.3f};
        addBox(level, bone, RR_vec3Sub(middle, {0.3f, 0.05f, 0.3f}), RR_vec3Add(middle, {0.3f, 0.05f, 0.3f}));
    }
    Model model;
    model.levels.push_back(std::move(level));
    measureModel(model);
    return model;
}

void testSimpleBike() {
    std::puts("A bike of boxes:");
    const Model bike = simpleBike(true);
    const std::vector<ModelPlace> places = findBikePlaces(bike);
    expect(hasAll(places, BIKE_PLACES), "has all places");
    if (!hasAll(places, BIKE_PLACES)) {
        return;
    }
    const auto at = [&](const char* name) { return look(bike, *findPlace(places, name)); };
    expect(std::abs(at("plate").point.x + 0.3f) < 0.02f && isNear(at("plate").x, {-1, 0, 0}, 0.001f) && isNear(at("plate").z, {0, 0, 1}, 0.001f), "the plate is behind it, upright, and looks back");
    expect(std::abs(at("tank").point.z - 0.9f) < 0.001f && std::abs(at("tank").point.x - 0.88f) < 0.1f && std::abs(at("seat").point.z - 0.7f) < 0.001f, "the tank is on top, the seat behind it");
    expect(std::abs(at("left_side").point.y - 0.1f) < 0.001f && std::abs(at("right_side").point.y + 0.1f) < 0.001f && isNear(at("left_side").x, {0, 1, 0}, 0.001f), "left is left");
    expect(isNear(at("rear_wheel").point, {0, 0, 0.3f}, 0.001f) && isNear(at("front_wheel").point, {1.4f, 0, 0.3f}, 0.001f), "the wheels' middles");
    expect(hasAll(findBikePlaces(simpleBike(false)), BIKE_PLACES), "a bike in one piece has them too");
    expect(findBikePlaces({}).empty() && findRiderPlaces(bike).empty(), "what is no bike or rider has none");

    const TextId id = baseId(MODEL_BIKE_DUMOTO_500);
    const std::vector<PlaceChange> changes = {{id, "plate", "plate", {0.1f, 0, 0}, {}}, {id, "flag", "plate", {0, 0, 0.5f}, {0, 0, 90}}, {baseId(MODEL_BIKE_DUMOTO_750), "tank", "seat", {}, {}},
                                              {id, "lost", "nowhere", {}, {}}};
    const std::vector<ModelPlace> changed = placesOf(id, bike, changes);
    const Vec3f plate = at("plate").point;
    expect(changed.size() == places.size() + 1 && isNear(look(bike, *findPlace(changed, "plate")).point, {plate.x - 0.1f, plate.y, plate.z}, 0.001f), "a mod moves a place along its own axes");
    const Seen flag = look(bike, *findPlace(changed, "flag"));
    expect(isNear(flag.point, {plate.x - 0.1f, plate.y, plate.z + 0.5f}, 0.001f) && isNear(flag.x, {0, -1, 0}, 0.001f), "or adds one that is counted from it");
    expect(isNear(look(bike, *findPlace(changed, "tank")).point, at("tank").point, 0.001f), "what is for another model changes nothing");

    // The rear wheel turned by a quarter and lifted; the whole bike moved and turned to the left.
    ModelPlace on_wheel = *findPlace(places, "rear_wheel");
    on_wheel.position = {0.2f, 0, 0};
    Instance instance;
    instance.position = {100, 200, 10};
    instance.rotation = RR_eulerToQuat({0, 0, 3.14159265f / 2});
    std::vector<BonePose> poses = {{}, {{0, 0, 0.4f}, RR_eulerToQuat({0, 3.14159265f / 2, 0})}, {}};
    const PlaceNow now = placeNow(on_wheel, bike.levels[0], poses, instance);
    expect(isNear({static_cast<float>(now.position.x), static_cast<float>(now.position.y), static_cast<float>(now.position.z)}, {100, 200, 10.2f}, 0.001f), "a place moves with its bone");
    const PlaceNow at_rest = placeNow(on_wheel, bike.levels[0], {}, instance);
    expect(isNear({static_cast<float>(at_rest.position.x), static_cast<float>(at_rest.position.y), static_cast<float>(at_rest.position.z)}, {100, 200.2f, 10.3f}, 0.001f), "without a pose it is at rest");
}

// Not outside of the box around the model, or only a little.
bool isInBox(const Model& model, const Vec3f& point) {
    constexpr float MORE = 0.03f;
    const Vec3f& low = model.lowest;
    const Vec3f& high = model.highest;
    return point.x > low.x - MORE && point.y > low.y - MORE && point.z > low.z - MORE && point.x < high.x + MORE && point.y < high.y + MORE && point.z < high.z + MORE;
}

void testGame(const Assets& assets) {
    std::puts("All bikes and riders of the game:");
    int bikes = 0, riders = 0;
    for (const auto& [id, model] : assets.models) {
        const std::vector<ModelPlace> places = placesOf(id, model);
        const auto at = [&](const char* name) { return look(model, *findPlace(places, name)); };
        bool is_right = std::ranges::all_of(places, [&](const ModelPlace& place) { return isInBox(model, look(model, place).point); });
        if (isBikeModel(id) && model.levels.size() == 3) {  // the menus have others
            bikes++;
            is_right = is_right && hasAll(places, BIKE_PLACES);
            if (is_right) {
                const Seen plate = at("plate"), front = at("front"), seat = at("seat"), tank = at("tank"), left = at("left_side"), right = at("right_side"), rear = at("rear_wheel"), ahead = at("front_wheel");
                is_right = plate.point.x < seat.point.x && plate.point.x < rear.point.x + 0.4f && plate.point.z > rear.point.z && isNear(plate.x, {-1, 0, 0}, 0.001f) && isNear(plate.z, {0, 0, 1}, 0.001f) &&
                           front.point.x > tank.point.x && front.point.x > ahead.point.x - 0.4f && isNear(front.x, {1, 0, 0}, 0.001f) && tank.point.x > seat.point.x &&
                           tank.point.z >= seat.point.z && left.point.y > 0.1f && right.point.y < -0.1f && isNear(left.x, {0, 1, 0}, 0.001f) && isNear(right.x, {0, -1, 0}, 0.001f) &&
                           std::abs(rear.point.x) < 0.02f && std::abs(rear.point.y) < 0.05f && ahead.point.x > 1.2f && rear.point.z > 0.15f && ahead.point.z > 0.15f;
            }
            if (!is_right) {
                expect(false, id.text().c_str());
            }
        } else if (isRiderModel(id) && model.levels.size() == 3) {
            riders++;
            is_right = is_right && hasAll(places, RIDER_PLACES);
            if (is_right) {
                const Seen head = at("head"), face = at("face"), chest = at("chest"), back = at("back"), belt = at("belt");
                is_right = std::abs(head.point.z - model.highest.z) < 0.01f && isNear(head.z, {0, 0, 1}, 0.001f) && face.point.x > head.point.x && chest.point.x > back.point.x && chest.point.z < face.point.z &&
                           belt.point.z < chest.point.z && RR_vec3Dot(chest.x, back.x) < -0.99f && chest.x.x > 0.5f && back.z.z > 0.5f;
                for (const std::string part : {"hip", "shoulder", "hand", "knee", "foot"}) {
                    const Seen left = at(("left_" + part).c_str()), right = at(("right_" + part).c_str());
                    is_right = is_right && left.point.y > 0.08f && isNear(right.point, {left.point.x, -left.point.y, left.point.z}, 0.03f);
                }
                is_right = is_right && at("left_hand").point.x > at("left_shoulder").point.x && at("left_foot").point.z < at("left_knee").point.z && at("left_shoulder").point.z > chest.point.z;
            }
            if (!is_right) {
                expect(false, id.text().c_str());
            }
        }
    }
    expect(bikes == 29 && riders == 4, std::format("{} bikes and {} riders have all places where they belong", bikes, riders).c_str());
}

}  // namespace

int main() {
    testSimpleBike();
    const std::vector<std::uint8_t> rom = readWholeFile(TEST_ROM);
    if (const std::optional<Assets> assets = rom.empty() ? std::nullopt : loadAssets(rom)) {
        testGame(*assets);
    } else {
        std::puts("the game's own bikes and riders weren't looked at: no ROM");
    }
    return finishTest("places_test");
}
