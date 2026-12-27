#include "big_game_settings.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <optional>

#include "json_fields.hpp"

namespace {

constexpr std::array<std::string_view, WEAPON_COUNT> WEAPON_NAMES = {"none",        "hands",  "spiked_club", "lead_pipe", "baseball_bat", "baton",    "hammer", "pool_cue",
                                                                     "pipe_wrench", "banana", "cattle_prod", "tazer",     "mace_spray",   "nunchaku", "chain"};
constexpr std::pair<const char*, std::size_t> GROUP_NAMES[] = {{"own_gang", 0}, {"rival_gang", 1}, {"own_gang_2", 2}, {"rival_gang_2", 3}, {"own_solo", 4}, {"rival_solo", 5}};
constexpr float MOST_PER_KM = 1000;

Weapon readWeapon(JsonFields& fields, const char* name) {
    const std::string text = fields.text(name);
    const Weapon weapon = weaponNamed(text);
    if (weapon == Weapon::NONE && !text.empty()) {
        fields.tell("there is no weapon '" + text.substr(0, 50) + "'");
    }
    return weapon == Weapon::NONE ? Weapon::HANDS : weapon;
}

std::vector<ShopBike> readShop(JsonFields& fields, const char* name, const std::string& where, std::vector<std::string>& problems) {
    constexpr int RIDERS = 20;
    std::vector<ShopBike> shop;
    for (const Json& json : fields.list(name)) {
        JsonFields bike(&json, where + ", bike " + std::to_string(shop.size() + 1), problems);
        const ShopBike read = {bike.id("bike"), bike.whole("price", 0, 0, MOST_MONEY), static_cast<int>(bike.whole("rider", 1, 1, RIDERS)) - 1};
        bike.tellUnknown();
        if (read.bike.empty()) {
            bike.tell("has no bike and is left out");
        } else {
            shop.push_back(read);
        }
    }
    return shop;
}

BigGameRace readRace(const Json& json, const std::string& where, std::vector<std::string>& problems) {
    BigGameRace race;
    JsonFields fields(&json, where, problems);
    race.name = fields.text("name");
    race.track = fields.id("track");
    for (const Json& prize : fields.list("money")) {
        const double* const money = prize.as<double>();
        const bool is_right = money != nullptr && *money >= 0 && *money <= static_cast<double>(MOST_MONEY);
        if (!is_right) {
            fields.tell("money should be a list of numbers from 0 on");
        }
        race.prizes.push_back(is_right ? static_cast<Money>(*money) : 0);
    }
    JsonFields riders = fields.fields("riders");
    for (const auto& [name, group] : GROUP_NAMES) {
        race.riders[group] = static_cast<int>(riders.whole(name, 0, 0, MOST_COMPUTER_RIDERS));
    }
    riders.tellUnknown();
    JsonFields police = fields.fields("police");
    race.police_riders = static_cast<int>(police.whole("riders", 0, 0, MOST_POLICE_RIDERS));
    race.police_per_km = static_cast<float>(police.number("per_km", 0, 0, MOST_PER_KM));
    police.tellUnknown();
    race.vehicles_per_km = static_cast<float>(fields.number("vehicles_per_km", 0, 0, MOST_PER_KM));
    race.people_per_km = static_cast<float>(fields.number("people_per_km", 0, 0, MOST_PER_KM));
    fields.tellUnknown();
    return race;
}

BigGameLevel readLevel(const Json& json, const std::string& file, std::vector<std::string>& problems) {
    BigGameLevel level;
    JsonFields fields(&json, file, problems);
    level.busted_fine = fields.whole("busted_fine", 0, 0, MOST_MONEY);
    level.repair_cost = fields.whole("repair_cost", 0, 0, MOST_MONEY);
    JsonFields weapon = fields.fields("weapon");
    level.sports_weapon = readWeapon(weapon, "sports_bike");
    level.cruiser_weapon = readWeapon(weapon, "cruiser");
    weapon.tellUnknown();
    level.shop = readShop(fields, "shop", file, problems);
    int number = 0;
    for (const Json& entry : fields.list("races")) {
        number++;
        BigGameRace race = readRace(entry, file + ", race " + std::to_string(number), problems);
        if (race.track.empty() || std::ranges::find(level.races, race.track, &BigGameRace::track) != level.races.end()) {
            fields.tell("race " + std::to_string(number) + " needs a track that no other race of the level has, and is left out");
        } else {
            level.races.push_back(std::move(race));
        }
    }
    fields.tellUnknown();
    return level;
}

void readGame(BigGameSettings& settings, const Json* json, std::vector<std::string>& problems) {
    constexpr int MOST_PLACES = 1000;
    const std::string file = "game.json";
    JsonFields fields(json, file, problems);
    const auto small = [](JsonFields& from, const char* name, int& number, int least, int most) { number = static_cast<int>(from.whole(name, number, least, most)); };
    const auto money = [](JsonFields& from, const char* name, Money& number) { number = from.whole(name, number, 0, MOST_MONEY); };
    const auto skill = [](JsonFields& from, const char* name, float& number) { number = static_cast<float>(from.number(name, number, 0, 1)); };
    money(fields, "first_money", settings.first_money);
    small(fields, "save_places", settings.save_places, 1, MOST_PLACES);
    small(fields, "longest_name", settings.longest_name, 1, 24);
    small(fields, "qualifying_places", settings.qualifying_places, 1, MOST_PLACES);
    small(fields, "bananas_from_level", settings.bananas_from_level, 1, MOST_PLACES);
    JsonFields opponents = fields.fields("opponents_skill");
    skill(opponents, "first", settings.first_skill);
    skill(opponents, "last", settings.last_skill);
    opponents.tellUnknown();
    JsonFields bonus = fields.fields("combat_bonus");
    small(bonus, "rival_downed", settings.rival_downed_bonus, 0, 1'000'000);
    small(bonus, "police_knocked_out", settings.police_knocked_out_bonus, 0, 1'000'000);
    small(bonus, "person_hit", settings.person_hit_bonus, 0, 1'000'000);
    bonus.tellUnknown();
    JsonFields dues = fields.fields("gang_dues");
    money(dues, "join", settings.join_dues);
    money(dues, "rejoin", settings.rejoin_dues);
    money(dues, "switch", settings.switch_dues);
    dues.tellUnknown();
    settings.last_shop = readShop(fields, "last_shop", file, problems);
    for (const Json& prize : fields.list("consolation_prizes")) {
        if (const std::string* const text = prize.as<std::string>()) {
            settings.consolation_prizes.push_back(*text);
        } else {
            fields.tell("consolation_prizes should be texts in quotes");
        }
    }
    fields.tellUnknown();
}

}  // namespace

