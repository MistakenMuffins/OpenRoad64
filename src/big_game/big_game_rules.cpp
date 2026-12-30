#include "big_game_rules.hpp"

#include <algorithm>

namespace {

const BigGameLevel& levelOf(const BigGameSettings& settings, const BigGame& game) { return settings.levels[game.level]; }

bool sells(std::span<const ShopBike> shop, const TextId& bike) { return std::ranges::find(shop, bike, &ShopBike::bike) != shop.end(); }

bool isLastLevel(const BigGameSettings& settings, const BigGame& game) { return game.level + 1 >= settings.levels.size(); }

void giveLevelWeapon(const BigGameSettings& settings, BigGame& game) {
    const BigGameLevel& level = levelOf(settings, game);
    const Weapon weapon = game.is_cruiser ? level.cruiser_weapon : level.sports_weapon;
    std::uint8_t& count = game.weapons[weapon];
    count = static_cast<std::uint8_t>(std::min<int>(count + 1, WEAPON_MAX_CARRIED));
    game.in_hand = weapon;
}

bool isThrasher(Gang gang) { return gang == Gang::THRASHERS || gang == Gang::THRASHERS_2; }
bool isRumbler(Gang gang) { return gang == Gang::RUMBLERS || gang == Gang::RUMBLERS_2; }

void pay(BigGame& game, Money money) { game.money = std::clamp(game.money + money, -MOST_MONEY, MOST_MONEY); }

// The next race that is still to be done comes up by itself.
void chooseNextRace(const BigGameSettings& settings, BigGame& game) {
    const std::vector<BigGameRace>& races = levelOf(settings, game).races;
    if (timesQualified(game, races[game.race]) == 0) {
        return;
    }
    const auto open = std::ranges::find_if(races, [&game](const BigGameRace& race) { return !race.is_extra && timesQualified(game, race) == 0; });
    if (open != races.end()) {
        game.race = static_cast<std::size_t>(open - races.begin());
    }
}

}  // namespace

BigGame newBigGame(const BigGameSettings& settings) {
    BigGame game;
    game.money = settings.first_money;
    return game;
}

int timesQualified(const BigGame& game, const BigGameRace& race) {
    const auto found = game.qualified.find(race.track);
    return found == game.qualified.end() ? 0 : found->second;
}

bool isLevelDone(const BigGameSettings& settings, const BigGame& game) {
    return std::ranges::all_of(levelOf(settings, game).races, [&game](const BigGameRace& race) { return race.is_extra || timesQualified(game, race) > 0; });
}

Money prizeFor(const BigGame& game, const BigGameRace& race, std::size_t place) {
    return place < race.prizes.size() ? race.prizes[place] / (timesQualified(game, race) + 1) : 0;
}

float opponentsSkill(const BigGameSettings& settings, const BigGame& game) {
    const std::vector<BigGameRace>& races = levelOf(settings, game).races;
    const auto needed = std::ranges::count(races, false, &BigGameRace::is_extra);
    if (needed < 2) {
        return 0.5f;
    }
    const auto done = std::ranges::count_if(races, [&game](const BigGameRace& race) { return !race.is_extra && timesQualified(game, race) > 0; });
    const float share = static_cast<float>(done) / static_cast<float>(needed - 1);
    return std::clamp(settings.first_skill + share * (settings.last_skill - settings.first_skill), 0.01f, 0.99f);
}

std::span<const ShopBike> shopFor(const BigGameSettings& settings, const BigGame& game) {
    if (game.bike.empty()) {
        return levelOf(settings, game).shop;
    }
    return isLastLevel(settings, game) ? settings.last_shop : settings.levels[game.level + 1].shop;
}

bool buyBike(const BigGameSettings& settings, BigGame& game, const TextId& bike, bool is_cruiser, int rider) {
    const std::span<const ShopBike> shop = shopFor(settings, game);
    const auto found = std::ranges::find(shop, bike, &ShopBike::bike);
    if (found == shop.end() || found->price > game.money) {
        return false;
    }
    const bool is_first = game.bike.empty();
    pay(game, -found->price);
    game.bike = bike;
    game.is_cruiser = is_cruiser;
    game.rider = rider;
    if (is_first) {
        goSolo(game);
        giveLevelWeapon(settings, game);
    }
    return true;
}

