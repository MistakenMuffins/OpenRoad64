// What blinks on a thing's own pictures, such as the blue and red lamps of the police and those of the ambulance: the original
// draws them into textures with a few frames. Their places are worked out from the model and its textures, so a mod's police
// car has them too. Each becomes a light of LightKind::BLINKER, which blinks as its picture does.
#pragma once

#include <cstdint>
#include <vector>

#include "assets/model.hpp"
#include "game/object_lights.hpp"

struct Blinker {
    ObjectLight light;
    std::uint32_t on_frames = 0;  // a bit for each frame of the picture in which it shines
    int frame_count = 1, frame_ms = 1;

    bool isOn(double seconds) const;  // of Scene::seconds
};

// The large ones of a model at rest. Several close together that blink alike are one.
std::vector<Blinker> findBlinkers(const Model& model, const ContentList<Texture>& textures);
