#include "race_choices.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

#include "assets/asset_names.hpp"
#include "core/lang.hpp"
#include "game/core/random.hpp"
#include "game/riders/figure.hpp"
#include "game/weather_kinds.hpp"

namespace {

struct ShopBike {
    const char* bike;
    RaceLevel level;
};
// The original's shops (g_shop_bikes). Nobody sells the DMG 750; RR_bikeLevel counts it to level 5.
constexpr ShopBike SHOP_BIKES[] = {
    {"base:bike_dumoto_500", RaceLevel::LEVEL_1},      {"base:bike_firecracker_400", RaceLevel::LEVEL_1},
    {"base:bike_rattler_600", RaceLevel::LEVEL_1},     {"base:bike_razorback_650", RaceLevel::LEVEL_1},
    {"base:bike_firecracker_650", RaceLevel::LEVEL_2}, {"base:bike_dumoto_600", RaceLevel::LEVEL_2},
    {"base:bike_rattler_800", RaceLevel::LEVEL_2},     {"base:bike_razorback_750", RaceLevel::LEVEL_2},
    {"base:bike_firecracker_700", RaceLevel::LEVEL_3}, {"base:bike_dumoto_750", RaceLevel::LEVEL_3},
    {"base:bike_rattler_950", RaceLevel::LEVEL_3},     {"base:bike_razorback_900", RaceLevel::LEVEL_3},
    {"base:bike_firecracker_900", RaceLevel::LEVEL_4}, {"base:bike_dumoto_959", RaceLevel::LEVEL_4},
    {"base:bike_rattler_1100", RaceLevel::LEVEL_4},    {"base:bike_razorback_1200", RaceLevel::LEVEL_4},
    {"base:bike_scootster_125", RaceLevel::SCOOTER},   {"base:bike_executioner", RaceLevel::INSANITY},
    {"base:bike_hammerhead", RaceLevel::INSANITY},     {"base:bike_police_sport", RaceLevel::COP},
};

// g_career_races, g_scooter_tracks, g_insanity_tracks and g_cop_mode_tracks.
constexpr int LEVEL_BEGINS[] = {0, 6, 14, 22, 30, 38};
constexpr int SCOOTER_TRACKS[] = {49, 50, 51, 52, 53, 55, 56, 57, 46};
constexpr int INSANITY_TRACKS[] = {43, 44, 45, 47, 48, 54, 37, 46};
constexpr int COP_TRACKS[] = {31, 23, 15, 7, 1};

}  // namespace

RaceLevel shopLevel(const TextId& bike) {
    const auto found = std::ranges::find_if(SHOP_BIKES, [&](const ShopBike& entry) { return bike.text() == entry.bike; });
    return found == std::end(SHOP_BIKES) ? RaceLevel::LEVEL_5 : found->level;
}

std::vector<TextId> levelTracks(RaceLevel level, std::span<const TextId> roads) {
    std::vector<TextId> tracks;
    const auto add = [&](std::span<const int> numbers) {
        for (const int number : numbers) {
            if (const TextId id = baseId(AssetKind::TRACK, number); std::ranges::find(roads, id) != roads.end()) {
                tracks.push_back(id);
            }
        }
    };
    switch (level) {
        case RaceLevel::SCOOTER: add(SCOOTER_TRACKS); return tracks;
        case RaceLevel::INSANITY: add(INSANITY_TRACKS); return tracks;
        case RaceLevel::COP: add(COP_TRACKS); return tracks;
        default: break;
    }
    const auto number = static_cast<std::size_t>(level);
    for (int track = LEVEL_BEGINS[number]; track < LEVEL_BEGINS[number + 1]; track++) {
        add({&track, 1});
    }
    std::ranges::copy_if(roads, std::back_inserter(tracks), [](const TextId& id) { return !id.text().starts_with("base:"); });
    return tracks;
}

RaceLevel raceLevel(const RaceChoices& choices) {
    if (choices.level) {
        return *choices.level;
    }
    if (choices.mode == GameMode::COP) {
        return RaceLevel::COP;
    }
    const auto speed = [](RaceLevel level) { return level == RaceLevel::SCOOTER ? -1 : static_cast<int>(level); };  // the slowest
    RaceLevel fastest = shopLevel(choices.players[0].bike);
    for (int i = 1; i < choices.player_count; i++) {
        const RaceLevel level = shopLevel(choices.players[static_cast<std::size_t>(i)].bike);
        fastest = speed(level) > speed(fastest) ? level : fastest;
    }
    return fastest;
}

std::string levelLabel(RaceLevel level) {
    switch (level) {
        case RaceLevel::SCOOTER: return langText("race.level.scooter");
        case RaceLevel::INSANITY: return langText("race.level.insanity");
        case RaceLevel::COP: return langText("race.level.cop");
        default: return langText("race.level.number", {{"n", std::to_string(static_cast<int>(level) + 1)}});
    }
}

