#include "characters.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>

using namespace p3d;

namespace {

constexpr std::size_t CHARACTER_FILE = 0, COMMON_FILE = 1;
// A part gets all that it holds at least this much. That is less than half: at a joint two parts overlap, so that there is no hole when it bends.
constexpr float HOLDS = 0.44f;

// Where the original's riders have their joints when they rest. The left side; metres, x ahead, y to the left, z up.
struct RestPose {
    Vec3f hip, knee, ankle, toe, shoulder, elbow, wrist, fingertip, neck, head;
};
constexpr RestPose SPORT_POSE = {
    .hip = {-0.12f, 0.10f, -0.08f}, .knee = {0.17f, 0.21f, -0.22f}, .ankle = {-0.17f, 0.20f, -0.44f}, .toe = {-0.10f, 0.19f, -0.58f},
    .shoulder = {0.21f, 0.18f, 0.21f}, .elbow = {0.36f, 0.31f, 0.01f}, .wrist = {0.61f, 0.31f, -0.08f}, .fingertip = {0.70f, 0.29f, -0.12f},
    .neck = {0.20f, 0, 0.27f}, .head = {0.21f, 0, 0.35f}};
constexpr RestPose CRUISER_POSE = {
    .hip = {-0.14f, 0.10f, -0.06f}, .knee = {0.15f, 0.24f, -0.17f}, .ankle = {0.12f, 0.24f, -0.55f}, .toe = {0.28f, 0.26f, -0.60f},
    .shoulder = {0.01f, 0.18f, 0.41f}, .elbow = {0.18f, 0.31f, 0.22f}, .wrist = {0.44f, 0.31f, 0.16f}, .fingertip = {0.53f, 0.29f, 0.13f},
    .neck = {-0.01f, 0, 0.42f}, .head = {0, 0, 0.50f}};

// The game's axes to ours, and ours to those of a .glb. Its characters look back, against its z.
Vec3f toOurs(const Vec3f& place) { return {-place.z, place.x, place.y}; }
Vec3f oursToGlb(const Vec3f& place) { return {place.y, place.z, place.x}; }

struct Axes {
    Vec3f along, front, side;
};
// `front` only has to lie roughly there.
Axes axesOf(Vec3f along, const Vec3f& front) {
    RR_vec3Normalize(along);
    Vec3f square = RR_vec3Reject(front, along);
    RR_vec3Normalize(square);
    return {along, square, RR_vec3Cross(along, square)};
}

// Turns a part of the body to where it belongs, and makes it longer or shorter on the way.
struct Bend {
    Vec3f from, to;
    Axes before, after;
    float length = 1, thickness = 1;

    Vec3f place(const Vec3f& point) const {
        const Vec3f offset = RR_vec3Sub(point, from);
        const Vec3f along = RR_vec3Scale(after.along, RR_vec3Dot(offset, before.along) * length);
        const Vec3f front = RR_vec3Scale(after.front, RR_vec3Dot(offset, before.front) * thickness);
        const Vec3f side = RR_vec3Scale(after.side, RR_vec3Dot(offset, before.side) * thickness);
        return RR_vec3Add(to, RR_vec3Add(along, RR_vec3Add(front, side)));
    }
};

struct Joint {
    std::string name;
    std::size_t parent = 0;
    Vec3f place;  // in our axes
};

// A corner, and how much a part holds it.
struct HeldCorner {
    GlbCorner corner;
    float held = 0;
};
GlbCorner between(const HeldCorner& a, const HeldCorner& b, float held) {
    const float t = (held - a.held) / (b.held - a.held);
    return {RR_vec3Lerp(a.corner.place, b.corner.place, t), std::lerp(a.corner.u, b.corner.u, t), std::lerp(a.corner.v, b.corner.v, t)};
}
// What is left of a triangle where it is held enough: nothing, or a surface of 3 or 4 corners.
std::vector<GlbCorner> cutOut(const std::array<HeldCorner, 3>& triangle) {
    std::vector<GlbCorner> left;
    for (std::size_t i = 0; i < 3; i++) {
        const HeldCorner &here = triangle[i], &next = triangle[(i + 1) % 3];
        if (here.held >= HOLDS) {
            left.push_back(here.corner);
        }
        if ((here.held >= HOLDS) != (next.held >= HOLDS)) {
            left.push_back(between(here, next, HOLDS));
        }
    }
    return left;
}

std::vector<Joint> jointsOf(const File& file) {
    std::vector<Joint> joints;
    std::vector<Matrix> places;
    const auto skeleton = std::ranges::find(file.chunks(), SKELETON, &Chunk::kind);
    if (skeleton == file.chunks().end()) {
        return joints;
    }
    for (const Chunk& chunk : skeleton->parts) {
        if (chunk.kind != JOINT || chunk.data.size() < 64) {
            continue;
        }
        Reader reader(chunk.data), end(chunk.data.last(64));
        Joint joint;
        joint.name = reader.name();
        joint.parent = reader.u32();
        const Matrix own = readMatrix(end);
        places.push_back(joint.parent < places.size() ? own.then(places[joint.parent]) : own);
        const auto& at = places.back().rows[3];
        joint.place = toOurs({at[0], at[1], at[2]});
        joints.push_back(std::move(joint));
    }
    return joints;
}

// How each joint of a character moves into the pose, and which part of our riders it belongs to.
class Poser {
public:
    Poser(const std::vector<Joint>& joints, const RestPose& pose) : m_joints(joints), m_pose(pose), m_bends(joints.size()), m_parts(joints.size(), "torso") {}

