#include "game/things/thing_pieces.hpp"

#include <algorithm>
#include <optional>

#include "game/things/moving_object.hpp"
#include "game/things/seats.hpp"
#include "game/world.hpp"

namespace {

const std::vector<ThingPiece>& piecesOfModel(const Content& content, const TextId& model) {
    static const std::vector<ThingPiece> s_none;
    if (!content.model_pieces) {
        return s_none;
    }
    const auto found = content.model_pieces->find(model);
    return found != content.model_pieces->end() ? found->second : s_none;
}

const TextId& modelOf(const World& world, const MovingObject& object) { return world.content.things->placed_models[static_cast<std::size_t>(object.kind)]; }

// `middle`: what of the model is at `place`.
std::vector<PlacedPiece> placed(const std::vector<ThingPiece>& pieces, const Vec3f& place, const Quat& rotation, const Vec3f& middle, float scale, PieceMask hidden) {
    std::vector<PlacedPiece> all;
    for (std::size_t i = 0; i < pieces.size(); i++) {
        const Vec3f from_place = RR_vec3Scale(RR_vec3Sub(pieces[i].middle(), middle), scale);
        all.push_back({RR_vec3Add(place, RR_quatRotate(rotation, from_place)), RR_vec3Scale(RR_vec3Sub(pieces[i].highest, pieces[i].lowest), scale), pieces[i].is_wheel, (hidden >> i & 1) != 0});
    }
    return all;
}

}  // namespace

TextId bikeModelOf(const World& world, const Rider& rider) {
    const BikeKind* const kind = world.content.bikes.find(rider.bike);
    return modelOfBike(kind != nullptr && !kind->looks_like.empty() ? kind->looks_like : rider.bike).value_or(TextId());
}

std::vector<PlacedPiece> piecesOf(const World& world, const Rider& rider) {
    return placed(piecesOfModel(world.content, bikeModelOf(world, rider)), rider.machine.draw_rear_pos, rider.machine.body.quat, {}, 1, rider.hidden_pieces);
}

std::vector<PlacedPiece> piecesOf(const World& world, const MovingObject& object) {
    return world.content.things ? placed(piecesOfModel(world.content, modelOf(world, object)), object.pos, object.turn, object.pieces_middle, object.scale, object.hidden_pieces) : std::vector<PlacedPiece>();
}

void showOnly(const World& world, MovingObject& object, PieceMask pieces) {
    constexpr float THINNEST = 0.01f;  // metres: some are flat
    const std::vector<ThingPiece>& all = piecesOfModel(world.content, modelOf(world, object));
    bool is_first = true;
    ThingPiece together;
    for (std::size_t i = 0; i < all.size(); i++) {
        if ((pieces >> i & 1) != 0) {
            const Vec3f &low = all[i].lowest, &high = all[i].highest;
            together.lowest = is_first ? low : Vec3f{std::min(together.lowest.x, low.x), std::min(together.lowest.y, low.y), std::min(together.lowest.z, low.z)};
            together.highest = is_first ? high : Vec3f{std::max(together.highest.x, high.x), std::max(together.highest.y, high.y), std::max(together.highest.z, high.z)};
            is_first = false;
        }
    }
    const Vec3f size = RR_vec3Sub(together.highest, together.lowest);
    object.hidden_pieces = ~pieces;
    object.pieces_middle = together.middle();
    object.pieces_size = {std::max(size.x, THINNEST), std::max(size.y, THINNEST), std::max(size.z, THINNEST)};
}
