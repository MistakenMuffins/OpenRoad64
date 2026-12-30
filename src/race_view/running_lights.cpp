#include "running_lights.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>

namespace {

constexpr float NEAR = 0.6f;  // metres from the board that a light can be to belong to it

// How different frame `number` is from the first one, moved so far: 0 is the same.
double difference(const Texture& texture, int number, float u, float v) {
    const int across = static_cast<int>(std::lround(u * static_cast<float>(texture.width))), down = static_cast<int>(std::lround(v * static_cast<float>(texture.height)));
    const std::uint8_t* const frame = texture.pixels.data() + texture.frameBytes() * static_cast<std::size_t>(number);
    const auto wrapped = [](int at, int size) { return ((at % size) + size) % size; };
    std::int64_t sum = 0;
    for (int y = 0; y < texture.height; y++) {
        for (int x = 0; x < texture.width; x++) {
            const std::uint8_t* const now = frame + 4 * (y * texture.width + x);
            const std::uint8_t* const first = texture.pixels.data() + 4 * (wrapped(y - down, texture.height) * texture.width + wrapped(x - across, texture.width));
            sum += std::abs(now[0] - first[0]) + std::abs(now[1] - first[1]) + std::abs(now[2] - first[2]);
        }
    }
    return static_cast<double>(sum) / (texture.width * texture.height);
}

}  // namespace

PictureRun runOf(const Texture& texture) {
    constexpr double MUCH_LESS = 0.5;  // the pixels of a small picture don't move by whole ones, so something is always left
    constexpr int FEWEST = 3;          // with two frames left and right are the same
    if (texture.frame_count < FEWEST || !texture.repeats) {
        return {};
    }
    const float step = 1 / static_cast<float>(texture.frame_count);
    const auto allFrames = [&](const PictureRun& run) {
        double sum = 0;
        for (int number = 1; number < texture.frame_count; number++) {
            sum += difference(texture, number, run.u * static_cast<float>(number), run.v * static_cast<float>(number));
        }
        return sum;
    };
    PictureRun best;
    double least = allFrames({}) * MUCH_LESS;
    for (const PictureRun& run : {PictureRun{step, 0}, {-step, 0}, {0, step}, {0, -step}}) {
        if (const double left = allFrames(run); left < least) {
            least = left;
            best = run;
        }
    }
    return best;
}

