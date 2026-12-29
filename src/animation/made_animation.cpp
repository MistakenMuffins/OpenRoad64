#include "made_animation.hpp"

#include <algorithm>
#include <cmath>

#include "assets/glb.hpp"
#include "assets/model_places.hpp"
#include "game/core/angles.hpp"

namespace {

constexpr float CENTIMETRES = 100, TIME_UNITS = 256;
constexpr float RADIANS = PI / 180;

constexpr std::array<ModelNumber, FIGURE_KIND_COUNT> BODIES = {MODEL_RIDER_SPORT_MAN, MODEL_RIDER_CRUISER_MAN, MODEL_PEDESTRIAN};

// Where a turn around a joint moves what was at the origin.
Vec3f shiftAround(const Vec3f& joint, const Quat& rotation) { return RR_vec3Sub(joint, RR_quatRotate(rotation, joint)); }

bool isMoved(const BonePose& pose) {
    constexpr float LEAST_TURN = 1e-5f, LEAST_SHIFT = 0.1f;
    return 1 - std::abs(pose.rotation.w) > LEAST_TURN || RR_vec3Length(pose.position) > LEAST_SHIFT;
}

}  // namespace

Quat quatOfTurn(const Vec3f& degrees) { return RR_eulerToQuat(RR_vec3Scale(degrees, RADIANS)); }

Vec3f turnOfQuat(const Quat& rotation) {
    const Axes axes = RR_quatToAxes(rotation);
    const auto rounded = [](float radians) { return std::round(radians / RADIANS * 100) / 100 + 0.0f; };  // no -0
    const float level = std::hypot(axes.x.x, axes.x.y);
    const float y = rounded(std::atan2(-axes.x.z, level));
    constexpr float UPRIGHT = 1e-3f;
    if (level < UPRIGHT) {  // then x and z are the same turn; all of it goes into z
        return {0, y, rounded(std::atan2(-axes.y.x, axes.y.y))};
    }
    return {rounded(std::atan2(axes.y.z, axes.z.z)), y, rounded(std::atan2(axes.x.y, axes.x.x))};
}

MadeAnimation::MadeAnimation(const AnimationFile& file, const Assets& assets, FigureKind figure)
    : m_seconds(file.seconds),
      m_repeats(file.end == GestureEnd::REPEATS),
      m_is_mirrored(file.is_mirrored),
      m_joints(assets.joints[static_cast<std::size_t>(figure)]),
      m_moves(RIDER_BONE_COUNT) {
    if (const std::optional<FigureKind> kind = figureOf(file.from)) {
        const auto replaced = assets.replaced_animations.find(file.from);
        m_from = replaced != assets.replaced_animations.end() ? &replaced->second : assets.animations.find(file.from);
        m_joints_of_from = assets.joints[static_cast<std::size_t>(*kind)];
    }
    for (std::size_t bone = 0; bone < m_turns.size(); bone++) {
        std::vector<float> times;
        std::vector<Values> values;
        for (const AnimationFile::Key& key : file.keys) {
            if (key.turns[bone]) {
                Quat turn = quatOfTurn(*key.turns[bone]);
                if (!values.empty()) {  // the short way round
                    const Values& last = values.back();
                    if (turn.x * last[0] + turn.y * last[1] + turn.z * last[2] + turn.w * last[3] < 0) {
                        turn = {-turn.x, -turn.y, -turn.z, -turn.w};
                    }
                }
                times.push_back(key.at);
                values.push_back({turn.x, turn.y, turn.z, turn.w});
            }
        }
        m_moves[bone] = !times.empty();
        m_turns[bone] = curveOf(std::move(times), std::move(values));
    }
    std::vector<float> times;
    std::vector<Values> values;
    for (const AnimationFile::Key& key : file.keys) {
        if (key.move) {
            times.push_back(key.at);
            values.push_back({key.move->x, key.move->y, key.move->z, 0});
        }
    }
    m_moves[0] = m_moves[0] || !times.empty();
    m_move = curveOf(std::move(times), std::move(values));
    if (m_from != nullptr) {
        constexpr int LOOKS = 32;
        for (int i = 0; i <= LOOKS; i++) {
            const std::array<BonePose, RIDER_BONE_COUNT> pose = originalAt(m_seconds * static_cast<float>(i) / LOOKS);
            for (std::size_t bone = 0; bone < pose.size(); bone++) {
                m_moves[bone] = m_moves[bone] || isMoved(pose[bone]);
            }
        }
    }
}

