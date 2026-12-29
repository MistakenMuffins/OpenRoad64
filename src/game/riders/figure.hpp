// How a rider looks, and the original's own characters.
#pragma once

#include <algorithm>

#include "core/text_id.hpp"

// The bike decides whether somebody sits as on a sports bike or a cruiser.
struct RiderFigure {
    bool is_woman = false;
    int skin = 0;  // the clothes, 0 to 67: see UploadedAssets::skins
    bool operator==(const RiderFigure&) const = default;
};

// Another model for a rider, from a mod. Only looks: he rides, falls and is hit as before. Which one he has is Rider::model.
struct RiderModel {
    TextId sport, cruiser;  // by how he sits; the same if one does for both
};

// Other cries for a rider, from a mod: groups of sounds, by how bad it was. An empty one: his usual ones. Which voice he has is Rider::voice.
struct RiderVoice {
    TextId light, hard, knocked_out;
};

// The original's 45 characters: 10 men and 10 women for sports bikes, the same for cruisers, 5 of the
// police. Which rider has which number is in the decomp's src/ai/racer_profiles.c.
constexpr int ORIGINAL_SKIN_COUNT = 45;
constexpr int SKINS_PER_RANGE = 10;
constexpr int FIRST_POLICE_SKIN = 40;

constexpr RiderFigure originalFigure(int number) {
    constexpr bool MAN = false, WOMAN = true;
    // g_skins
    constexpr RiderFigure FIGURES[ORIGINAL_SKIN_COUNT] = {
        {MAN, 0},    {MAN, 1},    {MAN, 2},    {MAN, 3},    {MAN, 4},    {MAN, 5},    {MAN, 6},    {MAN, 7},    {MAN, 41},   {MAN, 42},
        {WOMAN, 33}, {WOMAN, 34}, {WOMAN, 35}, {WOMAN, 36}, {WOMAN, 37}, {WOMAN, 38}, {WOMAN, 39}, {WOMAN, 40}, {WOMAN, 8},  {WOMAN, 45},
        {MAN, 9},    {MAN, 10},   {MAN, 11},   {MAN, 12},   {MAN, 13},   {MAN, 14},   {MAN, 15},   {MAN, 16},   {MAN, 17},   {MAN, 46},
        {WOMAN, 18}, {WOMAN, 19}, {WOMAN, 20}, {WOMAN, 21}, {WOMAN, 22}, {WOMAN, 23}, {WOMAN, 24}, {WOMAN, 25}, {WOMAN, 26}, {WOMAN, 27},
        {MAN, 28},   {MAN, 29},   {WOMAN, 30}, {WOMAN, 31}, {WOMAN, 32},
    };
    return FIGURES[std::clamp(number, 0, ORIGINAL_SKIN_COUNT - 1)];
}

// The other way round; -1 for somebody whom the original doesn't have.
constexpr int originalNumber(const RiderFigure& figure) {
    for (int number = 0; number < ORIGINAL_SKIN_COUNT; number++) {
        if (originalFigure(number) == figure) {
            return number;
        }
    }
    return -1;
}
