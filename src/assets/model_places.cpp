#include "model_places.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

#include "asset_names.hpp"
#include "game/core/angles.hpp"

namespace {

constexpr Vec3f AHEAD = {1, 0, 0};
constexpr Vec3f LEFT = {0, 1, 0};
constexpr Vec3f UP = {0, 0, 1};

struct Range {
    float low = INFINITY, high = -INFINITY;
    void add(float value) {
        low = std::min(low, value);
        high = std::max(high, value);
    }
    bool isEmpty() const { return low > high; }
    float size() const { return high - low; }
    float middle() const { return (low + high) / 2; }
};
struct Box {
    Range x, y, z;
    void add(const Vec3f& point) {
        x.add(point.x);
        y.add(point.y);
        z.add(point.z);
    }
    bool isEmpty() const { return x.isEmpty(); }
    Vec3f middle() const { return {x.middle(), y.middle(), z.middle()}; }
};

struct Triangle {
    int bone;
    std::array<Vec3f, 3> corners;
};

struct Meeting {
    float distance;       // along the ray
    float second, third;  // how near it is to these corners, from 0 to 1
};
// From either side of the triangle.
std::optional<Meeting> meetAt(const Vec3f& from, const Vec3f& direction, const Triangle& triangle) {
    const Vec3f& a = triangle.corners[0];
    const Vec3f ab = RR_vec3Sub(triangle.corners[1], a);
    const Vec3f ac = RR_vec3Sub(triangle.corners[2], a);
    const Vec3f side = RR_vec3Cross(direction, ac);
    const float slope = RR_vec3Dot(ab, side);
    if (std::abs(slope) < 1e-9f) {
        return std::nullopt;
    }
    const Vec3f way = RR_vec3Sub(from, a);
    const float u = RR_vec3Dot(way, side) / slope;
    const Vec3f other_side = RR_vec3Cross(way, ab);
    const float v = RR_vec3Dot(direction, other_side) / slope;
    if (!(u >= 0 && v >= 0 && u + v <= 1)) {
        return std::nullopt;
    }
    return Meeting{RR_vec3Dot(ac, other_side) / slope, u, v};
}
std::optional<float> meet(const Vec3f& from, const Vec3f& direction, const Triangle& triangle) {
    const std::optional<Meeting> met = meetAt(from, direction, triangle);
    return met ? std::optional(met->distance) : std::nullopt;
}

// The best level of a model at rest.
class Shape {
public:
    explicit Shape(const DetailLevel& level) : m_level(level), m_boxes(level.bones.size()) {
        for (const ModelPart& part : level.parts) {
            for (std::uint32_t i = part.first_index; i + 2 < part.first_index + part.index_count; i += 3) {
                Triangle& triangle = m_triangles.emplace_back();
                triangle.bone = part.bone;
                for (std::uint32_t corner = 0; corner < 3; corner++) {
                    const Vec3f point = placeAtRest(level, part.bone, level.vertices[level.indices[i + corner]].position);
                    triangle.corners[corner] = point;
                    m_boxes[static_cast<std::size_t>(part.bone)].add(point);
                    m_box.add(point);
                }
            }
        }
    }

    const Box& box() const { return m_box; }
    const Box& boxOf(int bone) const { return m_boxes[static_cast<std::size_t>(bone)]; }
    std::span<const Box> boxes() const { return m_boxes; }
    // Around those corners of a bone's triangles that count.
    template <typename Counts>
    Box boxOf(int bone, const Counts& counts) const {
        Box box;
        forEachCorner(bone, [&](const Vec3f& point) {
            if (counts(point)) {
                box.add(point);
            }
        });
        return box;
    }
    // The one of them that is farthest in a direction.
    template <typename Counts>
    Vec3f farthest(int bone, const Vec3f& direction, const Counts& counts) const {
        Vec3f found;
        float distance = -INFINITY;
        forEachCorner(bone, [&](const Vec3f& point) {
            if (counts(point) && RR_vec3Dot(point, direction) > distance) {
                found = point;
                distance = RR_vec3Dot(point, direction);
            }
        });
        return found;
    }