// Fritsch and Butland's slopes: level at every turning point, so that it neither stops at each key nor swings beyond one.
MadeAnimation::Curve MadeAnimation::curveOf(std::vector<float> times, std::vector<Values> values) const {
    if (m_repeats && !times.empty()) {  // two more keys on both sides, so that the end meets the beginning
        const auto turned = [](Values value, const Values& to_meet) {
            const float same = value[0] * to_meet[0] + value[1] * to_meet[1] + value[2] * to_meet[2] + value[3] * to_meet[3];
            const bool is_rotation = value[3] != 0 || to_meet[3] != 0;
            for (float& part : value) {
                part = is_rotation && same < 0 ? -part : part;
            }
            return value;
        };
        const std::vector<float> once = times;
        const std::vector<Values> all = values;
        constexpr float A_BIT = 0.001f;
        const int count = static_cast<int>(once.size());
        const bool is_whole = count > 1 && once.back() - once.front() > m_seconds - A_BIT;  // the last key is where the first one is again
        const int around = is_whole ? count - 1 : count;
        const auto keyOf = [&](int number) { return static_cast<std::size_t>((number % around + around) % around); };
        const auto timeOf = [&](int number) { return once[keyOf(number)] + m_seconds * static_cast<float>((number - static_cast<int>(keyOf(number))) / around); };
        for (const int number : {-1, -2}) {
            times.insert(times.begin(), timeOf(number));
            values.insert(values.begin(), turned(all[keyOf(number)], values.front()));
        }
        for (const int number : {count, count + 1}) {
            times.push_back(timeOf(number));
            values.push_back(turned(all[keyOf(number)], values.back()));
        }
    }
    Curve curve = {std::move(times), std::move(values), {}};
    curve.slopes.resize(curve.values.size());
    for (std::size_t i = 1; i + 1 < curve.values.size(); i++) {
        const float before = curve.times[i] - curve.times[i - 1], after = curve.times[i + 1] - curve.times[i];
        for (std::size_t part = 0; part < curve.values[i].size(); part++) {
            const float in = (curve.values[i][part] - curve.values[i - 1][part]) / before, out = (curve.values[i + 1][part] - curve.values[i][part]) / after;
            const float near_in = 2 * after + before, near_out = after + 2 * before;
            curve.slopes[i][part] = in * out > 0 ? (near_in + near_out) / (near_in / in + near_out / out) : 0;
        }
    }
    return curve;
}

MadeAnimation::Values MadeAnimation::Curve::at(float time) const {
    const auto next = static_cast<std::size_t>(std::ranges::upper_bound(times, time) - times.begin());
    if (next == 0 || next == times.size()) {
        return next == 0 ? values.front() : values.back();
    }
    const std::size_t last = next - 1;
    const float length = times[next] - times[last], t = (time - times[last]) / length;
    const float to = t * t * (3 - 2 * t), leaving = t * (1 - t) * (1 - t) * length, coming = t * t * (t - 1) * length;
    Values result{};
    for (std::size_t i = 0; i < result.size(); i++) {
        result[i] = values[last][i] * (1 - to) + values[next][i] * to + slopes[last][i] * leaving + slopes[next][i] * coming;
    }
    return result;
}

Quat MadeAnimation::rotationAt(std::size_t bone, float seconds) const {
    if (m_turns[bone].times.empty()) {
        return {};
    }
    const Values turn = m_turns[bone].at(seconds);
    const Quat rotation = {turn[0], turn[1], turn[2], turn[3]};
    constexpr float LEAST = 1e-6f;  // half around between two keys
    const float length = rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z + rotation.w * rotation.w;
    return length > LEAST ? RR_quatNormalize(rotation) : Quat{};
}

