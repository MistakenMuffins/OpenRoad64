// What turns in the menus: a bike, with its rider if there is to be one, the island with a race's way on it, and the Big Game's
// trophy with its money. A script gets them as pictures with the ID of the bike, the track or the trophy's model:
// draw.picture("base:bike_dumoto_500", x, y).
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
    // How wide and high the pictures are in a menu, for all with the original's camera.
    static constexpr float UNITS = 200, ISLAND_UNITS = 280, TROPHY_UNITS = 240;

    // Takes what it needs of the assets.
    void take(Assets& assets, const Content& content);
    bool has(const TextId& id) const { return unitsOf(id) > 0; }
    float unitsOf(const TextId& id) const;  // 0 for what isn't one of them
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
        std::vector<Vec3f> dots;    // on the island
        Vec3f start, finish;
        float goal = 0;             // turned so far, its middle is in front
    };
    std::optional<Vec3f> onIsland(const Vec2f& place) const;
    void takeRiders(Assets& assets);
    const Model* riderOn(const Bike& bike, int rider);
    void drawBike(const Bike& bike, int rider, double seconds);
    void drawWay(const Way& way, double seconds);
    void drawTrophy(double seconds);
    const Texture* texture(const TextId& id) const { return m_textures.contains(id) ? &m_textures.at(id) : nullptr; }

    std::map<TextId, Bike> m_bikes;
    std::map<ModelNumber, Model> m_riders;  // their parts have the pictures of whom they showed last
    std::map<TextId, Way> m_ways;
    std::optional<Model> m_island, m_trophy, m_money;
    std::map<TextId, Texture> m_textures;
    std::map<SpriteNumber, Texture> m_signs;
    ModelPicture m_picture{800};
    ModelPicture m_map{840};  // the island is larger
    float m_map_turn = 0;     // what is in it, as it soon stands still
    std::size_t m_map_dots = 0;
    TextId m_shown;
    double m_shown_since = 0, m_seconds = 0;
    float m_turn = 0;  // of the island
};
