#include "own_models.hpp"

#include <algorithm>
#include <cmath>

#include "assets/glb.hpp"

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
    if (object != nullptr) {
        size = object->size.value_or(size);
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