Vec3f MadeAnimation::turnAt(std::size_t bone, float seconds) const { return turnOfQuat(rotationAt(bone, seconds)); }

Vec3f MadeAnimation::moveAt(float seconds) const {
    if (m_move.times.empty()) {
        return {};
    }
    const Values move = m_move.at(seconds);
    return {move[0], move[1], move[2]};
}

// What the game's animation does, on the joints of whoever makes the movement now.
std::array<BonePose, RIDER_BONE_COUNT> MadeAnimation::originalAt(float seconds) const {
    std::array<BonePose, RIDER_BONE_COUNT> bones;
    if (m_from == nullptr) {
        return bones;
    }
    constexpr float LEAST = 1e-6f;  // only below 0 it is mirrored
    const float place = std::clamp(seconds / m_seconds, 0.0f, 1.0f);
    RR_animPose(*m_from, m_is_mirrored ? -std::max(place, LEAST) : place, bones);
    for (std::size_t i = 0; i < bones.size(); i++) {
        BonePose& bone = bones[i];
        bone.rotation = RR_quatNormalize(bone.rotation);
        const Vec3f change = RR_vec3Sub(shiftAround(m_joints[i], bone.rotation), shiftAround(m_joints_of_from[i], bone.rotation));
        bone.position = RR_vec3Add(bone.position, RR_vec3Scale(change, CENTIMETRES));
    }
    return bones;
}

std::array<BonePose, RIDER_BONE_COUNT> MadeAnimation::poseAt(float seconds) const {
    std::array<BonePose, RIDER_BONE_COUNT> bones = originalAt(seconds);
    for (std::size_t i = 0; i < bones.size(); i++) {
        if (!m_turns[i].times.empty()) {  // first the keys' turn, then the original's
            const Quat turn = rotationAt(i, seconds);
            const Vec3f shift = RR_quatRotate(bones[i].rotation, shiftAround(m_joints[i], turn));
            bones[i].position = RR_vec3Add(bones[i].position, RR_vec3Scale(shift, CENTIMETRES));
            bones[i].rotation = RR_quatMul(bones[i].rotation, turn);
        }
    }
    bones[0].position = RR_vec3Add(bones[0].position, RR_vec3Scale(moveAt(seconds), CENTIMETRES));
    return bones;
}

Animation MadeAnimation::bake() const {
    const float each_second = m_from != nullptr ? 120.0f : 30.0f;  // some of the game's jerk at a key
    const int steps = std::max(static_cast<int>(std::ceil(m_seconds * each_second - 0.01f)), 1);
    Animation animation;
    animation.seconds = m_seconds;
    animation.length = m_seconds * TIME_UNITS;
    animation.moves = m_moves;
    animation.tracks.resize(RIDER_BONE_COUNT);
    const float span = animation.length / static_cast<float>(steps);
    for (int step = 0; step <= steps; step++) {
        const std::array<BonePose, RIDER_BONE_COUNT> pose = poseAt(m_seconds * static_cast<float>(step) / static_cast<float>(steps));
        for (std::size_t i = 0; i < pose.size(); i++) {
            const float time = step == steps ? animation.length : span * static_cast<float>(step);
            animation.tracks[i].rotations.push_back({pose[i].rotation, time});
            animation.tracks[i].positions.push_back({RR_vec3Scale(pose[i].position, 1 / KEY_UNIT), time, step == steps ? 0 : span});
        }
    }
    return animation;
}

std::optional<Animation> readMovement(std::string_view path, std::string_view contents, const Assets& assets, FigureKind figure, std::string& problem) {
    if (path.ends_with(ANIMATION_FILE_ENDING)) {
        const std::optional<AnimationFile> file = readAnimationFile(contents, problem);
        return file ? std::optional(MadeAnimation(*file, assets, figure).bake()) : std::nullopt;
    }
    const Model* const body = assets.models.find(baseId(BODIES[static_cast<std::size_t>(figure)]));
    if (body == nullptr || body->levels.empty()) {
        problem = "the ROM has nobody for it";
        return std::nullopt;
    }
    return readGlbAnimation(contents, {&body->levels.front(), RIDER_BONE_NAMES}, "", problem);
}
