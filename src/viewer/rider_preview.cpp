#include "rider_preview.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {

constexpr float SPEEDS[] = {0.1f, 0.25f, 0.5f, 1, 2, 4};
constexpr int SPEED_COUNT = static_cast<int>(std::size(SPEEDS));
constexpr float KEY_TIMES_PER_SECOND = 256;  // a guess, see Animation::length
constexpr float ORIGINAL_FRAME = 1.0f / 30;
constexpr float WHEEL_TURN_SPEED = 6;  // radians a second: slow enough to see

// Models and animations in the list, by whom they belong to.
constexpr int SPORT_MODELS = MODEL_RIDER_SPORT_MAN;
constexpr int CRUISER_MODELS = MODEL_RIDER_CRUISER_MAN;
constexpr int PEDESTRIAN_MODELS = MODEL_PEDESTRIAN;
constexpr int END_OF_MODELS = MODEL_PEDESTRIAN_UNUSED + 1;
constexpr int CRUISER_ANIMS = ANIM_RIDER_CRUISER_LEAN;
constexpr int PEDESTRIAN_ANIMS = ANIM_PEDESTRIAN_WALK;
constexpr int WEAPON_ANIMS = ANIM_WEAPON_SPORT_WEAPON;

// For what is told by the bones of one level, where the scene wants only that level's.
std::uint32_t firstPoseOf(const Model& model, std::uint32_t first, int level) {
    for (int i = 0; i < level && i + 1 < static_cast<int>(model.levels.size()); i++) {
        first += static_cast<std::uint32_t>(model.levels[i].bones.size());
    }
    return first;
}

int turnedOn(int now, int direction, int count) { return ((now + direction) % count + count) % count; }

}  // namespace

RiderPreview::RiderPreview(const Drawing& drawing) : m_drawing(drawing), m_animations(drawing.assets.animations) {
    for (const AssetName& asset : assetNames()) {
        const auto number = static_cast<ModelNumber>(asset.number);
        if (asset.kind == AssetKind::MODEL && tuningOf(number) != nullptr && find(number) != nullptr) {
            m_bikes.push_back(number);
        }
    }
}

// "base:model_bike_scootster_125" rides like "base:bike_scootster_125".
const BikeTuning* RiderPreview::tuningOf(ModelNumber bike) const {
    std::string name = baseId(bike).text();
    constexpr std::string_view PREFIX = "model_";
    const std::size_t at = name.find(PREFIX);
    if (at == std::string::npos) {
        return nullptr;
    }
    const std::optional<TextId> id = TextId::parse(name.erase(at, PREFIX.size()));
    return id ? m_drawing.assets.bike_tunings.find(*id) : nullptr;
}

// --- What goes together ---

bool RiderPreview::hasAnimations(ModelNumber figure) { return figure >= SPORT_MODELS && figure < END_OF_MODELS; }
bool RiderPreview::canRide(ModelNumber figure) { return figure >= SPORT_MODELS && figure < PEDESTRIAN_MODELS; }

ModelNumber RiderPreview::figureFor(AnimNumber animation) {
    if (animation >= WEAPON_ANIMS) {
        const std::optional<ArmedAttack> attack = findArmedAttack(animation);
        if (!attack) {
            // Nothing in the game uses it. Two of them have more bones than others, as the nunchaku has.
            const bool has_chain = animation == ANIM_WEAPON_UNUSED_3 || animation == ANIM_WEAPON_UNUSED_4;
            return has_chain ? MODEL_WEAPON_NUNCHAKU : MODEL_WEAPON_BASEBALL_BAT;
        }
        animation = attack->rider;
    }
    return animation < CRUISER_ANIMS ? MODEL_RIDER_SPORT_MAN : animation < PEDESTRIAN_ANIMS ? MODEL_RIDER_CRUISER_MAN : MODEL_PEDESTRIAN;
}

std::vector<AnimNumber> RiderPreview::animationsOf(ModelNumber figure) {
    std::vector<AnimNumber> found;
    for (const AssetName& asset : assetNames()) {
        if (asset.kind == AssetKind::ANIM && asset.number < WEAPON_ANIMS) {
            const auto number = static_cast<AnimNumber>(asset.number);
            const ModelNumber body = figureFor(number);
            const int next = body == MODEL_RIDER_SPORT_MAN ? CRUISER_MODELS : body == MODEL_RIDER_CRUISER_MAN ? PEDESTRIAN_MODELS : END_OF_MODELS;
            if (figure >= body && figure < next) {
                found.push_back(number);
            }
        }
    }
    return found;
}

AnimNumber RiderPreview::animationOf(ModelNumber figure) const {
    const std::vector<AnimNumber> all = animationsOf(figure);
    return std::ranges::find(all, m_animation) != all.end() ? m_animation : NO_ANIMATION;
}

