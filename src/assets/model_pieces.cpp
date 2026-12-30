#include "model_pieces.hpp"

#include <algorithm>
#include <map>
#include <numeric>
#include <tuple>

namespace {

int rootOf(std::vector<int>& parents, int corner) {
    while (parents[static_cast<std::size_t>(corner)] != corner) {
        int& parent = parents[static_cast<std::size_t>(corner)];
        parent = parents[static_cast<std::size_t>(parent)];
        corner = parent;
    }
    return corner;
}

}  // namespace

ModelPieces findPieces(const DetailLevel& level) {
    // Corners at the same place are one, whatever their pictures.
    std::vector<int> parents(level.vertices.size());
    std::iota(parents.begin(), parents.end(), 0);
    const auto join = [&](int a, int b) { parents[static_cast<std::size_t>(rootOf(parents, a))] = rootOf(parents, b); };
    std::map<std::tuple<int, float, float, float>, int> corners;
    for (const ModelPart& part : level.parts) {
        for (std::uint32_t i = part.first_index; i < part.first_index + part.index_count; i++) {
            const auto corner = static_cast<int>(level.indices[i]);
            const Vec3f& place = level.vertices[level.indices[i]].position;
            join(corner, corners.try_emplace({part.bone, place.x, place.y, place.z}, corner).first->second);
            join(corner, static_cast<int>(level.indices[i - i % 3]));
        }
    }

    struct Found {
        int root = 0;
        ThingPiece piece;
        float area = 0;
    };
    std::vector<Found> found;
    for (const ModelPart& part : level.parts) {
        for (std::uint32_t i = part.first_index; i + 2 < part.first_index + part.index_count; i += 3) {
            const int root = rootOf(parents, static_cast<int>(level.indices[i]));
            auto of = std::ranges::find(found, root, &Found::root);
            Vec3f places[3];
            for (std::uint32_t c = 0; c < 3; c++) {
                places[c] = placeAtRest(level, part.bone, level.vertices[level.indices[i + c]].position);
            }
            if (of == found.end()) {
                found.push_back({.root = root, .piece = {places[0], places[0], level.bones[static_cast<std::size_t>(part.bone)].is_wheel}, .area = 0});
                of = found.end() - 1;
            }
            for (const Vec3f& place : places) {
                Vec3f &low = of->piece.lowest, &high = of->piece.highest;
                low = {std::min(low.x, place.x), std::min(low.y, place.y), std::min(low.z, place.z)};
                high = {std::max(high.x, place.x), std::max(high.y, place.y), std::max(high.z, place.z)};
            }
            of->area += RR_vec3Length(RR_vec3Cross(RR_vec3Sub(places[1], places[0]), RR_vec3Sub(places[2], places[0]))) / 2;
        }
    }
    std::ranges::stable_sort(found, std::ranges::greater(), &Found::area);

    ModelPieces pieces;
    std::map<int, std::uint8_t> numbers;  // by root
    for (std::size_t i = 0; i < found.size() && i < MOST_LOOSE_PIECES; i++) {
        pieces.all.push_back(found[i].piece);
        numbers[found[i].root] = static_cast<std::uint8_t>(i);
    }
    for (std::size_t i = 0; i < level.vertices.size(); i++) {
        const auto number = numbers.find(rootOf(parents, static_cast<int>(i)));
        pieces.of_corners.push_back(number != numbers.end() ? number->second : 0);
    }
    return pieces;
}