    // Where the model is met first when one comes from outside towards `inside`, against `direction`. Only what `counts` says.
    template <typename Counts>
    std::optional<Vec3f> surface(const Vec3f& inside, const Vec3f& direction, const Counts& counts) const {
        constexpr float OUTSIDE = 10;  // metres
        const Vec3f from = RR_vec3Add(inside, RR_vec3Scale(direction, OUTSIDE));
        std::optional<float> nearest;
        for (const Triangle& triangle : m_triangles) {
            if (counts(triangle.bone)) {
                const std::optional<float> distance = meet(from, RR_vec3Negate(direction), triangle);
                if (distance && *distance >= 0 && (!nearest || *distance < *nearest)) {
                    nearest = distance;
                }
            }
        }
        return nearest ? std::optional(RR_vec3Sub(from, RR_vec3Scale(direction, *nearest))) : std::nullopt;
    }

    // `x` and `z` are the axes that it is to have, 1 long and at right angles.
    ModelPlace place(std::string_view name, int bone, const Vec3f& point, const Vec3f& x, const Vec3f& z) const {
        // From the whole model to the bone: back along the way that placeAtRest goes.
        Quat turn;
        for (int i = bone; i != Bone::NONE; i = m_level.bones[static_cast<std::size_t>(i)].parent) {
            turn = RR_quatMul(m_level.bones[static_cast<std::size_t>(i)].rotation, turn);
        }
        const Quat back = {-turn.x, -turn.y, -turn.z, turn.w};
        const Vec3f origin = placeAtRest(m_level, bone, {});
        return {std::string(name), bone, RR_quatRotate(back, RR_vec3Sub(point, origin)), RR_quatNormalize(RR_quatMul(back, turnTo(x, z)))};
    }

private:
    template <typename Use>
    void forEachCorner(int bone, const Use& use) const {
        for (const Triangle& triangle : m_triangles) {
            if (triangle.bone == bone) {
                std::ranges::for_each(triangle.corners, use);
            }
        }
    }

    // The rotation whose axes these are.
    static Quat turnTo(const Vec3f& x, const Vec3f& z) { return RR_eulerToQuat(RR_axesToEuler({x, RR_vec3Cross(z, x), z})); }

    const DetailLevel& m_level;
    std::vector<Triangle> m_triangles;
    std::vector<Box> m_boxes;  // by bone
    Box m_box;
};

// --- Bikes ---

struct Wheels {
    int rear = Bone::NONE, front = Bone::NONE;  // NONE: it is no bone of its own
    Vec3f rear_middle, front_middle;
    float rear_radius = 0, front_radius = 0;
};

// The bones that are wheels. Some models don't say so, and then it is what is round and stands on the ground. If there are no
// such bones either, as with a bike in one piece, there are two wheels where the bike ends.
Wheels findWheels(const DetailLevel& level, const Shape& shape) {
    const auto isRound = [&](const Box& box) {
        const float size = std::max(box.x.size(), box.z.size());
        return box.z.low < shape.box().z.low + 0.05f && std::abs(box.x.size() - box.z.size()) < size * 0.15f && box.y.size() < size * 0.75f;
    };
    const auto find = [&](const auto& isWheel) {
        std::vector<int> found;
        for (std::size_t i = 0; i < level.bones.size(); i++) {
            if (!shape.boxes()[i].isEmpty() && isWheel(i)) {
                found.push_back(static_cast<int>(i));
            }
        }
        return found;
    };
    std::vector<int> bones = find([&](std::size_t i) { return level.bones[i].is_wheel; });
    if (bones.size() < 2) {
        bones = find([&](std::size_t i) { return isRound(shape.boxes()[i]); });
    }
    Wheels wheels;
    if (bones.size() >= 2) {
        const auto [rear, front] = std::ranges::minmax_element(bones, {}, [&](int bone) { return shape.boxOf(bone).x.middle(); });
        wheels.rear = *rear;
        wheels.front = *front;
        wheels.rear_middle = shape.boxOf(*rear).middle();
        wheels.front_middle = shape.boxOf(*front).middle();
        wheels.rear_radius = shape.boxOf(*rear).z.size() / 2;
        wheels.front_radius = shape.boxOf(*front).z.size() / 2;
    } else {
        constexpr float WHEEL_PART = 0.15f;  // of a bike's length, a wheel's radius
        const Box& box = shape.box();
        const float radius = box.x.size() * WHEEL_PART;
        wheels.rear_radius = wheels.front_radius = radius;
        wheels.rear_middle = {box.x.low + radius, box.y.middle(), box.z.low + radius};
        wheels.front_middle = {box.x.high - radius, box.y.middle(), box.z.low + radius};
    }
    return wheels;
}

// The bike without its wheels, seen from outside.
class Bodywork {
public:
    Bodywork(const Shape& shape, const Wheels& wheels) : m_shape(shape), m_wheels(wheels), m_middle(wheels.rear_middle.y) {}

