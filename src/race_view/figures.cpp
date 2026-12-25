#include "figures.hpp"

#include <string>

#include "assets/asset_names.hpp"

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
