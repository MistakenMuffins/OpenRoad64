// A rider, a pedestrian or a weapon that plays an animation in the viewer, on a bike if wanted.
#pragma once

#include <vector>

#include "animation/rider_animation.hpp"
#include "program/drawing.hpp"

class RiderPreview {
public:
    static constexpr auto NO_ANIMATION = static_cast<AnimNumber>(-1);
    static constexpr auto NO_BIKE = static_cast<ModelNumber>(-1);

    explicit RiderPreview(const Drawing& drawing);

    // Whether it is the body of a rider or a pedestrian, and of a rider.
    static bool hasAnimations(ModelNumber figure);
    static bool canRide(ModelNumber figure);
    static ModelNumber figureFor(AnimNumber animation);  // who shows it, or which weapon if nobody does

    // The one that was chosen, if it suits this body.
    AnimNumber animationOf(ModelNumber figure) const;
    void changeAnimation(ModelNumber figure, int direction);
    void changeBike(int direction);
    ModelNumber bike() const { return m_bike < 0 ? NO_BIKE : m_bikes[m_bike]; }
    const Model* bikeUnder(ModelNumber figure) const;  // null without one
    void changeSpeed(int direction);
    float speed() const;

    void restart() { m_seconds = 0; }
    void update(AnimNumber animation, float seconds);
    void step(AnimNumber animation, int direction);  // by one of the original's frames; stops it
    float seconds(AnimNumber animation) const;
    float length(AnimNumber animation) const;  // in seconds

    // Puts the figure into the scene, with its weapon and bike.
    void fillScene(Scene& scene, ModelNumber figure, AnimNumber animation, int skin, int level) const;

    bool plays = true;
    bool is_mirrored = false;

private:
    static std::vector<AnimNumber> animationsOf(ModelNumber figure);
    const Model* find(ModelNumber number) const { return m_drawing.assets.models.find(baseId(number)); }
    const BikeTuning* tuningOf(ModelNumber bike) const;
    float place(AnimNumber animation) const;
    void moveTo(AnimNumber animation, float seconds);

    const Drawing& m_drawing;
    AnimationSet m_animations;
    std::vector<ModelNumber> m_bikes;  // that one can sit on
    int m_bike = -1;                   // in m_bikes
    AnimNumber m_animation = NO_ANIMATION;
    float m_seconds = 0;
    int m_speed = 3;
    WheelPoses m_wheels;
};
