#include "race_sound/engine_sfx.hpp"

#include "assets/ride_tuning.hpp"

namespace {

constexpr int FIRST_POLICE_BIKE = 27;

// s_engine_sounds
constexpr EngineSfx ENGINES[] = {
    {SOUND_ENGINE_0_START, SOUND_ENGINE_0_IDLE, SOUND_ENGINE_0_RUN, SOUND_ENGINE_0_RUN, SOUND_SCRAPE_SPORT, SOUND_SLIDE, SOUND_SLIDE_OFF_ROAD,
     0.8f, 0.55f, 0.4f, 0.65f, 0.45f, 0.3f, -18, 3, -18, 3, 200},
    {SOUND_ENGINE_1_START, SOUND_ENGINE_1_IDLE, SOUND_ENGINE_1_RUN, SOUND_ENGINE_1_RUN, SOUND_SCRAPE_SPORT, SOUND_SLIDE, SOUND_SLIDE_OFF_ROAD,
     0.8f, 0.5f, 0.4f, 0.6f, 0.5f, 0.3f, -18, 3, -18, 3, 200},
    {SOUND_ENGINE_2_START, SOUND_ENGINE_2_IDLE, SOUND_ENGINE_2_RUN, SOUND_ENGINE_2_RUN, SOUND_SCRAPE_CRUISER, SOUND_SLIDE, SOUND_SLIDE_OFF_ROAD,
     0.8f, 0.55f, 0.4f, 0.9f, 0.75f, 0.5f, -18, 3, -18, 3, 200},
    {SOUND_ENGINE_2_START, SOUND_ENGINE_2_IDLE, SOUND_ENGINE_3_RUN, SOUND_ENGINE_3_RUN, SOUND_SCRAPE_CRUISER, SOUND_SLIDE, SOUND_SLIDE_OFF_ROAD,
     0.8f, 0.55f, 0.4f, 1.0f, 0.8f, 0.6f, -18, 3, -18, 3, 200},
    {SOUND_ENGINE_4_START, SOUND_ENGINE_4_IDLE, SOUND_ENGINE_4_RUN, SOUND_ENGINE_4_RUN, SOUND_SCRAPE_CRUISER, SOUND_SLIDE, SOUND_SLIDE_OFF_ROAD,
     1.0f, -0.4f, 0.4f, 0.9f, 0.75f, 0.5f, -6, 12, -6, 12, 150},
    {SOUND_ENGINE_5_START, SOUND_ENGINE_5_IDLE, SOUND_ENGINE_5_RUN, SOUND_ENGINE_5_RUN, SOUND_SCRAPE_CRUISER, SOUND_SLIDE, SOUND_SLIDE_OFF_ROAD,
     1.0f, -0.9f, 0.4f, 1.2f, 1.2f, 0.8f, -24, 0, -24, 0, 200},
};

// g_engine_sfx, by the original's numbers for the bikes. 22 is an unused bike without sounds.
constexpr int ENGINE_OF_BIKE[BIKE_KIND_COUNT] = {
    0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1,  // the Thrashers' range
    2, 3, 2, 3, 2, 3, 2, 3, 2, 3, 0,     // the Rumblers'
    4, 0, 5, 5,                          // Scootster, DMG 750, Executioner, Hammerhead
    0, 1, 2, 3, 0,                       // the police's
};

int bikeNumberOf(const World& world, const Rider& rider) {
    const int number = bikeNumber(rider.bike);
    if (number >= 0) {
        return number;
    }
    const BikeKind* const kind = world.content.bikes.find(rider.bike);
    return kind != nullptr ? bikeNumber(kind->looks_like) : -1;
}

}  // namespace

const EngineSfx& engineSfxOf(const World& world, const Rider& rider) {
    const int number = bikeNumberOf(world, rider);
    return ENGINES[number >= 0 ? ENGINE_OF_BIKE[number] : 0];
}

bool isPoliceBike(const World& world, const Rider& rider) { return bikeNumberOf(world, rider) >= FIRST_POLICE_BIKE; }