    // False if a joint is missing.
    bool bend() {
        constexpr Vec3f AHEAD = {1, 0, 0};
        for (const char* const name : {"Hip_L", "Hip_R", "Knee_L", "Knee_R", "Ankle_L", "Ankle_R", "Ball_L", "Ball_R", "Shoulder_L", "Shoulder_R", "Elbow_L",
                                       "Elbow_R", "Wrist_L", "Wrist_R", "Middle_Base_L", "Middle_Base_R", "Middle_L", "Middle_R", "Neck", "Head"}) {
            if (std::ranges::find(m_joints, name, &Joint::name) == m_joints.end()) {
                return false;
            }
        }
        const Vec3f hips = RR_vec3Scale(RR_vec3Add(placeOf("Hip_L"), placeOf("Hip_R")), 0.5f), seat = {m_pose.hip.x, 0, m_pose.hip.z};
        // Small ones grow, but not as much in width: they have to reach the handlebar.
        m_size = std::sqrt(RR_vec3Distance(seat, m_pose.neck) / RR_vec3Distance(hips, placeOf("Neck")));
        const Bend torso = limb(hips, placeOf("Neck"), AHEAD, seat, m_pose.neck, AHEAD);
        std::ranges::fill(m_bends, torso);
        set("Neck", "neck", limb(placeOf("Neck"), placeOf("Head"), AHEAD, m_pose.neck, m_pose.head, AHEAD));
        set("Head", "head", stiff(placeOf("Head"), {0, 0, 1}, AHEAD, m_pose.head, {0, 0, 1}, AHEAD));
        for (const bool is_left : {true, false}) {
            bendSide(is_left);
        }
        return true;
    }

    // Parts that hold it, and how much. Empty: nothing holds it.
    std::map<std::string, float> partsOf(const Hold& hold) const {
        std::map<std::string, float> parts;
        for (std::size_t i = 0; i < hold.joints.size(); i++) {
            if (hold.parts[i] > 0 && hold.joints[i] < m_parts.size()) {
                parts[m_parts[hold.joints[i]]] += hold.parts[i];
            }
        }
        return parts;
    }
    Vec3f place(const Vec3f& point, const Hold& hold) const {
        Vec3f sum = {0, 0, 0};
        for (std::size_t i = 0; i < hold.joints.size(); i++) {
            if (hold.parts[i] > 0 && hold.joints[i] < m_bends.size()) {
                sum = RR_vec3Add(sum, RR_vec3Scale(m_bends[hold.joints[i]].place(point), hold.parts[i]));
            }
        }
        return sum;
    }

private:
    Vec3f placeOf(const std::string& name) const { return std::ranges::find(m_joints, name, &Joint::name)->place; }

    Bend stiff(const Vec3f& from, const Vec3f& along, const Vec3f& front, const Vec3f& to, const Vec3f& new_along, const Vec3f& new_front) const {
        return {from, to, axesOf(along, front), axesOf(new_along, new_front), m_size, m_size};
    }
    Bend limb(const Vec3f& from, const Vec3f& end, const Vec3f& front, const Vec3f& to, const Vec3f& new_end, const Vec3f& new_front) const {
        Bend bend = stiff(from, RR_vec3Sub(end, from), front, to, RR_vec3Sub(new_end, to), new_front);
        bend.length = RR_vec3Distance(to, new_end) / RR_vec3Distance(from, end);
        return bend;
    }

    // Also for all that hangs on it.
    void set(const std::string& name, const std::string& part, const Bend& bend) {
        std::vector<bool> hangs(m_joints.size());
        for (std::size_t i = 0; i < m_joints.size(); i++) {
            hangs[i] = m_joints[i].name == name || (m_joints[i].parent < i && hangs[m_joints[i].parent]);
            if (hangs[i]) {
                m_bends[i] = bend;
                m_parts[i] = part;
            }
        }
    }

