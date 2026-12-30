#include "big_game_page.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

#include "debug/log.hpp"
#include "game/race/track_path.hpp"
#include "mods/mod_files.hpp"
#include "mods/ui_scripts.hpp"

namespace {

constexpr const char* MODULE = "big_game";
constexpr const char* RESULT_PAGE = "base:big_game_result";

std::filesystem::path settingsFolder() {
    const char* const program = SDL_GetBasePath();
    const std::string folder = program != nullptr ? program : "";
    return std::filesystem::path(std::u8string(folder.begin(), folder.end())) / "mods" / "base" / "big_game";
}

// Levels beyond the original's have the bikes' feel and the opponents of its last one.
RaceLevel raceLevelOf(std::size_t level) { return static_cast<RaceLevel>(std::min(level, static_cast<std::size_t>(RaceLevel::LEVEL_5))); }

// "my_mod:wins": the drawer is my_mod's.
TextId drawerKey(const UiArgs& args) {
    const std::optional<TextId> key = TextId::parse(args.text());
    if (!key || key->mod() == "base" || key->mod() == "version") {
        args.fail("needs a name such as 'my_mod:wins'");
    }
    return *key;
}
UiValue valueOf(const Json& json) {
    if (const bool* const flag = json.as<bool>()) {
        return *flag;
    }
    if (const double* const number = json.as<double>()) {
        return *number;
    }
    const std::string* const text = json.as<std::string>();
    return text != nullptr ? UiValue(*text) : UiValue();
}
// The second value; nothing for nil.
std::optional<Json> jsonOf(const UiArgs& args) {
    constexpr std::size_t LONGEST = 1000;
    const UiValue given = args.value(1);
    if (const bool* const flag = given.get<bool>()) {
        return Json{*flag};
    }
    if (const double* const number = given.get<double>(); number != nullptr && std::isfinite(*number)) {
        return Json{*number};
    }
    const std::string* const text = given.get<std::string>();
    if (text != nullptr && text->size() <= LONGEST && isPlainText(*text)) {
        return Json{*text};
    }
    if (!given.isNil()) {
        args.fail("can keep true, false, a number or a text of 1000 bytes at most");
    }
    return std::nullopt;
}

UiValue money(Money amount) { return UiValue(static_cast<double>(amount)); }

const char* resultName(RaceOutcome::Kind kind) {
    switch (kind) {
        case RaceOutcome::Kind::BUSTED: return "busted";
        case RaceOutcome::Kind::WRECKED: return "wrecked";
        case RaceOutcome::Kind::FINISHED: return "finished";
        case RaceOutcome::Kind::LEFT: break;
    }
    return "left";
}

}  // namespace

BigGamePage::BigGamePage(GameUi& ui, RaceChoices& choices, std::filesystem::path save_folder, std::function<void()> start)
    : m_ui(ui), m_choices(choices), m_save_folder(std::move(save_folder)), m_start(std::move(start)) {
    m_random.seed = static_cast<std::uint32_t>(SDL_GetPerformanceCounter());
    addQuestions();
    addCommands();
    addForMods();
}

void BigGamePage::take(const Content& content) {
    m_bikes.clear();
    m_roads.clear();
    for (const auto& [id, kind] : content.bikes) {
        m_bikes[id] = kind.tuning.is_cruiser;
    }
    for (const auto& [id, kind] : content.tracks) {
        if (kind.path != nullptr && kind.path->start == 0) {  // else it is a circuit
            m_roads.insert(id);
        }
    }
    addOwnRaces();
}

void BigGamePage::takeOwnRaces(std::span<const CustomRace> races) { m_own_races.assign(races.begin(), races.end()); }

