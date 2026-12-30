// The loose pieces of bikes and objects in Lua, with the same words for both: pieces() and setHiddenPieces(numbers).
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <span>

#include "game/core/quat.hpp"
#include "game/things/thing_pieces.hpp"
#include "mods/lua_api.hpp"
#include "mods/lua_args.hpp"

// `model` and `rotation`: of the thing that they belong to.
int givePieces(ScriptState& state, const Args& args, std::span<const PlacedPiece> pieces, const TextId& model, const Quat& rotation);
// { 1, 3 }: their numbers in that list, from 1 to `count`.
PieceMask piecesFromLua(const CallName& call, const sol::object& given, std::size_t count);
// The only value: such a list, or nil for none.
void hidePieces(const Args& args, std::size_t count, PieceMask& hidden);
