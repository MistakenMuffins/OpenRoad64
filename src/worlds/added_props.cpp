#include "added_props.hpp"

#include <algorithm>
#include <cmath>

namespace {

constexpr float HALF_IN_METRES = 0.005f;  // of centimetres

// So far it reaches from its middle, as seen from above.
float reachOf(const ObjectKind& kind, const Vec3f& scale) {
    const float width = std::fabs(static_cast<float>(kind.width_cm)) * scale.x * HALF_IN_METRES;
    const float depth = std::fabs(static_cast<float>(kind.depth_cm)) * scale.y * HALF_IN_METRES;
    const float aside = RR_vec2Length({kind.box_foot.x * scale.x, kind.box_foot.y * scale.y});
    return aside + (kind.is_box ? std::sqrt(width * width + depth * depth) : width);
}

}  // namespace

std::optional<int> solidKindOf(const WorldMap& map, const TextId& model) {
    const auto found = std::ranges::find_if(map.object_kinds, [&](const ObjectKind& kind) { return kind.model == model && !kind.is_pickup && !kind.only_moves; });
    return found != map.object_kinds.end() ? std::optional(static_cast<int>(found - map.object_kinds.begin())) : std::nullopt;
}

Vec3f possibleScale(const ObjectKind& kind, Vec3f scale) {
    if (!kind.is_box) {
        scale.y = scale.x;
    }
    return scale;
}

SceneryItem sceneryOf(const WorldMap& map, int kind, const WorldProp& prop) {
    constexpr float CM = 0.01f;
    const ObjectKind& of = map.object_kinds[static_cast<std::size_t>(kind)];
    SceneryItem item;
    item.model = prop.model;
    item.kind = kind;
    item.faces_camera = of.group == ObjectGroup::TREES;
    item.position = prop.position;
    item.rotation = prop.rotation();
    item.scale = possibleScale(of, prop.scale);
    item.height = static_cast<float>(of.height_cm) * CM * item.scale.z;
    // Most of the original's own have twice what they reach.
    item.radius = reachOf(of, item.scale) * 2;
    return item;
}

std::optional<SquarePlace> squareAt(const WorldMap& map, float x, float y) {
    const int half = map.width * map.cell_size / 2;
    const int square_size = map.cell_size / WorldCell::SQUARES;
    const auto from_corner = [&](float place) { return static_cast<int>(std::floor(place * GROUND_UNITS_PER_METRE)) + half; };
    const int across = from_corner(x), ahead = from_corner(y);
    const int size = map.width * map.cell_size;
    if (across < 0 || ahead < 0 || across >= size || ahead >= size) {
        return std::nullopt;
    }
    const std::size_t cell = static_cast<std::size_t>(across / map.cell_size) * static_cast<std::size_t>(map.width) + static_cast<std::size_t>(ahead / map.cell_size);
    const auto square = [&](int place) { return static_cast<std::size_t>(std::min(place % map.cell_size / square_size, WorldCell::SQUARES - 1)); };
    return map.cells[cell].exists ? std::optional(SquarePlace{cell, square(across) * WorldCell::SQUARES + square(ahead)}) : std::nullopt;
}

bool addProp(const WorldMap& map, const WorldProp& prop, const CellToChange& change) {
    constexpr float BIKE_REACH = 2;  // from the square that a bike counts to, in metres
    const std::optional<int> kind = solidKindOf(map, prop.model);
    const std::optional<SquarePlace> home = squareAt(map, prop.position.x, prop.position.y);
    if (!kind || !home) {
        return false;
    }
    SceneryItem item = sceneryOf(map, *kind, prop);
    const float reach = reachOf(map.object_kinds[static_cast<std::size_t>(*kind)], item.scale) + BIKE_REACH;
    const float step = static_cast<float>(map.cell_size) / (WorldCell::SQUARES * GROUND_UNITS_PER_METRE);
    // All squares that it reaches into, by cell.
    std::vector<SquarePlace> places;
    const int steps = static_cast<int>(std::ceil(2 * reach / step));
    for (int i = 0; i <= steps; i++) {
        for (int j = 0; j <= steps; j++) {
            const auto at = [&](float middle, int number) { return std::min(middle - reach + static_cast<float>(number) * step, middle + reach); };
            const std::optional<SquarePlace> place = squareAt(map, at(prop.position.x, i), at(prop.position.y, j));
            const auto is_same = [&](const SquarePlace& other) { return other.cell == place->cell && other.square == place->square; };
            if (place && std::ranges::none_of(places, is_same)) {
                places.push_back(*place);
            }
        }
    }
    if (map.object_kinds[static_cast<std::size_t>(*kind)].width_cm == 0) {  // only to be seen
        change(home->cell).scenery.push_back(item);
        return true;
    }
    std::ranges::stable_sort(places, {}, &SquarePlace::cell);
    for (std::size_t i = 0; i < places.size(); i++) {
        WorldCell& cell = change(places[i].cell);
        if (i == 0 || places[i - 1].cell != places[i].cell) {
            item.is_here = places[i].cell == home->cell;
            cell.scenery.push_back(item);
        }
        // Lists are pieces of one row, so a longer one goes to its end.
        ListPart& list = cell.squares[places[i].square].scenery;
        const auto first = static_cast<std::uint32_t>(cell.scenery_numbers.size());
        for (std::uint32_t old = 0; old < list.count; old++) {
            const std::uint32_t number = cell.scenery_numbers[list.first + old];
            cell.scenery_numbers.push_back(number);
        }
        cell.scenery_numbers.push_back(static_cast<std::uint32_t>(cell.scenery.size() - 1));
        list = {first, list.count + 1};
    }
    return true;
}