std::string_view weaponName(Weapon weapon) { return WEAPON_NAMES[static_cast<std::size_t>(weapon)]; }

Weapon weaponNamed(std::string_view name) {
    const auto found = std::ranges::find(WEAPON_NAMES, name);
    return found == WEAPON_NAMES.end() ? Weapon::NONE : static_cast<Weapon>(found - WEAPON_NAMES.begin());
}

std::optional<std::string> readTextFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return file.bad() ? std::nullopt : std::optional(std::move(text));
}

BigGameSettings readBigGameSettings(const std::filesystem::path& folder, std::vector<std::string>& problems) {
    BigGameSettings settings;
    const auto read = [&](const std::string& name) -> std::optional<Json> {
        const std::optional<std::string> text = readTextFile(folder / name);
        if (!text) {
            return std::nullopt;
        }
        std::string error;
        std::optional<Json> json = parseJson(*text, error);
        if (!json) {
            problems.push_back(name + ": " + error);
        }
        return json;
    };
    const std::optional<Json> game = read("game.json");
    readGame(settings, game ? &*game : nullptr, problems);
    for (int number = 1;; number++) {
        const std::string name = "level_" + std::to_string(number) + ".json";
        const std::optional<Json> json = read(name);
        if (!json) {
            break;  // a broken one also ends the game there, or the levels behind it would move up
        }
        BigGameLevel level = readLevel(*json, name, problems);
        if (level.races.empty() || level.shop.empty()) {
            problems.push_back(name + ": a level needs races and a shop; it and all behind it are left out");
            break;
        }
        settings.levels.push_back(std::move(level));
    }
    return settings;
}
