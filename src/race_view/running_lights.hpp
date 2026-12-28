// Lights on a picture that runs, as the arrow does over the boards at side roads: they run with it, so that they stay on what
// shines there. It is only looks, and by the same clock as the picture.
//
//     const RunningLights running(lights, model, textures);     // once for each thing
//     addSignals(scene.lights, running.at(scene.seconds), ...);  // for each picture
#pragma once

#include <map>
#include <span>
#include <vector>

#include "core/text_id.hpp"
#include "assets/model.hpp"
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

    // Now. Without those on an arrow that has just run off the board.
    std::span<const ObjectLight> at(double seconds) const;

private:
    // Of a light on a board with such a picture.
    struct Path {
        std::size_t light = 0;
        Vec3f round;                      // the way of the picture until it is the same again
        float begin = 0, end = 1, on = 0;  // the board's ends and the light on it, in rounds
        int frame_count = 1, frame_ms = 1;
    };
    static bool findPath(const ObjectLight& light, const DetailLevel& level, const std::map<TextId, PictureRun>& runs, const ContentList<Texture>& textures, Path& path);

    std::vector<ObjectLight> m_lights;
    std::vector<Path> m_paths;
    mutable std::vector<ObjectLight> m_now;  // so that it isn't made anew for each picture
};
