#include "figures.hpp"

#include <algorithm>
#include <string>

#include "assets/asset_names.hpp"

RiderFigure originalFigure(int number) {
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

TextId riderModel(SeatKind seat, const RiderFigure& figure) {
    if (seat == SeatKind::CRUISER) {
        return baseId(figure.is_woman ? MODEL_RIDER_CRUISER_WOMAN : MODEL_RIDER_CRUISER_MAN);
    }
    return baseId(figure.is_woman ? MODEL_RIDER_SPORT_WOMAN : MODEL_RIDER_SPORT_MAN);
}

TextId bikeModel(const TextId& bike) {
    std::string name = bike.text();
    const std::size_t colon = name.find(':');
    if (colon == std::string::npos) {
        return {};
    }
    return TextId::parse(name.insert(colon + 1, "model_")).value_or(TextId());
}