    std::optional<Vec3f> from(const Vec3f& direction, const Vec3f& inside) const {
        return m_shape.surface(inside, direction, [this](int bone) { return bone != m_wheels.rear && bone != m_wheels.front; });
    }
    // The top of its middle, so far from the rear wheel's middle to the front one's.
    std::optional<Vec3f> top(float part) const {
        return from(UP, {m_wheels.rear_middle.x + (m_wheels.front_middle.x - m_wheels.rear_middle.x) * part, m_middle, 0});
    }
    // What is farthest in that direction, ahead or back, between two heights. Nothing that the rear wheel hides
    // from behind.
    std::optional<Vec3f> end(const Vec3f& direction, Range heights) const {
        constexpr float STEP = 0.02f, HALF_WIDTH = 0.04f;
        std::optional<Vec3f> farthest;
        for (float z = heights.low; z <= heights.high; z += STEP) {
            for (const float side : {-HALF_WIDTH, 0.0f, HALF_WIDTH}) {
                const std::optional<Vec3f> point = from(direction, {0, m_middle + side, z});
                if (point && !(direction.x < 0 && isBehindRearWheel(*point)) && (!farthest || point->x * direction.x > farthest->x * direction.x + 0.001f)) {
                    farthest = Vec3f{point->x, m_middle, point->z};
                }
            }
        }
        return farthest;
    }

private:
    bool isBehindRearWheel(const Vec3f& point) const {
        const float reach = m_wheels.rear_radius * 0.9f;
        return point.x > m_wheels.rear_middle.x - reach && point.z < m_wheels.rear_middle.z + reach;
    }

    const Shape& m_shape;
    const Wheels& m_wheels;
    float m_middle;  // most bikes aren't quite the same on both sides
};

// Of the points with about the height of `wanted` that lie side by side, the middle one.
Vec3f middleOfFlat(std::span<const Vec3f> points, const Vec3f& wanted) {
    constexpr float FLAT = 0.01f;
    const auto isFlat = [&](const Vec3f& point) { return std::abs(point.z - wanted.z) <= FLAT; };
    const auto first = std::ranges::find_if(points, isFlat);
    const auto last = std::find_if_not(first, points.end(), isFlat);
    return *(first + (last - first - 1) / 2);
}

// The top of the bike between two parts of the wheelbase, from back to front.
std::vector<Vec3f> outline(const Bodywork& body, float from, float to) {
    constexpr int STEPS = 24;
    std::vector<Vec3f> points;
    for (int i = 0; i <= STEPS; i++) {
        if (const std::optional<Vec3f> point = body.top(from + (to - from) * static_cast<float>(i) / STEPS)) {
            points.push_back(*point);
        }
    }
    return points;
}

// The lowest place behind the tank. What is as low as the wheels' middle is a floor for the feet, as scooters have it.
std::optional<Vec3f> findSeat(const Bodywork& body, const Wheels& wheels) {
    std::vector<Vec3f> points = outline(body, 0.2f, 0.5f);
    std::erase_if(points, [&](const Vec3f& point) { return point.z < wheels.rear_middle.z + wheels.rear_radius / 2; });
    return points.empty() ? std::nullopt : std::optional(middleOfFlat(points, std::ranges::min(points, {}, &Vec3f::z)));
}

// The first rise ahead of the seat. It ends where it goes down again, or where the handlebars or the windscreen begin: a
// sudden step up from what was flat.
std::optional<Vec3f> findTank(const Bodywork& body, float seat) {
    constexpr float DIP = 0.05f, STEP_UP = 0.04f, FLAT = 0.015f, RISE = 0.1f;
    constexpr std::size_t FLAT_POINTS = 2;
    std::vector<Vec3f> points = outline(body, seat, 0.75f);
    if (points.empty()) {
        return std::nullopt;
    }
    Vec3f highest = points.front();
    for (std::size_t i = 0; i < points.size(); i++) {
        const bool was_flat = i > FLAT_POINTS && points[i - 1].z > points.front().z + RISE && points[i - 1].z < points[i - 1 - FLAT_POINTS].z + FLAT;
        if (points[i].z < highest.z - DIP || (was_flat && points[i].z > points[i - 1].z + STEP_UP)) {
            points.resize(i);
            break;
        }
        if (points[i].z > highest.z) {
            highest = points[i];
        }
    }
    return middleOfFlat(points, highest);
}

}  // namespace

