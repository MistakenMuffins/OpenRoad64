#include "race_sound/page_sounds.hpp"

#include <algorithm>
#include <iterator>
#include <string_view>

namespace {

struct PageSound {
    std::string_view name;
    void (*play)(RaceSfx& sfx);
};
constexpr PageSound SOUNDS[] = {
    {"notice", RR_sfxNotice},
    {"race_won", RR_sfxRaceWon},
    {"race_qualified", RR_sfxRaceQualified},
    {"race_lost", RR_sfxRaceLost},
    {"game_over", RR_sfxGameOver},
    {"busted_by_man", [](RaceSfx& sfx) { RR_sfxBusted(sfx, CopPicture::MALE); }},
    {"busted_by_woman", [](RaceSfx& sfx) { RR_sfxBusted(sfx, CopPicture::FEMALE); }},
    {"wrecked", RR_sfxWrecked},
    {"batteries", RR_sfxStatBatteries},
    {"accidents", RR_sfxStatAccidents},
    {"hit_and_runs", RR_sfxStatHitAndRuns},
    {"resisted", RR_sfxStatResisted},
    {"assaulted", RR_sfxStatAssaulted},
    {"most_wanted", RR_sfxStatMostWanted},
    {"punching_bag", RR_sfxStatPunchingBag},
    {"weapons", RR_sfxStatWeapons},
    {"cage_rattler", RR_sfxStatCageRattler},
    {"lightning_rod", RR_sfxStatLightningRod},
};

}  // namespace

bool playPageSound(RaceSfx& sfx, const std::string& name) {
    const auto* const found = std::ranges::find(SOUNDS, std::string_view(name), &PageSound::name);
    if (found == std::end(SOUNDS)) {
        return false;
    }
    sfx.frame++;  // it chooses between two sounds
    found->play(sfx);
    sfx.playing.clear();  // they stay in the middle
    return true;
}
