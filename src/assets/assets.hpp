// Everything the game takes from the player's ROM. It is converted once at start-up; after that the
// ROM is gone, and the game finds things by name:
//
//     const Model* blimp = assets.models.find(baseId(MODEL_BLIMP));
//
// Mods add theirs to the same lists, as "my_mod:model_chopper". Sounds and songs are apart: see sound.hpp.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <vector>

#include "animation.hpp"
#include "asset_names.hpp"
#include "core/text_id.hpp"
#include "credits.hpp"
#include "font.hpp"
#include "game/object_lights.hpp"
#include "game/riders/styles.hpp"
#include "joints.hpp"
#include "game/things/thing_pieces.hpp"
#include "model.hpp"
#include "ride_tuning.hpp"
#include "rom_data.hpp"
#include "texture.hpp"
#include "texture_windows.hpp"
#include "track.hpp"
#include "world_map.hpp"

struct Assets {
    ContentList<Model> models;
    // Of each of them as it is in the ROM, also while a mod of this PC alone has replaced it: vehicles go by it in the race.
    std::map<TextId, ModelBox> model_boxes;
    std::map<TextId, std::vector<ThingPiece>> model_pieces;  // the same
    ContentList<Texture> textures;  // of models, the ground, people and letters
    ContentList<Texture> sprites;   // pictures for the screen: menus, signs, smoke
    ContentList<Font> fonts;
    WorldMap world;  // the original has only this one; all its tracks are in it
    ContentList<Track> tracks;
    ContentList<Animation> animations;  // of riders, pedestrians and weapons
    std::map<TextId, Animation> replaced_animations;  // the ROM's own, while a mod's are in their place
    std::array<Joints, FIGURE_KIND_COUNT> joints{};  // by FigureKind, as the ROM has them
    ContentList<BikeTuning> bike_tunings;  // by bike: "base:bike_dumoto_500"
    ContentList<BikeStats> bike_stats;     // the same
    // Not from the ROM: these three come from the files in objects, see program/object_files.hpp.
    WindowsByTexture windows;       // of the walls of buildings
    std::set<TextId> ignore_light;  // always as bright as by day; named as in ObjectLights
    std::map<TextId, float> vehicle_fronts;  // in degrees to the left of the model's x axis
    ObjectLights object_lights;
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
