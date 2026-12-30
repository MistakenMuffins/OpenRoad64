// The parts of mods' models that move by themselves: the blades of a windmill, or whatever is animated in the model's own file.
// They are only seen: what one crashes into stays as it is.
//
//     PartClock clock;
//     clock.advance(seconds, weather.wind);                        // each picture, by the race's time
//     instance.first_pose = addMovingPoses(scene, model, clock);   // for one thing
//     standing.pose(scene, clock);                                 // for all that stands around
#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "assets/model.hpp"
#include "render/scene.hpp"

struct PartClock {
    double seconds = 0;
    double wind_seconds = 0;  // go faster the more wind there is, but never stop

    void advance(double by, float wind) {
        constexpr double CALM = 0.3;  // how fast, compared with a storm
        seconds += by;
        wind_seconds += by * (CALM + (1 - CALM) * static_cast<double>(wind));
    }
};

// Moves the bones of a model that has such parts; `poses` are those of its only level of detail. Things with another `phase`
// move the same way, but not at the same time.
void moveParts(std::span<BonePose> poses, const Model& model, const PartClock& clock, int phase = 0);
// Returns Instance::first_pose: at rest for a model without such parts.
std::uint32_t addMovingPoses(Scene& scene, const Model& model, const PartClock& clock, int phase = 0);
// The same for one that shows the animation called `name` in its file, `seconds` after that began: over and over, or up to its end. Its other
// animations stand still then. Without such an animation as addMovingPoses().
std::uint32_t addAnimatedPoses(Scene& scene, const Model& model, std::string_view name, double seconds, const PartClock& clock, int phase = 0, bool stays = false);

// How far a part has moved from where it is at rest, in the model.
struct PartMove {
    Vec3f position;
    Quat rotation = {0, 0, 0, 1};

    Vec3f place(const Vec3f& at_rest) const { return RR_vec3Add(RR_quatRotate(rotation, at_rest), position); }
};
PartMove partNow(const Model& model, int bone, const PartClock& clock, int phase = 0);

// What stands in the world, where many things have the same model.
class StandingParts {
public:
    static constexpr int PHASES = 8;

    void clear() { m_moving.clear(); }
    // By its place, so that it is the same each time.
    static int phaseAt(const Vec3d& place);
    // The scene's instance with this number has this model, which has to stay.
    void add(std::size_t instance, const Model& model, const Vec3d& place);
    // For a scene that has no other poses.
    void pose(Scene& scene, const PartClock& clock) const;

private:
    struct Moving {
        std::size_t instance;
        const Model* model;
        int phase;
    };
    std::vector<Moving> m_moving;
};
