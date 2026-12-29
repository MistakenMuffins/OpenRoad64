#include "joints.hpp"

#include <algorithm>
#include <cmath>

#include "asset_names.hpp"

namespace {

struct Box {
    Vec3f low = {INFINITY, INFINITY, INFINITY}, high = {-INFINITY, -INFINITY, -INFINITY};
};

Box boxOf(const DetailLevel& level, int bone) {
    Box box;
    for (const ModelPart& part : level.parts) {
        for (std::uint32_t i = 0; part.bone == bone && i < part.index_count; i++) {
            const Vec3f place = placeAtRest(level, bone, level.vertices[level.indices[part.first_index + i]].position);
            for (float Vec3f::*const axis : {&Vec3f::x, &Vec3f::y, &Vec3f::z}) {
                box.low.*axis = std::min(box.low.*axis, place.*axis);
                box.high.*axis = std::max(box.high.*axis, place.*axis);
            }
        }
    }
    return box;
}

// The middle of where a bone and the one that it hangs on overlap, or of the gap between them.
Vec3f guessJoint(const DetailLevel& level, int bone, int parent) {
    const Box own = boxOf(level, bone), other = boxOf(level, parent);
    Vec3f middle;
    for (float Vec3f::*const axis : {&Vec3f::x, &Vec3f::y, &Vec3f::z}) {
        const float value = (std::max(own.low.*axis, other.low.*axis) + std::min(own.high.*axis, other.high.*axis)) / 2;
        middle.*axis = std::isfinite(value) ? value : 0;
    }
    return middle;
}

// The point that all of the animations' turns of a bone leave where it is, as nearly as there is one: for a turn R and a shift t
// that is where p = R p + t. Of what no animation tells, such as how far along its axis a knee is, the guess says it.
class JointFinder {
public:
    explicit JointFinder(const Vec3f& guess) {
        constexpr double WEIGHT = 0.05;  // of the guess; a turn by 60 degrees has 1
        const double at[] = {guess.x, guess.y, guess.z};
        for (std::size_t i = 0; i < 3; i++) {
            m_left[i][i] = WEIGHT;
            m_right[i] = WEIGHT * at[i];
        }
    }

    void add(const Quat& rotation, const Vec3f& shift) {
        const Vec3f x = RR_quatRotate(rotation, {1, 0, 0}), y = RR_quatRotate(rotation, {0, 1, 0}), z = RR_quatRotate(rotation, {0, 0, 1});
        const double stays[3][3] = {{1.0 - x.x, -y.x, -z.x}, {-x.y, 1.0 - y.y, -z.y}, {-x.z, -y.z, 1.0 - z.z}};
        const double shifts[] = {shift.x, shift.y, shift.z};
        for (std::size_t row = 0; row < 3; row++) {
            for (std::size_t each = 0; each < 3; each++) {
                for (std::size_t column = 0; column < 3; column++) {
                    m_left[row][column] += stays[each][row] * stays[each][column];
                }
                m_right[row] += stays[each][row] * shifts[each];
            }
        }
    }

    Vec3f find() const {  // by Cramer's rule
        const auto determinant = [](const Matrix& m) {
            return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
        };
        const double all = determinant(m_left);
        std::array<float, 3> found{};
        for (std::size_t column = 0; column < 3; column++) {
            Matrix with = m_left;
            for (std::size_t row = 0; row < 3; row++) {
                with[row][column] = m_right[row];
            }
            found[column] = static_cast<float>(determinant(with) / all);
        }
        return {found[0], found[1], found[2]};
    }

private:
    using Matrix = std::array<std::array<double, 3>, 3>;
    Matrix m_left{};
    std::array<double, 3> m_right{};
};

void addKeys(JointFinder& finder, const BoneTrack& track) {
    constexpr float METRES = KEY_UNIT / 100;
    for (const RotationKey& turn : track.rotations) {
        const auto shift = std::ranges::find(track.positions, turn.time, &PositionKey::time);
        if (shift != track.positions.end()) {
            finder.add(RR_quatNormalize(turn.rotation), RR_vec3Scale(shift->position, METRES));
        }
    }
}

Vec3f mirrored(const Vec3f& place) { return {place.x, -place.y, place.z}; }

}  // namespace

std::optional<FigureKind> figureOf(const TextId& animation) {
    constexpr std::pair<std::string_view, FigureKind> STARTS[] = {
        {"base:anim_rider_sport_", FigureKind::SPORT}, {"base:anim_rider_cruiser_", FigureKind::CRUISER}, {"base:anim_pedestrian_", FigureKind::FOOT}};
    const auto* const found = std::ranges::find_if(STARTS, [&](const auto& start) { return animation.text().starts_with(start.first); });
    return found != std::end(STARTS) && isGameAsset(animation) ? std::optional(found->second) : std::nullopt;
}

Joints findJoints(FigureKind kind, const Model& body, const ContentList<Animation>& animations) {
    Joints joints;
    if (body.levels.empty() || body.levels.front().bones.size() <= joints.size()) {
        return joints;
    }
    for (std::size_t i = 1; i < joints.size(); i++) {
        JointFinder finder(guessJoint(body.levels.front(), static_cast<int>(i) + 1, RIDER_PARENTS[i] + 1));
        for (const auto& [id, animation] : animations) {
            if (figureOf(id) == kind && i < animation.tracks.size()) {
                addKeys(finder, animation.tracks[i]);
            }
        }
        joints[i] = finder.find();
    }
    const Joints found = joints;
    for (std::size_t i = 1; i < joints.size(); i++) {
        joints[i] = RR_vec3Lerp(found[i], mirrored(found[static_cast<std::size_t>(OTHER_SIDE[i])]), 0.5f);
    }
    // He sits or stands on his hips.
    constexpr std::size_t THIGH = 7;
    joints[0] = {joints[THIGH].x, 0, joints[THIGH].z};
    return joints;
}
