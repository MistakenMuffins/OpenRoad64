#include "mods/lua_pieces.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/things/motion.hpp"

int givePieces(ScriptState& state, const Args& args, std::span<const PlacedPiece> pieces, const TextId& model, const Quat& rotation) {
    constexpr int STEPS_PER_PIECE = 50;  // for its table
    constexpr float DEGREES = 180 / PI;
    args.expectCount(0);
    state.sandbox.useSteps(static_cast<int>(pieces.size()) * STEPS_PER_PIECE);
    const Rotation turned = rotationOf(rotation);
    sol::state_view lua = state.sandbox.lua();
    sol::table list = lua.create_table(static_cast<int>(pieces.size()));
    for (const PlacedPiece& piece : pieces) {
        list.add(lua.create_table_with("model", model.text(), "x", piece.place.x, "y", piece.place.y, "z", piece.place.z, "heading", turned.heading * DEGREES, "pitch", turned.pitch * DEGREES, "roll", turned.roll * DEGREES,
                                       "length", piece.size.x, "width", piece.size.y, "height", piece.size.z, "wheel", piece.is_wheel, "hidden", piece.is_hidden));
    }
    return giveBack(args, list);
}

PieceMask piecesFromLua(const CallName& call, const sol::object& given, std::size_t count) {
    if (given.get_type() != sol::type::table) {
        fail("{} needs a list of numbers, such as {{ 2, 3 }}, got {}", call.text(), describe(given));
    }
    PieceMask pieces = 0;
    for (const auto& [key, value] : given.as<sol::table>()) {
        const float number = toFloat(call, "a list of numbers", value);
        if (!(number >= 1 && number <= static_cast<float>(count)) || number != std::floor(number)) {
            fail("{}: there is no piece {}, only {}", call.text(), describe(value), count);
        }
        pieces |= PieceMask(1) << (static_cast<int>(number) - 1);
    }
    return pieces;
}

void hidePieces(const Args& args, std::size_t count, PieceMask& hidden) {
    const sol::object given = args.only();
    hidden = given.get_type() == sol::type::lua_nil ? 0 : piecesFromLua(args.call(), given, count);
}