// Behind the level's own races. One on the list for other levels goes to that of its bikes. What it doesn't say, such as the prizes, is as
// in the level's last race.
void BigGamePage::addOwnRaces() {
    for (BigGameLevel& level : m_settings.levels) {
        std::erase_if(level.races, [](const BigGameRace& race) { return race.is_extra; });
    }
    for (const auto& [id, own] : m_own_races) {
        const auto number = static_cast<std::size_t>(own.isCustomLevel() ? own.ridersLevel() : own.level) - 1;
        if (!own.in_big_game || !m_roads.contains(id) || number >= m_settings.levels.size() || m_settings.levels[number].races.empty()) {
            continue;
        }
        std::vector<BigGameRace>& races = m_settings.levels[number].races;
        const auto usual = std::ranges::find_if(races.rbegin(), races.rend(), [](const BigGameRace& race) { return !race.is_extra; });
        BigGameRace race = *usual;
        race.is_extra = true;
        race.name = own.name;
        race.track = id;
        if (own.riders) {  // half of them from each gang, and the player is one of his
            race.riders = {(*own.riders + 2) / 2, (*own.riders + 1) / 2};
        }
        if (own.police) {
            const PoliceChoice police = usualPolice(*own.police);
            race.police_riders = police.most_riders;
            race.police_per_km = police.per_km;
        }
        race.vehicles_per_km = own.vehicles_per_km.value_or(race.vehicles_per_km);
        race.people_per_km = own.people_per_km.value_or(race.people_per_km);
        race.bike_level = own.ridersLevel();
        race.skill = own.skill;
        race.aggression = own.aggression.value_or(1.0f);
        race.weather = own.weather.value_or(Weather());
        race.sun_height = own.sun_height;
        races.push_back(std::move(race));
    }
    if (m_game) {
        m_game->race = std::min(m_game->race, m_settings.levels[m_game->level].races.size() - 1);
    }
}

void BigGamePage::open() {
    std::vector<std::string> problems;
    m_settings = readBigGameSettings(settingsFolder(), problems);
    const auto removeUnknown = [&](std::vector<ShopBike>& shop) {
        std::erase_if(shop, [&](const ShopBike& bike) {
            const bool is_unknown = !m_bikes.contains(bike.bike);
            if (is_unknown) {
                problems.push_back("there is no bike " + bike.bike.text());
            }
            return is_unknown;
        });
    };
    removeUnknown(m_settings.last_shop);
    for (std::size_t i = 0; i < m_settings.levels.size(); i++) {
        BigGameLevel& level = m_settings.levels[i];
        removeUnknown(level.shop);
        std::erase_if(level.races, [&](const BigGameRace& race) {
            const bool is_unknown = !m_roads.contains(race.track);
            if (is_unknown) {
                problems.push_back("there is no road " + race.track.text());
            }
            return is_unknown;
        });
        if (level.shop.empty() || level.races.empty()) {
            m_settings.levels.resize(i);
        }
    }
    for (const std::string& problem : problems) {
        LOG_WARNING("big_game", "{}", problem);
    }
    m_game.reset();
    addOwnRaces();
    readSaves();
}

void BigGamePage::readSaves() {
    m_saves.clear();
    for (int place = 1; place <= m_settings.save_places; place++) {
        m_saves.push_back(m_settings.levels.empty() ? SavedGame() : readSave(m_save_folder, place, m_settings));
    }
}

BigGame& BigGamePage::game(const UiArgs& args) {
    if (!m_game) {
        args.fail("nobody plays the Big Game now");
    }
    return *m_game;
}

void BigGamePage::add(const char* name, UiUse use, std::function<UiValue(const UiArgs&)> run) { m_ui.scripts().addFunction({MODULE, name, use, std::move(run)}); }

