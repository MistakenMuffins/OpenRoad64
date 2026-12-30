// Lights on a picture that runs, as the arrow does over the boards at side roads: they run with it, so that they stay on what
// shines there. And blinkers, which go on and off with the picture that they are on. It is only looks, and by the same clock as
// the picture.
//
//     const RunningLights running(lights, model, textures);     // once for each thing
//     addSignals(scene.lights, running.at(scene.seconds), ...);  // for each picture
#pragma once

#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "core/text_id.hpp"
#include "animation/moving_parts.hpp"
#include "assets/model.hpp"
#include "blinkers.hpp"
#include "game/object_lights.hpp"

// How far a picture has run after each of its frames, in parts of its width and height: 1 / 12 to the left is {-1 / 12, 0}. In all
// its frames it runs once through. {0, 0} for one that doesn't run, or only blinks.
struct PictureRun {
    float u = 0, v = 0;
    bool runs() const { return u != 0 || v != 0; }
};
PictureRun runOf(const Texture& texture);

class RunningLights {
public:
    RunningLights() = default;
    // The lights are where they are in the picture's first frame, which is how the Object Editor shows it.
    RunningLights(std::vector<ObjectLight> lights, const Model& model, const ContentList<Texture>& textures);

    // Now. Without those on an arrow that has just run off the board, and without the blinkers that are dark.
    // With `parts` those on a part that moves by itself are where it is.
    std::span<const ObjectLight> at(double seconds, const PartClock* parts = nullptr, int phase = 0) const;

    bool hasSignals() const;
    bool hasBlinkers() const { return !m_blinkers.empty(); }

private:
    // Of a light on a board with such a picture.
    struct Path {
        std::size_t light = 0;
        Vec3f round;                      // the way of the picture until it is the same again
        float begin = 0, end = 1, on = 0;  // the board's ends and the light on it, in rounds
        int frame_count = 1, frame_ms = 1;
    };
    static bool findPath(const ObjectLight& light, const DetailLevel& level, const std::map<TextId, PictureRun>& runs, const ContentList<Texture>& textures, Path& path);

    void addRhythms(const Model& model, const ContentList<Texture>& textures);

    std::vector<ObjectLight> m_lights;
    std::vector<Path> m_paths;
    std::vector<std::pair<std::size_t, Blinker>> m_blinkers;  // by the number of the light
    std::shared_ptr<const Model> m_moving;  // its bones and how they move, if there are lights on them
    mutable std::vector<ObjectLight> m_now;  // so that it isn't made anew for each picture
};
