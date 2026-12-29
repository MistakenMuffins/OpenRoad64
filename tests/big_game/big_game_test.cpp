// The Big Game's settings as they are shipped, its rules, and its saved games, also damaged ones.
#include <algorithm>
#include <fstream>
#include <random>

#include "../check_test.hpp"
#include "big_game/big_game_rules.hpp"
#include "big_game/big_game_save.hpp"
#include "big_game/big_game_settings.hpp"

namespace {

RaceOutcome finishedAt(const BigGame& game, std::size_t place) {
    RaceOutcome outcome;
    outcome.kind = RaceOutcome::Kind::FINISHED;
    outcome.place = place;
    outcome.weapons = game.weapons;
    outcome.in_hand = game.in_hand;
    return outcome;
}
BigGame started(const BigGameSettings& settings) {
    BigGame game = newBigGame(settings);
    buyBike(settings, game, settings.levels[0].shop[0].bike, false, 1);
    return game;
}
TextId idOf(const char* text) { return TextId::parse(text).value_or(TextId()); }

void testSettings(const BigGameSettings& settings, const std::vector<std::string>& problems) {
    for (const std::string& problem : problems) {
        std::printf("      %s\n", problem.c_str());
    }
    expect(problems.empty() && settings.levels.size() == 5, "the shipped settings are right: five levels");
    std::size_t races = 0;
    for (const BigGameLevel& level : settings.levels) {
        races += level.races.size();
    }
    expect(races == 38 && settings.last_shop.size() == 2 && settings.consolation_prizes.size() == 21, "with all races, bikes and prizes");
    const BigGameRace& race = settings.levels[3].races[2];
    expect(race.name == "Beat Down" && race.riders[1] == 2 && race.riders[3] == 2 && race.police_riders == 6 && race.vehicles_per_km == 2.5f && race.prizes[0] == 3100, "a race's own settings");
}

void testShop(const BigGameSettings& settings) {
    BigGame game = newBigGame(settings);
    expect(!buyBike(settings, game, idOf("base:bike_dumoto_600"), false, 0), "the first shop doesn't sell the next level's bikes");
    expect(buyBike(settings, game, idOf("base:bike_rattler_600"), true, 0) && game.money == 500 && game.gang == Gang::SOLO_RUMBLER_BIKE, "the first bike is paid, and he is alone");
    expect(game.in_hand == Weapon::SPIKED_CLUB && game.weapons[Weapon::SPIKED_CLUB] == 1, "with the level's weapon");
    expect(!buyBike(settings, game, idOf("base:bike_rattler_800"), true, 0) && game.money == 500, "without the money there is no bike");
    game.money = 3700;
    expect(buyBike(settings, game, idOf("base:bike_dumoto_600"), false, 0), "with it there is one of the next level");
    expect(gangOffer(settings, game).gang == Gang::THRASHERS && gangOffer(settings, game).dues == 100 && joinGang(settings, game) && game.money == 0, "the Thrashers take him for 100");
    expect(gangOffer(settings, game).kind == GangOffer::Kind::REJOIN && !joinGang(settings, game), "staying costs, too");
    game.is_cruiser = true;
    expect(gangOffer(settings, game).kind == GangOffer::Kind::SWITCH && gangOffer(settings, game).dues == 120 && gangOffer(settings, game).gang == Gang::RUMBLERS, "and so does changing");
    expect(!levelUp(settings, game), "a bike alone is not enough for the next level");
}

void testRaces(const BigGameSettings& settings) {
    Random random;
    BigGame game = started(settings);
    const Money before = game.money;
    RaceOutcome outcome = finishedAt(game, 0);
    outcome.rivals_downed = 2;
    outcome.police_knocked_out = 1;
    outcome.people_hit = 3;
    outcome.weapons[Weapon::CHAIN] = 2;
    RaceResult result = finishRace(settings, game, outcome, random);
    expect(result.prize == 600 && result.bonus == 43 && game.money == before + 643 && result.is_qualified, "the first place pays, and so do fights");
    expect(game.weapons[Weapon::CHAIN] == 2 && game.race == 1, "weapons stay, and the next race comes up");
    game.race = 0;
    const Money second_time = finishRace(settings, game, finishedAt(game, 1), random).prize;
    game.race = 0;
    expect(second_time == 250 && finishRace(settings, game, finishedAt(game, 0), random).prize == 200, "each time it pays less");
    result = finishRace(settings, game, finishedAt(game, 4), random);
    expect(!result.is_qualified && result.prize == 100 && result.consolation_prize.empty(), "the fifth gets money, but isn't qualified");
    result = finishRace(settings, game, finishedAt(game, 6), random);
    expect(result.prize == 0 && !result.consolation_prize.empty(), "behind the prizes there is something for the mantelpiece");
    expect(opponentsSkill(settings, started(settings)) == 0.3f, "the opponents begin weak");

    for (std::size_t race = 0; race < settings.levels[0].races.size(); race++) {
        game.race = race;
        result = finishRace(settings, game, finishedAt(game, 2), random);
    }
    expect(result.is_level_done && result.needs_bike && game.level == 0, "after the last race he needs another bike");
    game.money = 10000;
    buyBike(settings, game, idOf("base:bike_dumoto_600"), false, 0);
    expect(levelUp(settings, game) && game.level == 1 && game.qualified.empty() && game.in_hand == Weapon::BATON, "with it he is on the next level");
    game.money = 10000;
    buyBike(settings, game, idOf("base:bike_dumoto_750"), false, 0);
    for (std::size_t race = 0; race < settings.levels[1].races.size(); race++) {
        game.race = race;
        result = finishRace(settings, game, finishedAt(game, 2), random);
    }
    expect(result.is_level_up && game.level == 2 && game.race == 0, "who has it already goes on at once");
    game.level = 4;
    game.qualified.clear();
    for (std::size_t race = 0; race < settings.levels[4].races.size(); race++) {
        game.race = race;
        result = finishRace(settings, game, finishedAt(game, 0), random);
    }
    expect(result.is_game_won && !result.is_level_up && !result.needs_bike && game.level == 4, "the last level's last race wins the game");
    expect(shopFor(settings, game).size() == 2, "and its shop has the two last bikes");
}

void testBills(const BigGameSettings& settings) {
    Random random;
    BigGame game = started(settings);
    game.money = 400;
    RaceOutcome outcome = finishedAt(game, 0);
    outcome.kind = RaceOutcome::Kind::WRECKED;
    RaceResult result = finishRace(settings, game, outcome, random);
    expect(result.bill == 300 && game.money == 100 && !result.is_game_over && game.qualified.empty(), "a repair costs money");
    outcome.kind = RaceOutcome::Kind::BUSTED;
    result = finishRace(settings, game, outcome, random);
    expect(result.bill == 150 && game.money == -50 && result.is_game_over, "who can't pay has lost");
    game.money = 100;
    outcome.kind = RaceOutcome::Kind::LEFT;
    expect(finishRace(settings, game, outcome, random).bill == 0 && game.money == 100, "leaving costs nothing");
    Rider rider;
    rider.info.racing = true;
    expect(outcomeOf(rider, false).kind == RaceOutcome::Kind::LEFT, "before the start");
    game.money = 400;
    result = finishRace(settings, game, outcomeOf(rider, true), random);
    expect(result.kind == RaceOutcome::Kind::WRECKED && result.bill == 300 && game.money == 100, "quitting a race that has started costs a repair, as in the original");
    rider.info.finished = true;
    expect(outcomeOf(rider, true).kind == RaceOutcome::Kind::FINISHED, "but not after the finish");
    rider.info.finished = false;
    rider.info.busted = true;
    expect(outcomeOf(rider, true).kind == RaceOutcome::Kind::BUSTED, "and who is busted pays that fine");
}

void testSaves(const BigGameSettings& settings) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "or64_big_game_test";
    std::filesystem::remove_all(folder);
    Random random;
    BigGame game = started(settings);
    game.name = "R\xC3\xB6\"sti\"";
    finishRace(settings, game, finishedAt(game, 0), random);
    game.other_drawers = {{"some_mod", Json{Json::List{Json{1.5}}}}};
    expect(!readSave(folder, 1, settings).game && !readSave(folder, 1, settings).is_damaged, "an empty place");
    expect(writeSave(folder, 1, game), "a game is saved");
    const SavedGame saved = readSave(folder, 1, settings);
    expect(saved.game && writeJson(saveOf(*saved.game)) == writeJson(saveOf(game)) && saved.game->name == game.name && saved.game->money == game.money, "and is the same again, with a mod's drawer");
    game.money = 77;
    writeSave(folder, 1, game);
    const std::filesystem::path path = folder / "big_game_1.json";
    const std::string good = readTextFile(path).value_or("");
    std::ofstream(path, std::ios::binary | std::ios::trunc) << good.substr(0, good.size() / 2);
    const SavedGame backup = readSave(folder, 1, settings);
    expect(backup.game && backup.is_backup && backup.game->money != 77, "half a file: the game saved before is taken");
    writeSave(folder, 1, game);
    expect(readSave(folder, 1, settings).game->money == 77 && !readSave(folder, 1, settings).is_backup, "saving mends it");
    std::ofstream(path, std::ios::binary | std::ios::trunc) << "{}";
    std::filesystem::remove(folder / "big_game_1.backup.json");
    expect(readSave(folder, 1, settings).is_damaged, "something else is no saved game");
    std::filesystem::remove_all(folder);