std::string modeLabel(GameMode mode) {
    // In the order of GameMode.
    constexpr const char* KEYS[] = {"race.mode.thrash",   "race.mode.one_lap",    "race.mode.three_laps", "race.mode.seven_laps",
                                    "race.mode.ped_hunt", "race.mode.deathmatch", "race.mode.tag",        "race.mode.cop",
                                    "race.mode.free_roam"};
    static_assert(std::size(KEYS) == GAME_MODE_COUNT);
    return langText(KEYS[static_cast<std::size_t>(mode)]);
}

// Only there the original lets one choose people and police.
static bool isRaceForOne(const RaceChoices& choices) {
    return (choices.mode == GameMode::THRASH || choices.mode == GameMode::COP) && choices.player_count == 1 && !choices.is_count_fixed;
}

float originalVehicles(const RaceChoices& choices) {
    if (choices.mode == GameMode::FREE_ROAM) {
        return 5;
    }
    if (choices.mode != GameMode::THRASH && choices.mode != GameMode::COP) {
        return 0;
    }
    const int players = choices.is_count_fixed ? 2 : choices.player_count;
    return players == 1 ? 1.5f : players == 2 ? 2.0f : 1.0f;
}

float originalPeople(const RaceChoices& choices) {
    if (choices.mode == GameMode::FREE_ROAM) {
        return 2.5f;
    }
    if (choices.mode == GameMode::PED_HUNT) {
        return 6;
    }
    return isRaceForOne(choices) ? 1.0f : 0.0f;
}

PoliceChoice usualPolice(int most_riders) {
    constexpr std::pair<int, float> AMOUNTS[] = {{0, 0.0f}, {1, 0.2f}, {2, 0.25f}, {3, 1.0f}, {5, 1.5f}, {8, 2.0f}, {15, 4.0f}, {30, 8.0f}};
    const auto* const found = std::ranges::find_if(AMOUNTS, [&](const auto& amount) { return amount.first >= most_riders; });
    return {most_riders, found != std::end(AMOUNTS) ? found->second : std::end(AMOUNTS)[-1].second};
}

PoliceChoice originalPolice(const RaceChoices& choices) { return isRaceForOne(choices) ? usualPolice(1) : PoliceChoice{}; }

RaceRules rulesOf(const RaceChoices& choices) {
    RaceRules rules;
    rules.mode = choices.mode;
    rules.level = raceLevel(choices);
    rules.steps_per_second = choices.physics.steps_per_second;
    rules.has_n64_jumps = choices.physics.has_n64_jumps;
    rules.wheelie_steps = choices.wheelie_steps;
    rules.handling = choices.handling;
    rules.computer_riders = choices.computer_riders;
    rules.vehicles_per_km = choices.vehicles_per_km.value_or(originalVehicles(choices));
    rules.people_per_km = choices.people_per_km.value_or(originalPeople(choices));
    const PoliceChoice police = choices.police.value_or(originalPolice(choices));
    rules.police.most_riders = police.most_riders;
    rules.police.per_km = police.per_km;
    rules.sun_height = choices.sun_height.value_or(rules.sun_height);
    // Whoever roams about stays for long, so there the sky doesn't stand still.
    constexpr float ROAM_DAY = 10, ROAM_WEATHER = 5;
    const bool is_roaming = choices.mode == GameMode::FREE_ROAM;
    rules.day_minutes = choices.day_minutes.value_or(is_roaming ? ROAM_DAY : 0.0f);
    rules.weather_minutes = choices.weather_minutes.value_or(is_roaming ? ROAM_WEATHER : 0.0f);
    rules.weather = choices.weather.value_or(Weather());
    rules.is_big_game = choices.big_game.has_value();
    rules.goes_on_without_players = !rules.is_big_game;
    rules.has_planned_vehicles = true;
    rules.has_bananas = !choices.big_game || choices.big_game->has_bananas;
    if (choices.mode == GameMode::COP) {
        rules.computer_riders.count = std::max(rules.computer_riders.count, 1);  // without anybody to chase it would be over at once
    }
    if (is_roaming) {
        rules.computer_riders.count = 0;  // these and the police only know the way along a track
        rules.police.most_riders = 0;
        rules.police.per_km = 0;
    }
    return rules;
}

void drawSky(RaceRules& rules, bool draws_time, bool draws_weather, std::uint32_t seed) {
    Random random = {seed};  // not the race's own: that would change the race itself
    const auto pick = [&random](const auto& list) { return list[static_cast<std::size_t>(RR_randI(random, static_cast<int>(list.size())))]; };
    if (draws_time) {
        rules.sun_height = pick(dayTimes()).sun_height;
    }
    if (draws_weather) {
        rules.weather = pick(weatherKinds()).weather;
    }
    rules.weather_seed = seed;
}

