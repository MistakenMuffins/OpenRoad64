// Everything the game takes from the player's ROM. It is converted once at start-up; after that the
// ROM is gone, and the game finds things by name:
//
//     const Model* blimp = assets.models.find(baseId(MODEL_BLIMP));
//
// Mods add theirs to the same lists, as "my_mod:model_chopper". Sounds and songs are apart: see sound.hpp.
#pragma once

#include <set>
#include <cstdint>
#include <optional>
#include <vector>

#include "animation.hpp"
#include "asset_names.hpp"
#include "core/text_id.hpp"
#include "credits.hpp"
#include "font.hpp"
#include "game/object_lights.hpp"
#include "texture_windows.hpp"
#include "game/riders/styles.hpp"
#include "model.hpp"
#include "ride_tuning.hpp"
#include "rom_data.hpp"
#include "texture.hpp"
#include "track.hpp"
#include "world_map.hpp"

struct Assets {
    ContentList<Model> models;
    ContentList<Texture> textures;  // of models, the ground, people and letters
    ContentList<Texture> sprites;   // pictures for the screen: menus, signs, smoke
    ContentList<Font> fonts;
    WorldMap world;  // the original has only this one; all its tracks are in it
    ContentList<Track> tracks;
    ContentList<Animation> animations;  // of riders, pedestrians and weapons
    ContentList<BikeTuning> bike_tunings;  // by bike: "base:bike_dumoto_500"
    ContentList<BikeStats> bike_stats;     // the same
    WindowsByTexture windows;                   // of the walls of buildings, from their files in objects
    std::set<TextId> ignore_light;               // the same things that object_lights has: always as bright as by day
    ObjectLights object_lights;                  // not from the ROM: see program/object_files.hpp
    RideTuning ride_tuning;                // for all of them
    RiderTables riders;                    // of the computer
    std::vector<CreditLine> credits;

    int left_out = 0;  // damaged ones; the log says which
};

// Checks the ROM, converts everything and frees the ROM. Nothing if it isn't Road Rash 64.
std::optional<Assets> loadAssets(std::vector<std::uint8_t> rom_file);

// Only the conversion. Never fails: what is damaged is left out.
Assets convertAssets(RomBytes rom);

// The textures of a skin, one of the 68 that people can wear.
constexpr int SKIN_COUNT = 68;
TextId skinTexture(int skin, SkinPicture picture);