    const auto idOf = [](const std::string& key) { return *TextId::parse(key); };
    BigGame kept = started(settings);
    keepValue(kept, idOf("shop:wins"), Json{3.0});
    keepValue(kept, idOf("other:wins"), Json{true});
    std::string problem;
    const std::optional<BigGame> again = gameOf(saveOf(kept), settings, problem);
    const Json* const wins = again ? keptValue(*again, idOf("shop:wins")) : nullptr;
    expect(wins != nullptr && wins->as<double>() != nullptr && *wins->as<double>() == 3 && keptValue(*again, idOf("shop:none")) == nullptr, "what a mod keeps is saved with the game");
    keepValue(kept, idOf("shop:wins"), std::nullopt);
    expect(keptValue(kept, idOf("shop:wins")) == nullptr && keptValue(kept, idOf("other:wins")) != nullptr, "and can be taken away");
    int count = 0;
    while (count < 200 && keepValue(kept, idOf("shop:v" + std::to_string(count)), Json{1.0})) {
        count++;
    }
    expect(count == static_cast<int>(MOST_KEPT) && keepValue(kept, idOf("shop:v5"), Json{2.0}), "up to a limit");

    std::string error;
    Json newer = saveOf(game);
    std::get<Json::Object>(newer.value)[0].second.value = 2.0;
    expect(!gameOf(newer, settings, error) && error.find("newer") != std::string::npos, "a newer version's isn't touched");
    std::mt19937 numbers(64);
    int readable = 0;
    for (int i = 0; i < 20'000; i++) {
        std::string bad = good;
        for (unsigned change = numbers() % 4 + 1; change > 0; change--) {
            bad[numbers() % bad.size()] = "0123456789-e.,:\"{}[]x"[numbers() % 21];
        }
        const std::optional<Json> json = parseJson(bad, error);
        const std::optional<BigGame> read = json ? gameOf(*json, settings, error) : std::nullopt;
        const bool is_safe = !read || (read->level < settings.levels.size() && read->race < settings.levels[read->level].races.size() && read->money >= 0 && read->rider < 20 && read->rider >= 0);
        readable += read ? 1 : 0;
        if (!is_safe) {
            expect(false, "a damaged game stays within the settings");
            break;
        }
    }
    expect(readable > 100, "20000 damaged ones");
}

}  // namespace

int main() {
    std::vector<std::string> problems;
    const BigGameSettings settings = readBigGameSettings(BIG_GAME_FOLDER, problems);
    testSettings(settings, problems);
    if (settings.levels.size() == 5) {
        testShop(settings);
        testRaces(settings);
        testBills(settings);
        testSaves(settings);
    }
    return finishTest("big_game_test");
}
