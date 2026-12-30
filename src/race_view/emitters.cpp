#include "emitters.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/json.hpp"
#include "debug/log.hpp"
#include "game/core/quat.hpp"

namespace {

constexpr const char* CHIMNEY = "smoke";

// What an emitter is that says nothing about itself.
EffectKind chimneySmoke() {
    EffectKind smoke;
    smoke.per_second = 7;
    smoke.life = {3, 5};
    smoke.speed = {1, 1.8f};
    smoke.spread = 9;
    smoke.size = 0.8f;
    smoke.end_size = 3.4f;
    smoke.color = {0.55f, 0.55f, 0.55f, 0.55f};
    smoke.end_color = {0.7f, 0.7f, 0.7f, 0};
    smoke.spin = {5, 25};
    return smoke;
}

// Turns "up" into `way`.
Quat turnedFromUp(const Vec3f& way) {
    constexpr float SAME = 0.99999f;
    if (way.z > SAME) {
        return {0, 0, 0, 1};
    }
    if (way.z < -SAME) {
        return {1, 0, 0, 0};
    }
    Vec3f axis = {-way.y, way.x, 0};  // at right angles to both
    RR_vec3Normalize(axis);
    return RR_quatFromAxisAngle(axis, std::acos(std::clamp(way.z, -1.0f, 1.0f)));
}

}  // namespace

std::optional<EffectKind> effectOf(const ModelEmitter& emitter, const EffectKinds* kinds, float& size, std::string& problem) {
    size = 1;
    const std::optional<Json> settings = parseJson(emitter.settings, problem);
    const Json* const asked = settings ? settings->find("effect") : nullptr;
    const std::string* const name = asked != nullptr ? asked->as<std::string>() : nullptr;
    if (asked != nullptr && name == nullptr) {
        problem = "its 'effect' should be a name, such as \"sparks\" or \"my_mod:effect_fire\"";
        return std::nullopt;
    }
    std::optional<EffectKind> kind;
    if (name == nullptr || *name == CHIMNEY) {
        kind = chimneySmoke();
    } else {
        const std::optional<TextId> id = TextId::parse(name->find(':') == std::string::npos ? "base:effect_" + *name : *name);
        const EffectKind* const found = id ? findEffect(kinds, *id) : nullptr;
        if (found == nullptr) {
            problem = "there is no effect '" + *name + "'";
            return std::nullopt;
        }
        kind = *found;
    }
    const Json::Object* const changes = settings ? settings->as<Json::Object>() : nullptr;
    if (changes != nullptr && !changeEffect(*kind, *changes, size, problem)) {
        return std::nullopt;
    }
    if (kind->per_second <= 0) {
        problem = "its effect has no 'per_second', so nothing would come out of it";
        return std::nullopt;
    }
    return kind;
}

void ModelEmitters::emit(Effects& to, const TextId& id, const Model& model, const LitThing& thing, const PartClock& clock, float seconds, std::span<const Vec3f> eyes) {
    if (model.emitters.empty() || seconds <= 0) {
        return;
    }
    const auto [found, is_new] = m_ready.try_emplace(id);
    for (std::size_t i = 0; is_new && i < model.emitters.size(); i++) {
        std::string problem;
        float size = 1;
        if (std::optional<EffectKind> kind = effectOf(model.emitters[i], m_kinds, size, problem)) {
            found->second.push_back({i, std::make_shared<const EffectKind>(std::move(*kind)), size});
        } else {
            LOG_ERROR("mods", "{}, {}: {}", id.text(), model.emitters[i].name, problem);
        }
    }
    const Vec3f& scale = thing.scale;
    for (const Ready& ready : found->second) {
        const ModelEmitter& emitter = model.emitters[ready.number];
        const PartMove moved = partNow(model, emitter.bone, clock, thing.phase);
        const Vec3f place = moved.place(emitter.position), way = RR_quatRotate(moved.rotation, emitter.way);
        const Vec3f from_thing = RR_quatRotate(thing.rotation, {place.x * scale.x, place.y * scale.y, place.z * scale.z});
        const Effects::Source source = {{static_cast<float>(thing.place.x) + from_thing.x, static_cast<float>(thing.place.y) + from_thing.y, static_cast<float>(thing.place.z) + from_thing.z},
                                        RR_quatMul(thing.rotation, turnedFromUp(way)), {}};
        to.emit(ready.kind, source, ready.size * std::max({scale.x, scale.y, scale.z}), seconds, eyes);
    }
}
