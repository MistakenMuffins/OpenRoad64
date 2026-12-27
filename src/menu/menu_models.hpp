// What turns in the menus: a bike, with its rider if there is to be one, and the island with a race's way on it. A script gets them as pictures with the ID of the
// bike or the track: draw.picture("base:bike_dumoto_500", x, y).
#pragma once

#include <map>
#include <optional>
#include <vector>

#include "assets/assets.hpp"
#include "game/riders/figure.hpp"
#include "game/world.hpp"
#include "model_picture.hpp"

class MenuModels {
public:
    static constexpr float UNITS = 160;  // how wide and high the pictures are in a menu

    // Takes what it needs of the assets.
    void take(Assets& assets, const Content& content);
    bool has(const TextId& id) const { return m_bikes.contains(id) || (m_ways.contains(id) && m_island); }
    // As it is at that time. The same one stays until something else is drawn.
    // `rider`: who sits on a bike, from 1 as the menus count them; 0: nobody.
    const ModelPicture& draw(const TextId& id, int rider, double seconds);

private:
    struct Bike {
        Model model;
        bool is_cruiser = false;
        bool is_police = false;
        Vec3f seat;  // where its rider's model stands
    };
    struct Way {
        std::vector<Vec3f> points;  // on the island
        float goal = 0;             // turned so far, its middle is in front
    };
    std::optional<Vec3f> onIsland(const Vec2f& place) const;
    void takeRiders(Assets& assets);
    const Model* riderOn(const Bike& bike, int rider);
    void drawBike(const Bike& bike, int rider, double seconds);
    void drawWay(const Way& way, double seconds);

    std::map<TextId, Bike> m_bikes;
    std::map<ModelNumber, Model> m_riders;  // their parts have the pictures of whom they showed last
    std::map<TextId, Way> m_ways;
    std::optional<Model> m_island;
    std::map<TextId, Texture> m_textures;
    std::map<SpriteNumber, Texture> m_signs;
    ModelPicture m_picture{640};
    TextId m_shown;
    double m_shown_since = 0, m_seconds = 0;
    float m_turn = 0;  // of the island
};