GangOffer gangOffer(const BigGameSettings& settings, const BigGame& game) {
    GangOffer offer;
    offer.gang = game.is_cruiser ? Gang::RUMBLERS : Gang::THRASHERS;
    if (!isThrasher(game.gang) && !isRumbler(game.gang)) {
        offer.kind = GangOffer::Kind::JOIN;
        offer.dues = settings.join_dues;
    } else if (isRumbler(game.gang) == game.is_cruiser) {
        offer.kind = GangOffer::Kind::REJOIN;
        offer.dues = settings.rejoin_dues;
    } else {
        offer.kind = GangOffer::Kind::SWITCH;
        offer.dues = settings.switch_dues;
    }
    return offer;
}

bool joinGang(const BigGameSettings& settings, BigGame& game) {
    const GangOffer offer = gangOffer(settings, game);
    if (offer.dues > game.money) {
        return false;
    }
    pay(game, -offer.dues);
    game.gang = offer.gang;
    if (game.first_gang == Gang::NONE) {
        game.first_gang = offer.gang;
    }
    return true;
}

void goSolo(BigGame& game) { game.gang = game.is_cruiser ? Gang::SOLO_RUMBLER_BIKE : Gang::SOLO_THRASHER_BIKE; }

bool levelUp(const BigGameSettings& settings, BigGame& game) {
    if (isLastLevel(settings, game) || !isLevelDone(settings, game) || !sells(settings.levels[game.level + 1].shop, game.bike)) {
        return false;
    }
    game.level++;
    game.race = 0;
    game.qualified.clear();
    giveLevelWeapon(settings, game);
    return true;
}

RaceOutcome outcomeOf(const Rider& rider, bool has_given_up) {
    RaceOutcome outcome;
    outcome.kind = rider.info.busted     ? RaceOutcome::Kind::BUSTED
                   : rider.info.wrecked  ? RaceOutcome::Kind::WRECKED
                   : rider.info.finished ? RaceOutcome::Kind::FINISHED
                   : has_given_up        ? RaceOutcome::Kind::WRECKED
                                         : RaceOutcome::Kind::LEFT;
    outcome.place = rider.place > 0 ? rider.place - 1 : 0;
    outcome.race_time = rider.info.race_time;
    outcome.rivals_downed = rider.rivals_downed;
    outcome.police_knocked_out = rider.police_knocked_out;
    outcome.people_hit = rider.people_hit;
    outcome.weapons = rider.machine.weapon_count;
    outcome.in_hand = rider.body.attack.selected;
    return outcome;
}

RaceResult finishRace(const BigGameSettings& settings, BigGame& game, const RaceOutcome& outcome, Random& random) {
    constexpr int MOST_TIMES = 15;  // as many as the original counts
    RaceResult result;
    result.kind = outcome.kind;
    result.place = outcome.place;
    game.weapons = outcome.weapons;
    game.in_hand = outcome.in_hand;
    if (outcome.kind == RaceOutcome::Kind::LEFT) {
        return result;
    }
    game.race_time += outcome.race_time;
    const BigGameLevel& level = levelOf(settings, game);
    if (outcome.kind != RaceOutcome::Kind::FINISHED) {
        const bool is_busted = outcome.kind == RaceOutcome::Kind::BUSTED;
        (is_busted ? game.times_busted : game.times_wrecked)++;
        result.bill = is_busted ? level.busted_fine : level.repair_cost;
        pay(game, -result.bill);
        result.is_game_over = game.money < 0;
        return result;
    }
    const BigGameRace& race = level.races[game.race];
    const bool was_level_done = isLevelDone(settings, game);
    result.prize = prizeFor(game, race, outcome.place);
    result.bonus = static_cast<Money>(game.level + 1) * (Money{settings.rival_downed_bonus} * outcome.rivals_downed + Money{settings.police_knocked_out_bonus} * outcome.police_knocked_out +
                                                         Money{settings.person_hit_bonus} * outcome.people_hit);
    pay(game, result.prize + result.bonus);
    if (result.prize == 0 && !settings.consolation_prizes.empty()) {
        result.consolation_prize = settings.consolation_prizes[RR_randI(random, static_cast<int>(settings.consolation_prizes.size()))];
    }
    result.is_qualified = outcome.place < static_cast<std::size_t>(settings.qualifying_places);
    if (!result.is_qualified) {
        return result;
    }
    int& times = game.qualified[race.track];
    times = std::min(times + 1, MOST_TIMES);
    game.times_qualified++;
    result.is_level_done = isLevelDone(settings, game) && !(race.is_extra && was_level_done);  // he has been told before
    if (result.is_level_done) {
        result.is_game_won = isLastLevel(settings, game);
        result.is_level_up = levelUp(settings, game);
        result.needs_bike = !result.is_game_won && !result.is_level_up;
    }
    chooseNextRace(settings, game);
    return result;
}
