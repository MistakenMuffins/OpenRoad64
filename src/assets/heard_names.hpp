// The names of what is made of several assets, or of none: groups of sounds, and effects such as sparks. Mods can use and
// change them by these names, like the assets in asset_names.hpp. The lists stand where they are used: SoundList in
// audio/sound_lists.hpp, ParticleKind in race_view/particles.hpp.
#pragma once

#include <string_view>

#include "core/text_id.hpp"

constexpr std::string_view SOUND_GROUPS[] = {
    "base:landing_sounds", "base:crash_sounds", "base:blow_sounds", "base:smack_sounds", "base:spray_sounds", "base:zap_sounds", "base:swing_sounds", "base:wrecked_sounds",
    "base:busted_sounds", "base:busted_by_man_sounds", "base:busted_by_woman_sounds",
    "base:sport_man_light_cries", "base:sport_woman_light_cries", "base:cruiser_man_light_cries", "base:cruiser_woman_light_cries",
    "base:sport_man_hard_cries", "base:sport_woman_hard_cries", "base:cruiser_man_hard_cries", "base:cruiser_woman_hard_cries",
    "base:sport_man_knocked_out_cries", "base:sport_woman_knocked_out_cries", "base:cruiser_man_knocked_out_cries", "base:cruiser_woman_knocked_out_cries",
    "base:policeman_shouts", "base:policewoman_shouts",
};
constexpr std::string_view GAME_EFFECTS[] = {
    "base:effect_clods", "base:effect_clod_puff", "base:effect_dust", "base:effect_smoke", "base:effect_water", "base:effect_bark",
    "base:effect_wood", "base:effect_grass", "base:effect_sparks", "base:effect_mace", "base:effect_zap",
};

// Where it is in such a list; -1 if it isn't.
template <std::size_t COUNT>
constexpr int numberIn(const std::string_view (&names)[COUNT], const TextId& id) {
    for (std::size_t i = 0; i < COUNT; i++) {
        if (names[i] == id.text()) {
            return static_cast<int>(i);
        }
    }
    return -1;
}