    void bendSide(bool is_left) {
        const std::string side = is_left ? "left_" : "right_";
        const auto old = [&](const char* name) { return placeOf(std::string(name) + (is_left ? "_L" : "_R")); };
        const auto now = [&](Vec3f place) { return Vec3f{place.x, is_left ? place.y : -place.y, place.z}; };
        const auto joint = [&](const char* name) { return std::string(name) + (is_left ? "_L" : "_R"); };
        constexpr Vec3f AHEAD = {1, 0, 0}, BACK = {-1, 0, 0}, UP = {0, 0, 1};
        const Vec3f outward = now({0, 1, 0});

        // Arms and legs begin where the character's own body is wide enough for them.
        Vec3f shoulder = m_pose.shoulder, hip = m_pose.hip;
        shoulder.y = std::abs(old("Shoulder").y) * m_size;
        hip.y = std::clamp(std::abs(old("Hip").y) * m_size, 0.06f, 0.16f);
        const Vec3f elbow = now(m_pose.elbow), wrist = now(m_pose.wrist), knee = now(m_pose.knee), ankle = now(m_pose.ankle);

        // They stand with their arms stretched out. The back of the elbow then looks outward on the bike, and the palm down.
        set(joint("Shoulder"), side + "upper_arm", limb(old("Shoulder"), old("Elbow"), BACK, now(shoulder), elbow, outward));
        set(joint("Elbow"), side + "forearm", limb(old("Elbow"), old("Wrist"), BACK, elbow, wrist, outward));
        const Vec3f hand = RR_vec3Sub(now(m_pose.fingertip), wrist), old_hand = RR_vec3Sub(old("Middle_Base"), old("Wrist"));
        Bend bend = stiff(old("Wrist"), old_hand, BACK, wrist, hand, outward);
        set(joint("Wrist"), side + "forearm", bend);
        // The fingers go around the handlebar.
        for (const auto& [name, down] : {std::pair{"Middle_Base", 1.2f}, std::pair{"Middle", 2.4f}}) {
            const float reach = std::sqrt(hand.x * hand.x + hand.y * hand.y), angle = std::atan2(-hand.z, reach) + down;
            const Vec3f to = {hand.x / reach * std::cos(angle), hand.y / reach * std::cos(angle), -std::sin(angle)};
            const Vec3f start = bend.place(old(name));
            bend = stiff(old(name), old_hand, BACK, start, to, outward);
            set(joint(name), side + "forearm", bend);
        }

        // The front of a bent knee looks away from the line between hip and ankle.
        const Vec3f bow = RR_vec3Sub(knee, RR_vec3Scale(RR_vec3Add(now(hip), ankle), 0.5f));
        set(joint("Hip"), side + "thigh", limb(old("Hip"), old("Knee"), AHEAD, now(hip), knee, bow));
        set(joint("Knee"), side + "lower_leg", limb(old("Knee"), old("Ankle"), AHEAD, knee, ankle, bow));
        set(joint("Ankle"), side + "lower_leg", stiff(old("Ankle"), RR_vec3Sub(old("Ball"), old("Ankle")), UP, ankle, RR_vec3Sub(now(m_pose.toe), ankle), RR_vec3Sub(knee, ankle)));
    }

    const std::vector<Joint>& m_joints;
    const RestPose& m_pose;
    float m_size = 1;
    std::vector<Bend> m_bends;
    std::vector<std::string> m_parts;
};

}  // namespace

CharacterReader::CharacterReader(GameDisc& disc) : m_disc(disc), m_common(disc.read("art/chars/global.p3d")) {}

std::optional<std::string> CharacterReader::read(const std::string& name, Seat seat) const {
    const File file(m_disc.read("art/chars/" + name + "_m.p3d"));
    const std::vector<Joint> joints = jointsOf(file);
    Poser poser(joints, seat == Seat::SPORT ? SPORT_POSE : CRUISER_POSE);
    if (!poser.bend()) {
        return std::nullopt;
    }
    SceneLooks looks;
    looks.add(file, CHARACTER_FILE);
    looks.add(m_common, COMMON_FILE);
    std::map<std::string, GlbWriter> body;
    for (const Chunk& chunk : file.chunks()) {
        if (chunk.kind != SKIN) {
            continue;
        }
        for (const MeshPart& mesh : readMesh(chunk)) {
            if (mesh.holds.size() != mesh.corners.size()) {
                return std::nullopt;
            }
            for (const auto& triangle : mesh.triangles) {
                std::map<std::string, std::array<HeldCorner, 3>> parts;
                std::array<GlbCorner, 3> corners;
                for (std::size_t i = 0; i < 3; i++) {
                    // They go round the other way with our axes.
                    const std::uint32_t number = triangle[(3 - i) % 3];
                    const Corner& corner = mesh.corners[number];
                    corners[i] = {oursToGlb(poser.place(toOurs(corner.place), mesh.holds[number])), corner.u, 1 - corner.v};
                    for (const auto& [part, held] : poser.partsOf(mesh.holds[number])) {
                        parts[part][i].held = held;
                    }
                }
                for (auto& [part, cut] : parts) {
                    for (std::size_t i = 0; i < 3; i++) {
                        cut[i].corner = corners[i];
                    }
                    const std::vector<GlbCorner> left = cutOut(cut);
                    if (left.empty()) {
                        continue;
                    }
                    GlbWriter& glb = body.try_emplace(part, false).first->second;
                    const std::optional<GlbMaterial> material = looks.materialOf(mesh.shader, CHARACTER_FILE, glb);
                    for (std::size_t i = 2; material && i < left.size(); i++) {
                        glb.addTriangle(*material, {left[0], left[i - 1], left[i]});
                    }
                }
            }
        }
    }
    std::erase_if(body, [](const auto& part) { return part.second.empty(); });
    return body.empty() ? std::nullopt : std::optional(GlbWriter::writeAll(body));
}