void BigGamePage::addQuestions() {
    const auto ask = [this](const char* name, auto run) { add(name, UiUse::QUESTION, std::move(run)); };
    ask("settings", [this](const UiArgs&) {
        return UiValue(UiValue::Fields{{"can_play", !m_settings.levels.empty()}, {"save_places", m_settings.save_places}, {"longest_name", m_settings.longest_name}});
    });
    ask("saves", [this](const UiArgs&) {
        UiValue::List list;
        for (const SavedGame& saved : m_saves) {
            UiValue::Fields fields{{"is_empty", !saved.game && !saved.is_damaged}, {"is_damaged", saved.is_damaged}};
            if (saved.game) {
                fields["name"] = saved.game->name;
                fields["level"] = static_cast<int>(saved.game->level) + 1;
                fields["money"] = money(saved.game->money);
            }
            list.push_back(std::move(fields));
        }
        return UiValue(std::move(list));
    });
    ask("player", [this](const UiArgs&) {
        if (!m_game) {
            return UiValue();
        }
        return UiValue(UiValue::Fields{{"name", m_game->name},
                                       {"level", static_cast<int>(m_game->level) + 1},
                                       {"race", static_cast<int>(m_game->race) + 1},
                                       {"money", money(m_game->money)},
                                       {"bike", m_game->bike.empty() ? UiValue() : UiValue(m_game->bike.text())},
                                       {"rider", m_game->rider + 1},
                                       {"gang", m_game->gang == Gang::THRASHERS ? UiValue("thrashers") : m_game->gang == Gang::RUMBLERS ? UiValue("rumblers") : UiValue()},
                                       {"is_level_done", isLevelDone(m_settings, *m_game)}});
    });
    // Of the player's level.
    ask("races", [this](const UiArgs& args) {
        const BigGame& now = game(args);
        UiValue::List list;
        for (const BigGameRace& race : m_settings.levels[now.level].races) {
            list.push_back(UiValue::Fields{{"name", race.name}, {"track", race.track.text()}, {"first_prize", money(prizeFor(now, race, 0))}, {"is_qualified", timesQualified(now, race) > 0}});
        }
        return UiValue(std::move(list));
    });
    ask("shop", [this](const UiArgs& args) {
        UiValue::List list;
        for (const ShopBike& bike : shopFor(m_settings, game(args))) {
            list.push_back(UiValue::Fields{{"id", bike.bike.text()}, {"price", money(bike.price)}, {"rider", bike.rider + 1}, {"can_pay", bike.price <= game(args).money}});
        }
        return UiValue(std::move(list));
    });
    ask("offer", [this](const UiArgs& args) {
        const GangOffer offer = gangOffer(m_settings, game(args));
        const char* const kind = offer.kind == GangOffer::Kind::JOIN ? "join" : offer.kind == GangOffer::Kind::REJOIN ? "rejoin" : "switch";
        return UiValue(UiValue::Fields{{"kind", kind}, {"gang", offer.gang == Gang::RUMBLERS ? "rumblers" : "thrashers"}, {"dues", money(offer.dues)}, {"can_pay", offer.dues <= game(args).money}});
    });
    ask("result", [this](const UiArgs&) {
        if (!m_result) {
            return UiValue();
        }
        return UiValue(UiValue::Fields{{"kind", resultName(m_result->kind)},
                                       {"place", static_cast<int>(m_result->place) + 1},
                                       {"is_qualified", m_result->is_qualified},
                                       {"prize", money(m_result->prize)},
                                       {"bonus", money(m_result->bonus)},
                                       {"bill", money(m_result->bill)},
                                       {"consolation_prize", m_result->consolation_prize},
                                       {"needs_bike", m_result->needs_bike},
                                       {"is_level_up", m_result->is_level_up},
                                       {"is_game_won", m_result->is_game_won},
                                       {"is_game_over", m_result->is_game_over}});
    });
}

void BigGamePage::addCommands() {
    const auto command = [this](const char* name, auto run) { add(name, UiUse::COMMAND, std::move(run)); };
    command("newGame", [this](const UiArgs& args) {
        if (m_settings.levels.empty()) {
            args.fail("there are no levels: see the log");
        }
        m_game = newBigGame(m_settings);
        m_result.reset();
        return UiValue();
    });
    command("leave", [this](const UiArgs&) {
        close();
        return UiValue();
    });
    command("setName", [this](const UiArgs& args) {
        const std::string name = args.text();
        if (SDL_utf8strlen(name.c_str()) > static_cast<std::size_t>(m_settings.longest_name)) {
            args.fail("a name can have " + std::to_string(m_settings.longest_name) + " letters at most");
        }
        game(args).name = name;
        return UiValue();
    });
    command("setRace", [this](const UiArgs& args) {
        BigGame& now = game(args);
        now.race = static_cast<std::size_t>(args.whole(0, 1, static_cast<int>(m_settings.levels[now.level].races.size()))) - 1;
        return UiValue();
    });
    // These say whether it worked.
    command("buy", [this](const UiArgs& args) {
        const TextId bike = TextId::parse(args.text(0)).value_or(TextId());
        const auto found = m_bikes.find(bike);
        return UiValue(found != m_bikes.end() && buyBike(m_settings, game(args), bike, found->second, args.whole(1, 1, RIDER_CHOICES) - 1));
    });
    command("join", [this](const UiArgs& args) { return UiValue(joinGang(m_settings, game(args))); });
    command("levelUp", [this](const UiArgs& args) { return UiValue(levelUp(m_settings, game(args))); });
    command("goSolo", [this](const UiArgs& args) {
        goSolo(game(args));
        return UiValue();
    });
    command("save", [this](const UiArgs& args) {
        const int place = args.whole(0, 1, m_settings.save_places);
        const bool is_saved = !game(args).bike.empty() && writeSave(m_save_folder, place, game(args));
        readSaves();
        return UiValue(is_saved);
    });
    command("load", [this](const UiArgs& args) {
        const SavedGame& saved = m_saves[static_cast<std::size_t>(args.whole(0, 1, m_settings.save_places)) - 1];
        if (!saved.game) {
            return UiValue(false);
        }
        m_game = saved.game;
        m_result.reset();
        if (!m_bikes.contains(m_game->bike)) {
            LOG_WARNING("big_game", "there is no bike {} any more", m_game->bike.text());
            m_game->bike = m_settings.levels[m_game->level].shop.front().bike;
        }
        m_game->is_cruiser = m_bikes.at(m_game->bike);
        return UiValue(true);
    });
    command("start", [this](const UiArgs& args) {
        startRace(args);
        return UiValue();
    });
}

