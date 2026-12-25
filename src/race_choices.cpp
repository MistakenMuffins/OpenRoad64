#include "race_choices.hpp"

#include <algorithm>

#include "core/lang.hpp"
#include "race_view/figures.hpp"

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
    {"base:bike_hammerhead", RaceLevel::INSANITY},
};

}  // namespace

RaceLevel shopLevel(const TextId& bike) {
    const auto found = std::ranges::find_if(SHOP_BIKES, [&](const ShopBike& entry) { return bike.text() == entry.bike; });
    return found == std::end(SHOP_BIKES) ? RaceLevel::LEVEL_5 : found->level;
}

RaceLevel raceLevel(const RaceChoices& choices) {
    if (choices.level) {
        return *choices.level;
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
        default: return langText("race.level.number", {{"n", std::to_string(static_cast<int>(level) + 1)}});
    }
}

RaceRules rulesOf(const RaceChoices& choices) {
    RaceRules rules;
    rules.mode = choices.mode;
    rules.level = raceLevel(choices);
    rules.steps_per_second = choices.physics.steps_per_second;
    rules.has_n64_jumps = choices.physics.has_n64_jumps;
    rules.wheelie_steps = choices.wheelie_steps;
    rules.handling = choices.handling;
    return rules;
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

std::vector<PlayerDevices> assignDevices(const RaceChoices& choices, std::span<const SDL_JoystickID> gamepads) {
    std::vector<PlayerDevices> result(static_cast<std::size_t>(choices.player_count));
    if (choices.player_count == 1 && choices.players[0].device == DEVICE_AUTOMATIC) {
        result[0].keys = {true, true};
        result[0].gamepads.assign(gamepads.begin(), gamepads.end());
        return result;
    }

    std::array<bool, KEY_SET_COUNT> is_free = {true, true};
    std::vector<SDL_JoystickID> free_gamepads(gamepads.begin(), gamepads.end());
    std::vector<PlayerDevices*> waiting;
    for (std::size_t i = 0; i < result.size(); i++) {
        const int device = choices.players[i].device;
        if (device == DEVICE_AUTOMATIC) {
            waiting.push_back(&result[i]);
        } else if (device >= DEVICE_GAMEPAD) {
            const auto number = static_cast<std::size_t>(device - DEVICE_GAMEPAD);
            if (number < gamepads.size()) {
                result[i].gamepads = {gamepads[number]};
                std::erase(free_gamepads, gamepads[number]);
            }
        } else {
            // The left hand does with the keys what the mouse can't.
            const int key_set = device == DEVICE_KEYS_RIGHT ? 1 : 0;
            result[i].mouse = device == DEVICE_MOUSE;
            result[i].keys[key_set] = true;
            is_free[key_set] = false;
        }
    }

    const std::size_t with_keys = waiting.size() - std::min(waiting.size(), free_gamepads.size());
    for (std::size_t i = 0; i < waiting.size(); i++) {
        if (i >= with_keys) {
            waiting[i]->gamepads = {free_gamepads[i - with_keys]};
        } else if (with_keys == 1) {
            waiting[i]->keys = is_free;
        } else if (const auto set = std::ranges::find(is_free, true); set != is_free.end()) {
            waiting[i]->keys[static_cast<std::size_t>(set - is_free.begin())] = true;
            *set = false;
        }
    }
    return result;
}

std::string deviceLabel(int device) {
    switch (device) {
        case DEVICE_AUTOMATIC: return langText("race.device.automatic");
        case DEVICE_KEYS_LEFT: return langText("race.device.keys_left");
        case DEVICE_KEYS_RIGHT: return langText("race.device.keys_right");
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
    for (int set = 0; set < KEY_SET_COUNT; set++) {
        if (devices.keys[set]) {
            add(DEVICE_KEYS_LEFT + set);
        }
    }
    for (const SDL_JoystickID gamepad : devices.gamepads) {
        add(DEVICE_GAMEPAD + static_cast<int>(std::ranges::find(gamepads, gamepad) - gamepads.begin()));
    }
    return text;
}