std::vector<ModelPlace> findBikePlaces(const Model& bike) {
    std::vector<ModelPlace> places;
    if (bike.levels.empty() || bike.levels.front().indices.empty()) {
        return places;
    }
    const DetailLevel& level = bike.levels.front();
    const Shape shape(level);
    const Wheels wheels = findWheels(level, shape);
    const Bodywork body(shape, wheels);
    const Box& box = shape.box();
    // Everything but the wheels moves with the bike as a whole.
    constexpr int WHOLE = 0;

    // Behind the rear wheel, where the tail or the mudguard ends.
    constexpr float GAP = 0.01f;
    if (const auto end = body.end(RR_vec3Negate(AHEAD), {wheels.rear_middle.z + wheels.rear_radius * 0.5f, box.z.high})) {
        places.push_back(shape.place("plate", WHOLE, {end->x - GAP, end->y, end->z}, RR_vec3Negate(AHEAD), UP));
    }
    const float wheelbase = wheels.front_middle.x - wheels.rear_middle.x;
    const std::optional<Vec3f> seat = findSeat(body, wheels);
    if (const std::optional<Vec3f> tank = findTank(body, seat ? (seat->x - wheels.rear_middle.x) / wheelbase : 0.5f)) {
        places.push_back(shape.place("tank", WHOLE, *tank, AHEAD, UP));
        // The lamp: the nose above the front mudguard. Windscreens and handlebars are higher.
        const float wheel_top = wheels.front_middle.z + wheels.front_radius;
        if (const auto nose = body.end(AHEAD, {(wheel_top + tank->z) / 2, tank->z + 0.1f})) {
            places.push_back(shape.place("front", WHOLE, *nose, AHEAD, UP));
        }
    }
    if (seat) {
        places.push_back(shape.place("seat", WHOLE, *seat, AHEAD, UP));
        // Beside the bike behind the rider's legs, so far out that a thing there lies on whatever sticks out the most.
        const float x = wheels.rear_middle.x + wheelbase * 0.2f;
        const float z = (wheels.rear_middle.z + wheels.rear_radius + seat->z) / 2;
        for (const float side : {1.0f, -1.0f}) {
            std::optional<float> out;
            for (const float along : {-0.15f, -0.1f, -0.05f, 0.0f, 0.05f, 0.1f, 0.15f}) {
                for (const float up : {-0.04f, 0.0f, 0.04f}) {
                    if (const auto point = body.from(RR_vec3Scale(LEFT, side), {x + along, 0, z + up})) {
                        out = std::max(out.value_or(-INFINITY), point->y * side);
                    }
                }
            }
            if (out) {
                places.push_back(shape.place(side > 0 ? "left_side" : "right_side", WHOLE, {x, *out * side, z}, RR_vec3Scale(LEFT, side), UP));
            }
        }
    }
    places.push_back(shape.place("front_wheel", std::max(wheels.front, WHOLE), wheels.front_middle, AHEAD, UP));
    places.push_back(shape.place("rear_wheel", std::max(wheels.rear, WHOLE), wheels.rear_middle, AHEAD, UP));
    return places;
}

// --- Riders ---

namespace {

struct SideNames {
    std::string_view hip, shoulder, hand, knee, foot;
};
struct SideBones {
    int upper_arm, forearm, thigh, lower_leg;
};

// From one to the other as seen from the side, 1 long.
Vec3f alongSide(const Vec3f& from, const Vec3f& to) {
    Vec3f way = {to.x - from.x, 0, to.z - from.z};
    RR_vec3Normalize(way);
    return way;
}

}  // namespace

