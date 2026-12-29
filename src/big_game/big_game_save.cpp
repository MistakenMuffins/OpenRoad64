#include "big_game_save.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <string_view>

#include "debug/log.hpp"
#include "json_fields.hpp"

namespace {

constexpr std::array<std::string_view, GANG_COUNT> GANG_NAMES = {"unknown", "thrashers", "thrashers_2", "rumblers", "rumblers_2", "solo_thrasher_bike", "solo_rumbler_bike", "cops", "none"};
constexpr const char* OWN_DRAWER = "base";

std::filesystem::path savePath(const std::filesystem::path& folder, int place, const char* ending) { return folder / ("big_game_" + std::to_string(place) + ending); }

Gang gangNamed(const std::string& name) {
    const auto found = std::ranges::find(GANG_NAMES, name);
    const Gang gang = found == GANG_NAMES.end() ? Gang::NONE : static_cast<Gang>(found - GANG_NAMES.begin());
    return gang == Gang::UNKNOWN || gang == Gang::COPS ? Gang::NONE : gang;
}

// Without characters that no name has; they could end lines in the log and in menus.
std::string cleanName(std::string name) {
    constexpr std::size_t MOST_BYTES = 96;
    std::erase_if(name, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; });
    return name.size() > MOST_BYTES ? std::string() : name;
}

std::optional<BigGame> readFrom(const std::filesystem::path& path, const BigGameSettings& settings, std::string& error) {
    const std::optional<std::string> text = readTextFile(path);
    if (!text) {
        error = "the file can't be read";
        return std::nullopt;
    }
    const std::optional<Json> json = parseJson(*text, error);
    return json ? gameOf(*json, settings, error) : std::nullopt;
}

}  // namespace

namespace {

std::string mainPart(const TextId& key) { return key.text().substr(key.mod().size() + 1); }

}  // namespace

const Json* keptValue(const BigGame& game, const TextId& key) {
    const auto drawer = std::ranges::find(game.other_drawers, key.mod(), &Json::Object::value_type::first);
    return drawer != game.other_drawers.end() ? drawer->second.find(mainPart(key)) : nullptr;
}

bool keepValue(BigGame& game, const TextId& key, const std::optional<Json>& value) {
    Json::Object& drawers = game.other_drawers;
    auto drawer = std::ranges::find(drawers, key.mod(), &Json::Object::value_type::first);
    if (drawer == drawers.end()) {
        drawer = drawers.insert(drawers.end(), {std::string(key.mod()), Json{Json::Object{}}});
    }
    if (drawer->second.as<Json::Object>() == nullptr) {
        drawer->second = Json{Json::Object{}};  // somebody has changed the file
    }
    Json::Object& kept = std::get<Json::Object>(drawer->second.value);
    const std::string name = mainPart(key);
    std::erase_if(kept, [&](const auto& entry) { return entry.first == name; });
    if (!value) {
        return true;
    }
    if (kept.size() >= MOST_KEPT) {
        return false;
    }
    kept.emplace_back(name, *value);
    return true;
}

Json saveOf(const BigGame& game) {
    const auto number = [](auto value) { return Json{static_cast<double>(value)}; };
    Json::Object weapons;
    for (std::size_t i = 0; i < WEAPON_COUNT; i++) {
        const auto weapon = static_cast<Weapon>(i);
        if (game.weapons[weapon] > 0) {
            weapons.emplace_back(weaponName(weapon), number(game.weapons[weapon]));
        }
    }
    Json::Object qualified;
    for (const auto& [track, times] : game.qualified) {
        qualified.emplace_back(track.text(), number(times));
    }
    Json::Object own = {
        {"name", Json{game.name}},
        {"level", number(game.level + 1)},
        {"race", number(game.race + 1)},
        {"money", number(game.money)},
        {"bike", Json{game.bike.text()}},
        {"rider", number(game.rider + 1)},
        {"gang", Json{std::string(GANG_NAMES[static_cast<std::size_t>(game.gang)])}},
        {"first_gang", Json{std::string(GANG_NAMES[static_cast<std::size_t>(game.first_gang)])}},
        {"weapons", Json{std::move(weapons)}},
        {"weapon_in_hand", Json{std::string(weaponName(game.in_hand))}},
        {"qualified", Json{std::move(qualified)}},
        {"times_qualified", number(game.times_qualified)},
        {"times_busted", number(game.times_busted)},
        {"times_wrecked", number(game.times_wrecked)},
        {"race_time", number(game.race_time)},
    };
    Json::Object save = {{"version", number(BIG_GAME_SAVE_VERSION)}, {OWN_DRAWER, Json{std::move(own)}}};
    save.insert(save.end(), game.other_drawers.begin(), game.other_drawers.end());
    return {std::move(save)};
}

