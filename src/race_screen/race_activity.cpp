#include "race_activity.hpp"

#include "core/lang.hpp"

namespace {

// As the HUD counts them: without the police and those who ride beside the race.
bool countsInRace(const Rider& rider) { return !rider.info.is_cop && !rider.is_beside_race; }

bool hasPlace(const Rider& rider, const World& world) {
    const bool has_places = world.rules.mode != GameMode::TAG && world.rules.mode != GameMode::FREE_ROAM;
    return has_places && countsInRace(rider) && world.race.is_set_up && world.race.phase != RacePhase::COUNTDOWN;
}

}  // namespace

DiscordActivity raceActivity(RaceDriver& driver, const RaceChoices& choices) {
    if (choices.demo) {
        return {langText("discord.menus"), ""};
    }
    const World& world = driver.world();
    const TrackKind* const track = world.content.tracks.find(world.track);
    const std::string track_name = track != nullptr ? langText(track->name_key) : world.track.text();
    if (driver.replay() != nullptr) {
        return {langText("discord.replay"), track_name};
    }
    std::string mode = world.rules.is_big_game ? langText("main.big_game") : modeLabel(world.rules.mode);
    if (driver.hasOthers()) {
        mode = langText("discord.online", {{"mode", mode}});
    }
    // On a split screen everybody has another place.
    const Rider* const rider = driver.ownRiders().size() == 1 ? world.riders.find(driver.ownRiders().front()) : nullptr;
    if (rider == nullptr || !hasPlace(*rider, world)) {
        return {track_name, mode};
    }
    int count = 0;
    for (const auto [id, other] : world.riders) {
        count += countsInRace(other) ? 1 : 0;
    }
    const int place = rider->place != 0 ? static_cast<int>(rider->place) : rider->order + 1;
    return {track_name, langText("discord.place", {{"mode", mode}, {"place", std::to_string(place)}, {"count", std::to_string(count)}})};
}
