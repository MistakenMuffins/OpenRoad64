#include "own_models.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"

std::optional<ObjectKind> kindOf(const TextId& id, std::string_view glb, const WorldModel* object, std::string& problem) {
    const std::optional<GlbModel> read = checkGlb(glb, problem);
    if (!read) {
        return std::nullopt;
    }
    const Vec3f &lowest = read->model.lowest, &highest = read->model.highest;
    // It is around the origin of the model, which stands on the ground.
    Vec3f size = {2 * std::max(std::fabs(lowest.x), std::fabs(highest.x)), 2 * std::max(std::fabs(lowest.y), std::fabs(highest.y)), std::max(highest.z, 0.0f)};
    ObjectKind kind;
    kind.model = id;
    kind.group = ObjectGroup::LARGE;
    kind.is_box = true;
    if (read->collision) {
        const Vec3f &low = read->collision->lowest, &high = read->collision->highest;
        size = RR_vec3Sub(high, low);
        kind.box_foot = {(low.x + high.x) / 2, (low.y + high.y) / 2, low.z};
    }
    if (object != nullptr) {
        if (object->size) {
            size = *object->size;
            kind.box_foot = {};
        }
        kind.is_box = object->shape != ModelShape::POST;
        if (object->shape == ModelShape::NONE) {
            return kind;
        }
    }
    const auto centimetres = [](float metres) { return std::clamp(static_cast<int>(std::lround(metres * 100)), 1, static_cast<int>(WorldModel::LARGEST * 100)); };
    kind.width_cm = centimetres(kind.is_box ? size.x : std::max(size.x, size.y));
    kind.depth_cm = kind.is_box ? centimetres(size.y) : 0;
    kind.height_cm = centimetres(size.z);
    return kind;
}

std::vector<std::string> partsOf(std::span<const ModelTurn> turns) {
    std::vector<std::string> parts;
    std::ranges::transform(turns, std::back_inserter(parts), &ModelTurn::part);
    return parts;
}

std::vector<std::string> setTurns(GlbModel& model, std::span<const ModelTurn> turns) {
    std::vector<std::string> missing;
    const std::vector<Bone>& bones = model.model.levels.front().bones;
    for (const ModelTurn& turn : turns) {
        const auto name = std::find(model.bone_names.begin() + 1, model.bone_names.end(), turn.part);
        if (name == model.bone_names.end()) {
            missing.push_back(turn.part);
            continue;
        }
        const int bone = static_cast<int>(name - model.bone_names.begin());
        Quat parent;
        for (int i = bones[static_cast<std::size_t>(bone)].parent; i != Bone::NONE; i = bones[static_cast<std::size_t>(i)].parent) {
            parent = RR_quatMul(bones[static_cast<std::size_t>(i)].rotation, parent);
        }
        Vec3f axis = RR_quatRotate({-parent.x, -parent.y, -parent.z, parent.w}, turn.axis);
        RR_vec3Normalize(axis);
        std::erase_if(model.model.turns, [bone](const PartTurn& own) { return own.bone == bone; });  // what its name says
        model.model.turns.push_back({bone, axis, turn.speed * PI / 180, turn.with_wind});
    }
    return missing;
}

std::optional<WorldModel> objectOf(const Mod& mod, const TextId& model) {
    const auto file = mod.files.find(WORLD_FILE);
    std::vector<std::string> problems;  // the world itself reports them
    const std::optional<WorldFile> world = file != mod.files.end() && mod.info.kind == ModKind::GAMEPLAY ? readWorld(file->second, problems) : std::nullopt;
    const auto found = world ? std::ranges::find(world->objects, model, &WorldModel::model) : std::vector<WorldModel>::const_iterator();
    return world && found != world->objects.end() ? std::optional(*found) : std::nullopt;
}

std::vector<TextId> modelsIn(const Mod& mod) {
    constexpr std::string_view START = "models/model_", END = ".glb";
    std::vector<TextId> models;
    for (auto file = mod.files.lower_bound(std::string(START)); file != mod.files.end() && file->first.starts_with(START); ++file) {
        if (file->first.ends_with(END)) {
            const std::string name = file->first.substr(file->first.find('/') + 1);
            if (const std::optional<TextId> id = TextId::parse(mod.info.id + ":" + name.substr(0, name.size() - END.size()))) {
                models.push_back(*id);
            }
        }
    }
    return models;
}