std::vector<ModelPlace> findRiderPlaces(const Model& rider) {
    std::vector<ModelPlace> places;
    if (rider.levels.empty() || rider.levels.front().bones.size() <= BONE_RIGHT_LOWER_LEG) {
        return places;
    }
    const Shape shape(rider.levels.front());
    for (int bone = BONE_TORSO; bone <= BONE_RIGHT_LOWER_LEG; bone++) {
        if (shape.boxOf(bone).isEmpty()) {
            return places;
        }
    }
    const auto add = [&](std::string_view name, int bone, const Vec3f& inside, const Vec3f& out, const Vec3f& x, const Vec3f& z) {
        const std::optional<Vec3f> point = shape.surface(inside, out, [bone](int each) { return each == bone; });
        places.push_back(shape.place(name, bone, point.value_or(inside), x, z));
    };

    const Box& head = shape.boxOf(BONE_HEAD);
    add("head", BONE_HEAD, head.middle(), UP, AHEAD, UP);
    add("face", BONE_HEAD, head.middle(), AHEAD, AHEAD, UP);

    // Along the spine, from between the hips to the neck. Riders lean forward, most of all on sport bikes.
    const Vec3f neck = shape.boxOf(BONE_NECK).middle();
    const Box& thigh = shape.boxOf(BONE_LEFT_THIGH);
    const Vec3f hips = {thigh.x.low + thigh.y.size() / 4, head.y.middle(), thigh.z.high - thigh.z.size() / 4};
    Vec3f spine = RR_vec3Sub(neck, hips);
    spine.y = 0;
    RR_vec3Normalize(spine);
    const Vec3f breast = RR_vec3Cross(LEFT, spine);  // where the chest looks
    const auto onSpine = [&](float part) { return RR_vec3Lerp(hips, neck, part); };
    constexpr float CHEST = 0.65f, BACK = 0.6f, BELT = 0.15f;
    add("chest", BONE_TORSO, onSpine(CHEST), breast, breast, spine);
    add("back", BONE_TORSO, onSpine(BACK), RR_vec3Negate(breast), RR_vec3Negate(breast), spine);
    add("belt", BONE_TORSO, onSpine(BELT), breast, breast, spine);

    const auto addSide = [&](const SideNames& names, const SideBones& bones, const Vec3f& outwards) {
        add(names.hip, BONE_TORSO, onSpine(BELT), outwards, outwards, spine);

        const Box& arm = shape.boxOf(bones.upper_arm);
        const Box arm_top = shape.boxOf(bones.upper_arm, [&](const Vec3f& point) { return point.z > arm.z.high - arm.z.size() / 3; });
        Vec3f up_and_out = RR_vec3Add(spine, RR_vec3Scale(outwards, 0.5f));
        RR_vec3Normalize(up_and_out);
        add(names.shoulder, bones.upper_arm, arm_top.middle(), up_and_out, breast, up_and_out);

        // In the middle of the hand, along the fingers.
        constexpr float HALF_HAND = 0.06f;
        const Box& forearm = shape.boxOf(bones.forearm);
        const Vec3f fingers = alongSide({forearm.x.low, 0, forearm.z.high}, {forearm.x.high, 0, forearm.z.low});
        const Box hand = shape.boxOf(bones.forearm, [&](const Vec3f& point) { return point.x > forearm.x.high - 2 * HALF_HAND; });
        places.push_back(shape.place(names.hand, bones.forearm, hand.middle(), fingers, RR_vec3Cross(fingers, LEFT)));

        // In front of the knee, away from the hip.
        const Box& leg = shape.boxOf(bones.thigh);
        const Vec3f to_knee = alongSide({leg.x.low, 0, leg.z.high}, {leg.x.high, 0, leg.z.low});
        const Box knee = shape.boxOf(bones.thigh, [&](const Vec3f& point) { return point.x > leg.x.high - leg.x.size() / 4; });
        add(names.knee, bones.thigh, knee.middle(), to_knee, to_knee, RR_vec3Cross(to_knee, LEFT));

        // From the heel to the toes, which on sport bikes point down.
        const Box& lower_leg = shape.boxOf(bones.lower_leg);
        const auto isLow = [&](const Vec3f& point) { return point.z < lower_leg.z.middle(); };
        const Vec3f heel = shape.farthest(bones.lower_leg, {-1, 0, 0}, isLow);
        const Vec3f toes = shape.farthest(bones.lower_leg, {1, 0, -1}, isLow);
        const Vec3f along_foot = alongSide(heel, toes);
        const Vec3f middle = {(heel.x + toes.x) / 2, lower_leg.y.middle(), (heel.z + toes.z) / 2};
        places.push_back(shape.place(names.foot, bones.lower_leg, middle, along_foot, RR_vec3Cross(along_foot, LEFT)));
    };
    addSide({"left_hip", "left_shoulder", "left_hand", "left_knee", "left_foot"},
            {BONE_LEFT_UPPER_ARM, BONE_LEFT_FOREARM, BONE_LEFT_THIGH, BONE_LEFT_LOWER_LEG}, LEFT);
    addSide({"right_hip", "right_shoulder", "right_hand", "right_knee", "right_foot"},
            {BONE_RIGHT_UPPER_ARM, BONE_RIGHT_FOREARM, BONE_RIGHT_THIGH, BONE_RIGHT_LOWER_LEG}, RR_vec3Negate(LEFT));
    return places;
}