// Mods pay and fine with these, and keep what belongs to this saved game in a drawer of their own.
void BigGamePage::addForMods() {
    add("setMoney", UiUse::CHANGE, [this](const UiArgs& args) {
        const double amount = args.number();
        if (!(amount >= 0 && amount <= static_cast<double>(MOST_MONEY))) {
            args.fail("needs an amount from 0 to 1000000000000");
        }
        game(args).money = static_cast<Money>(amount);
        return UiValue();
    });
    add("value", UiUse::QUESTION, [this](const UiArgs& args) {
        const Json* const kept = keptValue(game(args), drawerKey(args));
        return kept != nullptr ? valueOf(*kept) : UiValue();
    });
    add("setValue", UiUse::CHANGE, [this](const UiArgs& args) {
        if (!keepValue(game(args), drawerKey(args), jsonOf(args))) {
            args.fail("a mod can keep 100 values in a saved game");
        }
        return UiValue();
    });
}

void BigGamePage::startRace(const UiArgs& args) {
    const BigGame& now = game(args);
    if (now.bike.empty()) {
        args.fail("the player has no bike yet");
    }
    if (m_ui.isInRace() || m_usual_choices) {
        args.fail("a race is on already");
    }
    const BigGameRace& race = m_settings.levels[now.level].races[now.race];
    m_usual_choices = m_choices;
    m_choices.track = race.track;
    m_choices.mode = GameMode::THRASH;
    m_choices.level = raceLevelOf(race.bike_level ? static_cast<std::size_t>(*race.bike_level) - 1 : now.level);
    m_choices.computer_riders = {std::accumulate(race.riders.begin(), race.riders.end(), -1), race.skill.value_or(opponentsSkill(m_settings, now)), race.aggression};
    m_choices.vehicles_per_km = race.vehicles_per_km;
    m_choices.people_per_km = race.people_per_km;
    m_choices.sun_height = race.sun_height.value_or(RaceRules{}.sun_height);
    m_choices.day_minutes = m_choices.weather_minutes = 0;
    m_choices.weather = race.weather;
    m_choices.police = PoliceChoice{race.police_riders, race.police_per_km};
    m_choices.player_count = 1;
    m_choices.players[0].bike = now.bike;
    m_choices.players[0].rider = now.rider;
    BigGameRide ride;
    ride.name = now.name;
    ride.gang = now.gang;
    ride.riders = race.riders;
    ride.weapons = now.weapons;
    ride.in_hand = now.in_hand;
    ride.has_bananas = static_cast<int>(now.level) + 1 >= m_settings.bananas_from_level;
    m_choices.big_game = std::move(ride);
    m_result.reset();
    m_start();
}

void BigGamePage::raceLeft(const Rider* rider, bool has_given_up) {
    if (!m_usual_choices) {
        return;
    }
    const int device = m_choices.players[0].device;  // he can have changed it in the settings
    m_choices = *std::exchange(m_usual_choices, std::nullopt);
    m_choices.players[0].device = device;
    if (!m_game || rider == nullptr) {
        return;
    }
    m_result = finishRace(m_settings, *m_game, outcomeOf(*rider, has_given_up), m_random);
    if (m_result->kind != RaceOutcome::Kind::LEFT) {
        m_ui.scripts().open(RESULT_PAGE);
    }
}
