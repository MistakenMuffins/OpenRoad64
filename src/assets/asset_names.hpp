// The names of everything in the ROM. They all stand in one list, asset_names.inc, one line each:
//
//     MODEL(281, MODEL_BLIMP, "blimp01.bmp")
//
// Everything else follows from the constant:
//     in code         MODEL_BLIMP, with the original's number as its value
//     as a TextId     base:model_blimp      see baseId()
//     file in a mod   models/model_blimp.*  see mod_assets.hpp
//
// To rename something, change its line and where the constant is used. Later kinds get a
// macro in the list and an enum here, and work the same.
#pragma once

#include <span>
#include <string>
#include <string_view>

#include "core/text_id.hpp"

#define MODEL(number, name, original_name) name = number,
#define TEXTURE(number, name, original_name)
#define SPRITE(number, name, original_name)
#define FONT(number, name, original_name)
#define TRACK(number, name, original_name)
#define ANIM(number, name, original_name)
#define SOUND(number, name, original_name)
#define SONG(number, name, original_name)
enum ModelNumber : int {
#include "asset_names.inc"
};
#undef MODEL
#undef TEXTURE
#undef SPRITE
#undef FONT
#undef TRACK
#undef ANIM
#undef SOUND
#undef SONG

#define MODEL(number, name, original_name)
#define TEXTURE(number, name, original_name) name = number,
#define SPRITE(number, name, original_name)
#define FONT(number, name, original_name)
#define TRACK(number, name, original_name)
#define ANIM(number, name, original_name)
#define SOUND(number, name, original_name)
#define SONG(number, name, original_name)
enum TextureNumber : int {
#include "asset_names.inc"
};
#undef MODEL
#undef TEXTURE
#undef SPRITE
#undef FONT
#undef TRACK
#undef ANIM
#undef SOUND
#undef SONG

#define MODEL(number, name, original_name)
#define TEXTURE(number, name, original_name)
#define SPRITE(number, name, original_name) name = number,
#define FONT(number, name, original_name)
#define TRACK(number, name, original_name)
#define ANIM(number, name, original_name)
#define SOUND(number, name, original_name)
#define SONG(number, name, original_name)
enum SpriteNumber : int {
#include "asset_names.inc"
};
#undef MODEL
#undef TEXTURE
#undef SPRITE
#undef FONT
#undef TRACK
#undef ANIM
#undef SOUND
#undef SONG

#define MODEL(number, name, original_name)
#define TEXTURE(number, name, original_name)
#define SPRITE(number, name, original_name)
#define FONT(number, name, original_name) name = number,
#define TRACK(number, name, original_name)
#define ANIM(number, name, original_name)
#define SOUND(number, name, original_name)
#define SONG(number, name, original_name)
enum FontNumber : int {
#include "asset_names.inc"
};
#undef MODEL
#undef TEXTURE
#undef SPRITE
#undef FONT
#undef TRACK
#undef ANIM
#undef SOUND
#undef SONG

#define MODEL(number, name, original_name)
#define TEXTURE(number, name, original_name)
#define SPRITE(number, name, original_name)
#define FONT(number, name, original_name)
#define TRACK(number, name, original_name) name = number,
#define ANIM(number, name, original_name)
#define SOUND(number, name, original_name)
#define SONG(number, name, original_name)
enum TrackNumber : int {
#include "asset_names.inc"
};
#undef MODEL
#undef TEXTURE
#undef SPRITE
#undef FONT
#undef TRACK
#undef ANIM
#undef SOUND
#undef SONG

#define MODEL(number, name, original_name)
#define TEXTURE(number, name, original_name)
#define SPRITE(number, name, original_name)
#define FONT(number, name, original_name)
#define TRACK(number, name, original_name)
#define ANIM(number, name, original_name) name = number,
#define SOUND(number, name, original_name)
#define SONG(number, name, original_name)
enum AnimNumber : int {
#include "asset_names.inc"
};
#undef MODEL
#undef TEXTURE
#undef SPRITE
#undef FONT
#undef TRACK
#undef ANIM
#undef SOUND
#undef SONG

#define MODEL(number, name, original_name)
#define TEXTURE(number, name, original_name)
#define SPRITE(number, name, original_name)
#define FONT(number, name, original_name)
#define TRACK(number, name, original_name)
#define ANIM(number, name, original_name)
#define SOUND(number, name, original_name) name = number,
#define SONG(number, name, original_name)
enum SoundNumber : int {
#include "asset_names.inc"
};
#undef MODEL
#undef TEXTURE
#undef SPRITE
#undef FONT
#undef TRACK
#undef ANIM
#undef SOUND
#undef SONG

#define MODEL(number, name, original_name)
#define TEXTURE(number, name, original_name)
#define SPRITE(number, name, original_name)
#define FONT(number, name, original_name)
#define TRACK(number, name, original_name)
#define ANIM(number, name, original_name)
#define SOUND(number, name, original_name)
#define SONG(number, name, original_name) name = number,
enum SongNumber : int {
#include "asset_names.inc"
};
#undef MODEL
#undef TEXTURE
#undef SPRITE
#undef FONT
#undef TRACK
#undef ANIM
#undef SOUND
#undef SONG

enum class AssetKind { MODEL, TEXTURE, SPRITE, FONT, TRACK, ANIM, SOUND, SONG };

// One line of the list.
struct AssetName {
    AssetKind kind;
    int number;
    std::string_view name;           // "MODEL_BLIMP"
    std::string_view original_name;  // of the texture, or of a model's first texture; a track's title; or empty
};
std::span<const AssetName> assetNames();
bool isGameModel(const TextId& id);
bool isGameAsset(const TextId& id);  // of any kind

// "base:model_blimp" for MODEL_BLIMP. A number that isn't in the list gives "base:model_4711".
TextId baseId(AssetKind kind, int number);
inline TextId baseId(ModelNumber number) { return baseId(AssetKind::MODEL, number); }
inline TextId baseId(TextureNumber number) { return baseId(AssetKind::TEXTURE, number); }
inline TextId baseId(SpriteNumber number) { return baseId(AssetKind::SPRITE, number); }
inline TextId baseId(FontNumber number) { return baseId(AssetKind::FONT, number); }
inline TextId baseId(TrackNumber number) { return baseId(AssetKind::TRACK, number); }
inline TextId baseId(AnimNumber number) { return baseId(AssetKind::ANIM, number); }
inline TextId baseId(SoundNumber number) { return baseId(AssetKind::SOUND, number); }
inline TextId baseId(SongNumber number) { return baseId(AssetKind::SONG, number); }

// What an asset's file is called in a mod, without the ending: "models/model_blimp". The folder is
// the name's first word with an s.
std::string assetPath(const TextId& id);
