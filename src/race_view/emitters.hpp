// What comes out of mods' models by itself: the smoke of a chimney, sparks, or an effect of the mod's own. A model has these places
// in its file, see ModelEmitter.
//
//     emitters.emit(effects, id, model, thing, clock, seconds, eyes);   // for each such thing and each picture
//
// Nothing is kept for a thing, so it can come, go and move as it likes.
#pragma once

#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "animation/moving_parts.hpp"
#include "effects.hpp"
#include "object_lights.hpp"

class ModelEmitters {
public:
    explicit ModelEmitters(const EffectKinds* kinds = nullptr) : m_kinds(kinds) {}

    // `id` is the model's. What is wrong with its emitters the log says once.
    void emit(Effects& to, const TextId& id, const Model& model, const LitThing& thing, const PartClock& clock, float seconds, std::span<const Vec3f> eyes);

private:
    struct Ready {
        std::size_t number;  // in Model::emitters
        std::shared_ptr<const EffectKind> kind;
        float size = 1;
    };
    const EffectKinds* m_kinds;
    std::map<TextId, std::vector<Ready>> m_ready;
};

// The effect that an emitter's own properties ask for. `size`: how many times as large as it is. Nothing if there is something wrong:
// then `problem` says what.
std::optional<EffectKind> effectOf(const ModelEmitter& emitter, const EffectKinds* kinds, float& size, std::string& problem);