std::optional<BigGame> gameOf(const Json& save, const BigGameSettings& settings, std::string& error) {
    constexpr long long MANY = 1'000'000'000;
    std::vector<std::string> problems;
    JsonFields drawers(&save, "the saved game", problems);
    const long long version = drawers.whole("version", 0, 1, MANY);
    const Json* const own = drawers.child(OWN_DRAWER);
    if (version > BIG_GAME_SAVE_VERSION) {
        error = "it is from a newer version of the program";
        return std::nullopt;
    }
    if (version == 0 || own == nullptr || settings.levels.empty()) {
        error = "it is no saved game";
        return std::nullopt;
    }
    JsonFields fields(own, "the saved game", problems);
    BigGame game;
    game.name = cleanName(fields.text("name"));
    game.level = static_cast<std::size_t>(fields.whole("level", 1, 1, MANY)) - 1;
    game.level = std::min(game.level, settings.levels.size() - 1);
    const BigGameLevel& level = settings.levels[game.level];
    game.race = static_cast<std::size_t>(fields.whole("race", 1, 1, MANY)) - 1;
    game.race = std::min(game.race, level.races.size() - 1);
    game.money = fields.whole("money", 0, 0, MOST_MONEY);
    game.bike = fields.id("bike");
    game.rider = static_cast<int>(fields.whole("rider", 1, 1, SHOP_RIDER_COUNT)) - 1;
    game.gang = gangNamed(fields.text("gang"));
    game.first_gang = gangNamed(fields.text("first_gang"));
    JsonFields weapons = fields.fields("weapons");
    for (std::size_t i = 1; i < WEAPON_COUNT; i++) {
        const auto weapon = static_cast<Weapon>(i);
        game.weapons[weapon] = static_cast<std::uint8_t>(weapons.whole(weaponName(weapon), 0, 0, WEAPON_MAX_CARRIED));
    }
    game.in_hand = weaponNamed(fields.text("weapon_in_hand"));
    if (game.in_hand == Weapon::NONE || game.weapons[game.in_hand] == 0) {
        game.in_hand = Weapon::HANDS;
    }
    JsonFields qualified = fields.fields("qualified");
    for (const BigGameRace& race : level.races) {
        if (const auto times = static_cast<int>(qualified.whole(race.track.text(), 0, 0, MANY)); times > 0) {
            game.qualified[race.track] = times;
        }
    }
    game.times_qualified = static_cast<int>(fields.whole("times_qualified", 0, 0, MANY));
    game.times_busted = static_cast<int>(fields.whole("times_busted", 0, 0, MANY));
    game.times_wrecked = static_cast<int>(fields.whole("times_wrecked", 0, 0, MANY));
    game.race_time = static_cast<std::uint64_t>(fields.whole("race_time", 0, 0, MOST_MONEY));
    if (game.bike.empty()) {
        error = "it has no bike";
        return std::nullopt;
    }
    for (const auto& [name, drawer] : *save.as<Json::Object>()) {
        if (name != "version" && name != OWN_DRAWER) {
            game.other_drawers.emplace_back(name, drawer);
        }
    }
    return game;
}

bool writeSave(const std::filesystem::path& folder, int place, const BigGame& game) {
    const std::filesystem::path path = savePath(folder, place, ".json");
    const std::filesystem::path unfinished = savePath(folder, place, ".new");
    std::error_code problem;
    std::filesystem::create_directories(folder, problem);
    // Under another name first, so that nobody ever reads half a file.
    {
        std::ofstream file(unfinished, std::ios::binary | std::ios::trunc);
        file << writeJson(saveOf(game));
        file.close();
        if (!file) {
            LOG_WARNING("big_game", "couldn't write saved game {}", place);
            std::filesystem::remove(unfinished, problem);
            return false;
        }
    }
    // A damaged one doesn't take the place of a good backup.
    std::string error;
    if (const std::optional<std::string> before = readTextFile(path); before && parseJson(*before, error)) {
        std::filesystem::rename(path, savePath(folder, place, ".backup.json"), problem);
    }
    std::filesystem::rename(unfinished, path, problem);
    if (problem) {
        LOG_WARNING("big_game", "couldn't write saved game {}: error {}", place, problem.value());
        return false;
    }
    return true;
}

SavedGame readSave(const std::filesystem::path& folder, int place, const BigGameSettings& settings) {
    SavedGame saved;
    std::error_code problem;
    for (const bool is_backup : {false, true}) {
        const char* const ending = is_backup ? ".backup.json" : ".json";
        const std::filesystem::path path = savePath(folder, place, ending);
        if (!std::filesystem::exists(path, problem)) {
            continue;
        }
        std::string error;
        saved.game = readFrom(path, settings, error);
        if (saved.game) {
            saved.is_damaged = false;
            saved.is_backup = is_backup;
            return saved;
        }
        saved.is_damaged = true;
        LOG_WARNING("big_game", "saved game {} ({}): {}", place, ending, error);
    }
    return saved;
}