RiderFigure figureOf(const PlayerChoice& choice, const Content& content) {
    const BikeKind* const bike = content.bikes.find(choice.bike);
    const bool is_cruiser = bike != nullptr && bike->tuning.is_cruiser;
    return originalFigure(choice.rider + (is_cruiser ? RIDER_CHOICES : 0));
}

std::vector<SDL_JoystickID> connectedGamepads() {
    int count = 0;
    SDL_JoystickID* const found = SDL_GetGamepads(&count);
    std::vector<SDL_JoystickID> gamepads;
    if (found != nullptr) {
        gamepads.assign(found, found + count);
    }
    SDL_free(found);
    return gamepads;
}

void removePlayer(RaceChoices& choices, Controls& controls, int player) {
    const int last = choices.player_count - 1;
    for (int i = player; i < last; i++) {
        std::swap(choices.players[i], choices.players[i + 1]);
        std::swap(choices.persons[i], choices.persons[i + 1]);
        std::swap(controls.players[i], controls.players[i + 1]);
    }
    choices.players[last].rider = last;
    choices.players[last].device = DEVICE_AUTOMATIC;
    choices.players[last].name.clear();
    choices.persons[last] = choices.next_person++;
    resetControls(controls, last, false);
    choices.player_count = last;
}

void takePlayersFrom(const Settings& settings, RaceChoices& choices) {
    choices.player_count = settings.player_count;
    for (std::size_t i = 0; i < choices.players.size(); i++) {
        choices.players[i].device = settings.devices[i];
    }
}

void putPlayersInto(Settings& settings, const RaceChoices& choices) {
    settings.player_count = choices.player_count;
    for (std::size_t i = 0; i < choices.players.size(); i++) {
        settings.devices[i] = choices.players[i].device;
    }
}

std::vector<PlayerDevices> assignDevices(const RaceChoices& choices, const Controls& controls, std::span<const SDL_JoystickID> gamepads) {
    std::vector<PlayerDevices> result(static_cast<std::size_t>(choices.player_count));
    std::vector<SDL_JoystickID> free_gamepads(gamepads.begin(), gamepads.end());
    std::vector<std::size_t> waiting;
    std::vector<std::size_t> at_keyboard;
    for (std::size_t i = 0; i < result.size(); i++) {
        const int device = choices.players[i].device;
        if (device == DEVICE_AUTOMATIC) {
            waiting.push_back(i);
        } else if (device >= DEVICE_GAMEPAD) {
            const auto number = static_cast<std::size_t>(device - DEVICE_GAMEPAD);
            if (number < gamepads.size() && std::erase(free_gamepads, gamepads[number]) > 0) {
                result[i].gamepads = {gamepads[number]};
            }
        } else {
            // One hand does with the keys what the mouse can't.
            result[i].mouse = device == DEVICE_MOUSE;
            at_keyboard.push_back(i);
        }
    }

    const bool is_alone = result.size() == 1 && !waiting.empty();
    const std::size_t with_keys = is_alone ? 1 : waiting.size() - std::min(waiting.size(), free_gamepads.size());
    for (std::size_t i = 0; i < waiting.size(); i++) {
        if (i < with_keys) {
            at_keyboard.push_back(waiting[i]);
        } else {
            result[waiting[i]].gamepads = {free_gamepads[i - with_keys]};
        }
    }
    if (is_alone) {
        result[0].gamepads = free_gamepads;
    }

    for (const std::size_t player : at_keyboard) {
        result[player].keys[player] = hasKeys(controls.players[player]);
    }
    const bool has_whole_keyboard = at_keyboard.size() == 1 && with_keys == 1;
    for (const std::size_t player : at_keyboard) {
        for (const std::size_t set : {0, 1}) {
            const bool is_used = std::ranges::any_of(result, [set](const PlayerDevices& devices) { return devices.keys[set]; });
            if (!is_used && (has_whole_keyboard || !result[player].hasKeys())) {
                result[player].keys[set] = hasKeys(controls.players[set]);
            }
        }
    }
    return result;
}

std::string deviceLabel(int device) {
    switch (device) {
        case DEVICE_AUTOMATIC: return langText("race.device.automatic");
        case DEVICE_KEYS: return langText("race.device.keys");
        case DEVICE_MOUSE: return langText("race.device.mouse");
        default: return langText("race.device.gamepad", {{"n", std::to_string(device - DEVICE_GAMEPAD + 1)}});
    }
}

std::string devicesText(const PlayerDevices& devices, std::span<const SDL_JoystickID> gamepads) {
    std::string text;
    const auto add = [&](int device) { text += (text.empty() ? "" : ", ") + deviceLabel(device); };
    if (devices.mouse) {
        add(DEVICE_MOUSE);
    }
    if (devices.hasKeys()) {
        add(DEVICE_KEYS);
    }
    for (const SDL_JoystickID gamepad : devices.gamepads) {
        add(DEVICE_GAMEPAD + static_cast<int>(std::ranges::find(gamepads, gamepad) - gamepads.begin()));
    }
    return text;
}