namespace {

bool isNamed(const TextId& id, std::string_view start) { return id.text().starts_with(start) && isGameModel(id); }

}  // namespace

bool isBikeModel(const TextId& id) { return isNamed(id, "base:model_bike_"); }
bool isRiderModel(const TextId& id) { return isNamed(id, "base:model_rider_"); }

std::optional<FigureKind> figureOfModel(const TextId& id) {
    constexpr std::pair<ModelNumber, FigureKind> BODIES[] = {{MODEL_RIDER_SPORT_MAN, FigureKind::SPORT},       {MODEL_RIDER_SPORT_WOMAN, FigureKind::SPORT},
                                                             {MODEL_RIDER_CRUISER_MAN, FigureKind::CRUISER}, {MODEL_RIDER_CRUISER_WOMAN, FigureKind::CRUISER},
                                                             {MODEL_PEDESTRIAN, FigureKind::FOOT}};
    if (!isNamed(id, "base:model_rider_") && !isNamed(id, "base:model_pedestrian")) {
        return std::nullopt;
    }
    const auto found = std::ranges::find_if(BODIES, [&](const auto& body) { return baseId(body.first) == id; });
    return found != std::end(BODIES) ? std::optional(found->second) : std::nullopt;
}

std::vector<ModelPlace> placesOf(const TextId& id, const Model& model, std::span<const PlaceChange> changes) {
    std::vector<ModelPlace> places = isBikeModel(id) ? findBikePlaces(model) : isRiderModel(id) ? findRiderPlaces(model) : std::vector<ModelPlace>();
    for (const PlaceChange& change : changes) {
        const ModelPlace* const from = change.model == id ? findPlace(places, change.from) : nullptr;
        if (from == nullptr) {
            continue;
        }
        ModelPlace place = moved(*from, change.position, change.turn);
        place.name = change.place;
        std::erase_if(places, [&](const ModelPlace& old) { return old.name == change.place; });
        places.push_back(std::move(place));
    }
    return places;
}

ModelPlace moved(ModelPlace place, const Vec3f& position, const Vec3f& turn) {
    constexpr float RADIANS = PI / 180;
    place.position = RR_vec3Add(place.position, RR_quatRotate(place.rotation, position));
    place.rotation = RR_quatNormalize(RR_quatMul(place.rotation, RR_eulerToQuat(RR_vec3Scale(turn, RADIANS))));
    return place;
}

const ModelPlace* findPlace(std::span<const ModelPlace> places, std::string_view name) {
    const auto found = std::ranges::find(places, name, &ModelPlace::name);
    return found != places.end() ? &*found : nullptr;
}

std::vector<ModelHit> hitsOf(const Model& model, const Vec3f& from, const Vec3f& direction) {
    std::vector<ModelHit> hits;
    if (model.levels.empty()) {
        return hits;
    }
    const DetailLevel& level = model.levels.front();
    for (const ModelPart& part : level.parts) {
        for (std::uint32_t i = part.first_index; i + 2 < part.first_index + part.index_count; i += 3) {
            const Vertex* const corners[] = {&level.vertices[level.indices[i]], &level.vertices[level.indices[i + 1]], &level.vertices[level.indices[i + 2]]};
            Triangle triangle = {part.bone, {}};
            for (std::size_t corner = 0; corner < 3; corner++) {
                triangle.corners[corner] = placeAtRest(level, part.bone, corners[corner]->position);
            }
            const std::optional<Meeting> met = meetAt(from, direction, triangle);
            if (met && met->distance >= 0) {
                const float first = 1 - met->second - met->third;
                hits.push_back({met->distance, &part, corners[0]->u * first + corners[1]->u * met->second + corners[2]->u * met->third,
                                corners[0]->v * first + corners[1]->v * met->second + corners[2]->v * met->third});
            }
        }
    }
    std::ranges::stable_sort(hits, {}, &ModelHit::distance);
    return hits;
}

std::optional<Vec3f> meetModel(const Model& model, const Vec3f& from, const Vec3f& direction) {
    const std::vector<ModelHit> hits = hitsOf(model, from, direction);
    return hits.empty() ? std::nullopt : std::optional(RR_vec3Add(from, RR_vec3Scale(direction, hits.front().distance)));
}
