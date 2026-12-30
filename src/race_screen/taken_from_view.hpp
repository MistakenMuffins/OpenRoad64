// Hides what mods have taken from beside the roads (World::taken_things), and shows it again when they give it back. All views and
// windows of a race have the same scene, so it is done once for them.
//
//     view.begin(places);                       // the scene is new
//     if (view.update(scene, world.taken_things)) { ... }   // in each picture; true if something has changed
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <utility>
#include <vector>

#include "render/scene.hpp"

class TakenFromView {
public:
    static constexpr std::size_t NOT_SHOWN = SIZE_MAX;

    // `places`: which of the scene's instances each of RoadThings::standing is, or NOT_SHOWN.
    void begin(std::vector<std::size_t> places) {
        m_places = std::move(places);
        m_taken.clear();
        m_models.clear();
    }
    bool update(Scene& scene, std::span<const std::uint32_t> taken);
    bool has(std::uint32_t thing) const;
    std::size_t placeOf(std::uint32_t thing) const { return thing < m_places.size() ? m_places[thing] : NOT_SHOWN; }

private:
    std::vector<std::size_t> m_places;
    std::vector<std::uint32_t> m_taken;           // the smallest first, as in the World
    std::map<std::uint32_t, ModelId> m_models;    // of those that are hidden
};
