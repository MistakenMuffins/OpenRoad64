#include "taken_from_view.hpp"

#include <algorithm>

bool TakenFromView::has(std::uint32_t thing) const { return std::ranges::binary_search(m_taken, thing); }

bool TakenFromView::update(Scene& scene, std::span<const std::uint32_t> taken) {
    if (std::ranges::equal(m_taken, taken)) {
        return false;
    }
    m_taken.assign(taken.begin(), taken.end());
    std::erase_if(m_models, [&](const auto& hidden) {
        const auto& [thing, model] = hidden;
        const bool is_back = !has(thing);
        if (is_back) {
            scene.instances[m_places[thing]].model = model;
        }
        return is_back;
    });
    for (const std::uint32_t thing : m_taken) {
        if (thing < m_places.size() && m_places[thing] != NOT_SHOWN && !m_models.contains(thing)) {
            // The renderer leaves out what has no model, and all other instances keep their numbers.
            m_models[thing] = std::exchange(scene.instances[m_places[thing]].model, ModelId());
        }
    }
    return true;
}
