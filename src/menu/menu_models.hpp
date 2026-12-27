// What turns in the menus: a bike, and the island with a race's way on it. A script gets them as pictures with the ID of the
// bike or the track: draw.picture("base:bike_dumoto_500", x, y).
#pragma once

#include <map>
#include <optional>
#include <vector>

#include "assets/assets.hpp"
#include "game/world.hpp"
#include "model_picture.hpp"

class MenuModels {
public:
    static constexpr float UNITS = 160;  // how wide and high the pictures are in a menu

    // Takes what it needs of the assets.
    void take(Assets& assets, const Content& content);
    bool has(const TextId& id) const { return m_bikes.contains(id) || (m_ways.contains(id) && m_island); }
    // As it is at that time. The same one stays until something else is drawn.
    const ModelPicture& draw(const TextId& id, double seconds);

private:
    struct Way {
        std::vector<Vec3f> points;  // on the island
        float goal = 0;             // turned so far, its middle is in front
    };
    std::optional<Vec3f> onIsland(const Vec2f& place) const;
    void drawBike(const Model& bike, double seconds);
    void drawWay(const Way& way, double seconds);

    std::map<TextId, Model> m_bikes;
    std::map<TextId, Way> m_ways;
    std::optional<Model> m_island;
    std::map<TextId, Texture> m_textures;
    std::map<SpriteNumber, Texture> m_signs;
    ModelPicture m_picture{640};
    TextId m_shown;
    double m_shown_since = 0, m_seconds = 0;
    float m_turn = 0;  // of the island
};