void RiderPreview::changeAnimation(ModelNumber figure, int direction) {
    std::vector<AnimNumber> all = animationsOf(figure);
    all.insert(all.begin(), NO_ANIMATION);
    const auto now = static_cast<int>(std::ranges::find(all, animationOf(figure)) - all.begin());
    m_animation = all[turnedOn(now, direction, static_cast<int>(all.size()))];
    restart();
}

void RiderPreview::changeBike(int direction) {
    m_bike = turnedOn(m_bike + 1, direction, static_cast<int>(m_bikes.size()) + 1) - 1;
}

const Model* RiderPreview::bikeUnder(ModelNumber figure) const { return canRide(figure) && m_bike >= 0 ? find(m_bikes[m_bike]) : nullptr; }

// --- Time ---

void RiderPreview::changeSpeed(int direction) { m_speed = turnedOn(m_speed, direction, SPEED_COUNT); }
float RiderPreview::speed() const { return SPEEDS[m_speed]; }

float RiderPreview::length(AnimNumber animation) const { return m_animations[animation].length / KEY_TIMES_PER_SECOND; }
float RiderPreview::seconds(AnimNumber animation) const { return std::min(m_seconds, length(animation)); }

float RiderPreview::place(AnimNumber animation) const {
    const float all = length(animation);
    const float place = all > 0 ? seconds(animation) / all : 0;
    return is_mirrored ? -place : place;
}

void RiderPreview::moveTo(AnimNumber animation, float seconds) {
    const float all = length(animation);
    m_seconds = all > 0 ? seconds - std::floor(seconds / all) * all : 0;
}

void RiderPreview::update(AnimNumber animation, float seconds) {
    if (plays) {
        const WheelLook wheel = {WHEEL_TURN_SPEED * speed(), 0};
        turnWheels({0, false, wheel, wheel}, seconds, {}, m_wheels);
        if (animation != NO_ANIMATION) {
            moveTo(animation, m_seconds + seconds * speed());
        }
    }
}

void RiderPreview::step(AnimNumber animation, int direction) {
    plays = false;
    moveTo(animation, m_seconds + static_cast<float>(direction) * ORIGINAL_FRAME);
}

// --- The picture ---

void RiderPreview::fillScene(Scene& scene, ModelNumber figure, AnimNumber animation, int skin, int level) const {
    scene.instances.clear();
    scene.poses.clear();
    const auto add = [&](ModelNumber number, std::uint32_t first_pose, const Vec3d& position) {
        Instance instance;
        instance.model = m_drawing.uploaded.model(baseId(number));
        instance.position = position;
        instance.textures = m_drawing.uploaded.skins[skin];
        instance.level = level;
        const bool is_one_level = level != Instance::BY_DISTANCE && first_pose != Instance::AT_REST;
        instance.first_pose = is_one_level ? firstPoseOf(*find(number), first_pose, level) : first_pose;
        scene.instances.push_back(instance);
    };

    Vec3d seat;
    if (const Model* const bike = bikeUnder(figure)) {
        add(m_bikes[m_bike], addWheelPoses(scene, *bike, m_wheels, {}), {});
        // The bike's place is on the ground under its rear wheel. See RR_bikeUpdateAxes and RR_riderUpdate.
        constexpr float GROUND_GAP = 0.1f;  // BikeWheel.hit_radius
        const BikeParams& params = tuningOf(m_bikes[m_bike])->bike;
        seat = {params.wheelbase / 2 + params.rider_x, 0, params.cg_height + GROUND_GAP + params.rider_height / 2};
    }
    if (animation == NO_ANIMATION) {
        add(figure, Instance::AT_REST, seat);
        return;
    }
    const std::optional<ArmedAttack> attack = findArmedAttack(animation);
    const Model* const model = find(figure);
    if (!hasAnimations(figure)) {
        std::array<BonePose, WEAPON_BONE_COUNT> bones;
        RR_weaponAnimPose(m_animations[animation], place(animation), bones);
        add(figure, addPoses(scene, *model, bones), seat);
        return;
    }
    std::array<BonePose, RIDER_BONE_COUNT> bones;
    RR_animPose(m_animations[attack ? attack->rider : animation], place(animation), bones);
    add(figure, addPoses(scene, *model, bones), seat);
    if (attack) {
        if (const Model* const weapon = find(attack->model)) {
            std::array<BonePose, WEAPON_BONE_COUNT> weapon_bones;
            RR_weaponAnimPose(m_animations[attack->weapon], place(animation), weapon_bones);
            add(attack->model, addPoses(scene, *weapon, weapon_bones), seat);
        }
    }
}