bool RunningLights::findPath(const ObjectLight& light, const DetailLevel& level, const std::map<TextId, PictureRun>& runs, const ContentList<Texture>& textures, Path& path) {
    float nearest = NEAR;
    for (const ModelPart& part : level.parts) {
        const auto found = runs.find(part.texture);
        if (found == runs.end()) {
            continue;
        }
        const Texture* const texture = textures.find(part.texture);
        const PictureRun run = found->second;
        const auto along = [&run](const Vertex& vertex) { return run.u != 0 ? vertex.u : vertex.v; };
        const auto beside = [&run](const Vertex& vertex) { return run.u != 0 ? vertex.v : vertex.u; };
        struct Face {
            Vec3f normal, round;
            float distance = 0, begin = 0, end = 0, on = 0;
            float side_begin = 0, side_end = 0, side_on = 0;  // the same at right angles to the way of the picture
        };
        std::vector<Face> faces;  // the triangles of a board that look the same way are one
        for (std::uint32_t i = part.first_index; i + 2 < part.first_index + part.index_count; i += 3) {
            const Vertex* const corners[] = {&level.vertices[level.indices[i]], &level.vertices[level.indices[i + 1]], &level.vertices[level.indices[i + 2]]};
            const Vec3f from = placeAtRest(level, part.bone, corners[0]->position);
            const Vec3f a = RR_vec3Sub(placeAtRest(level, part.bone, corners[1]->position), from), b = RR_vec3Sub(placeAtRest(level, part.bone, corners[2]->position), from);
            const float au = corners[1]->u - corners[0]->u, av = corners[1]->v - corners[0]->v, bu = corners[2]->u - corners[0]->u, bv = corners[2]->v - corners[0]->v;
            const float turned = au * bv - bu * av;
            Vec3f normal = RR_vec3Cross(a, b);
            if (std::abs(turned) < 1e-6f || RR_vec3Length(normal) < 1e-6f) {
                continue;
            }
            RR_vec3Normalize(normal);
            // How the place on the board changes over one width of the picture, and over one height of it.
            const Vec3f width = RR_vec3Scale(RR_vec3Sub(RR_vec3Scale(a, bv), RR_vec3Scale(b, av)), 1 / turned);
            const Vec3f height = RR_vec3Scale(RR_vec3Sub(RR_vec3Scale(b, au), RR_vec3Scale(a, bu)), 1 / turned);
            const Vec3f &whole = run.u != 0 ? width : height, &side = run.u != 0 ? height : width;
            const Vec3f to_light = RR_vec3Sub(light.position, from);
            const auto [low, high] = std::minmax({along(*corners[0]), along(*corners[1]), along(*corners[2])});
            const auto [side_low, side_high] = std::minmax({beside(*corners[0]), beside(*corners[1]), beside(*corners[2])});
            const auto same = std::ranges::find_if(faces, [&](const Face& face) { return RR_vec3Dot(face.normal, normal) > 0.99f; });
            if (same != faces.end()) {
                same->begin = std::min(same->begin, low);
                same->end = std::max(same->end, high);
                same->side_begin = std::min(same->side_begin, side_low);
                same->side_end = std::max(same->side_end, side_high);
                continue;
            }
            // Without a slant the way of the picture is at right angles to its other one, as on all of the original's boards.
            faces.push_back({normal, whole, RR_vec3Dot(to_light, normal), low, high, along(*corners[0]) + RR_vec3Dot(to_light, whole) / RR_vec3LengthSq(whole),
                             side_low, side_high, beside(*corners[0]) + RR_vec3Dot(to_light, side) / RR_vec3LengthSq(side)});
        }
        for (const Face& face : faces) {
            constexpr float BEHIND = 0.05f;
            if (face.distance < -BEHIND || std::abs(face.distance) > nearest || face.on < face.begin || face.on > face.end || face.side_on < face.side_begin || face.side_on > face.side_end) {
                continue;
            }
            nearest = std::abs(face.distance);
            const float direction = run.u + run.v > 0 ? 1.0f : -1.0f;
            path.round = RR_vec3Scale(face.round, direction);
            path.on = face.on * direction;
            path.begin = std::min(face.begin * direction, face.end * direction);
            path.end = std::max(face.begin * direction, face.end * direction);
            path.frame_count = texture->frame_count;
            path.frame_ms = std::max(static_cast<int>(std::lround(texture->frame_seconds * 1000)), 1);
        }
    }
    return nearest < NEAR;
}

RunningLights::RunningLights(std::vector<ObjectLight> lights, const Model& model, const ContentList<Texture>& textures) : m_lights(std::move(lights)) {
    std::map<TextId, PictureRun> runs;  // only of those that run
    for (std::size_t i = 0; i < (model.levels.empty() || m_lights.empty() ? 0 : model.levels.front().parts.size()); i++) {
        const TextId& id = model.levels.front().parts[i].texture;
        const Texture* const texture = runs.contains(id) ? nullptr : textures.find(id);
        if (const PictureRun run = texture != nullptr ? runOf(*texture) : PictureRun(); run.runs()) {
            runs[id] = run;
        }
    }
    for (std::size_t i = 0; i < m_lights.size() && !runs.empty(); i++) {
        Path path;
        path.light = i;
        if (findPath(m_lights[i], model.levels.front(), runs, textures, path)) {
            m_paths.push_back(path);
        }
    }
    addRhythms(model, textures);
    if (model.movesByItself() && std::ranges::any_of(m_lights, [&](const ObjectLight& light) { return light.bone > 0 && static_cast<std::size_t>(light.bone) < model.levels.front().bones.size(); })) {
        Model moving;
        moving.levels.emplace_back().bones = model.levels.front().bones;
        moving.motions = model.motions;
        moving.turns = model.turns;
        m_moving = std::make_shared<const Model>(std::move(moving));
    }
}

// Each has that of the nearest blinker of the thing's pictures. One that is on none has its own: half a second on and half a
// second off, and those that have another colour than the first one shine in between.
void RunningLights::addRhythms(const Model& model, const ContentList<Texture>& textures) {
    constexpr float FARTHEST = 0.7f;  // metres
    if (std::ranges::find(m_lights, LightKind::BLINKER, &ObjectLight::kind) == m_lights.end()) {
        return;
    }
    const std::vector<Blinker> on_pictures = findBlinkers(model, textures);
    std::optional<LightColor> first;
    for (std::size_t i = 0; i < m_lights.size(); i++) {
        const ObjectLight& light = m_lights[i];
        if (light.kind != LightKind::BLINKER) {
            continue;
        }
        const auto distanceTo = [&light](const Blinker& blinker) { return RR_vec3Distance(blinker.light.position, light.position); };
        const auto nearest = std::ranges::min_element(on_pictures, {}, distanceTo);
        if (nearest != on_pictures.end() && distanceTo(*nearest) < FARTHEST) {
            m_blinkers.emplace_back(i, *nearest);
            continue;
        }
        if (!first) {
            first = light.color;
        }
        m_blinkers.emplace_back(i, Blinker{light, light.color == *first ? 1u : 2u, 2, std::max(static_cast<int>(std::lround(light.blink_seconds * 500)), 1)});
    }
}

bool RunningLights::hasSignals() const { return std::ranges::any_of(m_lights, isSignal, &ObjectLight::kind); }

std::span<const ObjectLight> RunningLights::at(double seconds, const PartClock* parts, int phase) const {
    const bool moves = m_moving != nullptr && parts != nullptr;
    if (m_paths.empty() && m_blinkers.empty() && !moves) {
        return m_lights;
    }
    m_now = m_lights;
    for (std::size_t i = 0; moves && i < m_now.size(); i++) {
        if (m_now[i].bone > 0) {
            const PartMove move = partNow(*m_moving, m_now[i].bone, *parts, phase);
            m_now[i].position = move.place(m_now[i].position);
            m_now[i].way = RR_quatRotate(move.rotation, m_now[i].way);
        }
    }
    std::vector<std::size_t> gone;
    for (const Path& path : m_paths) {
        const auto time_ms = static_cast<std::uint64_t>(std::max(seconds, 0.0) * 1000);  // as the shader does it
        const auto frame = static_cast<int>(time_ms / static_cast<std::uint64_t>(path.frame_ms) % static_cast<std::uint64_t>(path.frame_count));
        // On a board that shows the picture two and a half times the arrow comes back after three.
        const float rounds = std::max(std::ceil(path.end - path.begin - 0.02f), 1.0f);
        const float ran = std::fmod(path.on - path.begin + static_cast<float>(frame) / static_cast<float>(path.frame_count), rounds);
        if (path.begin + ran > path.end + 0.02f) {
            gone.push_back(path.light);
            continue;
        }
        ObjectLight& light = m_now[path.light];
        light.position = RR_vec3Add(light.position, RR_vec3Scale(path.round, path.begin + ran - path.on));
    }
    for (const auto& [number, blinker] : m_blinkers) {
        if (!blinker.isOn(seconds)) {
            gone.push_back(number);
        }
    }
    std::ranges::sort(gone);
    for (auto light = gone.rbegin(); light != gone.rend(); ++light) {
        m_now.erase(m_now.begin() + static_cast<std::ptrdiff_t>(*light));
    }
    return m_now;
}
