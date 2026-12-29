#include "game/riders/pick.hpp"

#include <algorithm>
#include <numeric>

#include "game/core/float_mode.hpp"
#include "game/core/numbers.hpp"
#include "game/race/rules.hpp"

namespace {

// Where a player counts whose own gang has no place left: two gangs like it, and the one that the first computer rider
// then comes from.
struct OtherGangs {
    Gang second;
    Gang third;
    Gang first_rider;
};
OtherGangs otherGangs(Gang gang, Random& random) {
    switch (gang) {
        case Gang::THRASHERS: return {Gang::THRASHERS_2, Gang::SOLO_THRASHER_BIKE, Gang::RUMBLERS};
        case Gang::THRASHERS_2: return {Gang::THRASHERS, Gang::SOLO_THRASHER_BIKE, Gang::RUMBLERS_2};
        case Gang::RUMBLERS: return {Gang::RUMBLERS_2, Gang::SOLO_RUMBLER_BIKE, Gang::THRASHERS};
        case Gang::RUMBLERS_2: return {Gang::RUMBLERS, Gang::SOLO_RUMBLER_BIKE, Gang::THRASHERS_2};
        case Gang::SOLO_THRASHER_BIKE: return {Gang::THRASHERS, Gang::THRASHERS_2, Gang::RUMBLERS};
        case Gang::SOLO_RUMBLER_BIKE: return {Gang::RUMBLERS, Gang::RUMBLERS_2, Gang::THRASHERS};
        default: break;
    }
    if (RR_rand01(random) < 0.5f) {
        return {Gang::THRASHERS, Gang::THRASHERS_2, Gang::RUMBLERS};
    }
    return {Gang::RUMBLERS, Gang::RUMBLERS_2, Gang::THRASHERS};
}

struct Candidate {
    TextId profile;
    int used = 0;
};

class RiderPicker {
public:
    RiderPicker(const RiderTables& tables, const RiderPick& pick, Random& random) : m_pick(pick), m_random(random) {
        for (const auto& [id, profile] : tables.profiles) {
            if (profile.level == pick.level) {
                m_candidates[profile.gang].push_back({id});
            }
        }
    }

    std::vector<PickedRider> run(const RiderTables& tables, const std::vector<Gang>& players) {
        const Gang first_gang = players.empty() ? Gang::NONE : players.front();
        for (std::size_t i = 0; i < m_pick.counts.size(); i++) {
            const Gang gang = tables.gang_order[static_cast<std::size_t>(first_gang)][i];
            m_left[gang] = m_pick.counts[i];
        }
        const int total = std::accumulate(m_pick.counts.begin(), m_pick.counts.end(), 0) - static_cast<int>(players.size());
        takePlayers(players);
        findSkills(total);
        std::vector<PickedRider> picked;
        for (int i = 0; i < total && nextGroup(); i++) {
            std::vector<Candidate>& candidates = m_candidates[m_group];
            Candidate& rider = candidates[static_cast<std::size_t>(m_group == Gang::COPS ? choosePolice(candidates) : choose(candidates))];
            picked.push_back({rider.profile, rider.used % 2});
            rider.used++;
            m_left[m_group]--;
            m_group = after(m_group);
        }
        return picked;
    }

private:
    template <typename T>
    using ByGang = EnumArray<T, Gang, GANG_COUNT>;

    static Gang after(Gang gang) { return gang == Gang::NONE ? Gang::THRASHERS : static_cast<Gang>(static_cast<int>(gang) + 1); }

    void takePlayers(const std::vector<Gang>& players) {
        for (const Gang gang : players) {
            if (m_left[gang] > 0) {
                m_left[gang]--;
                continue;
            }
            const OtherGangs others = otherGangs(gang, m_random);
            m_group = others.first_rider;
            if (m_left[others.second] > 0) {
                m_left[others.second]--;
            } else if (m_left[others.third] > 0) {
                m_left[others.third]--;
            }
        }
    }

    // The police leave theirs unused.
    void findSkills(int total) {
        const auto within = [](float skill) { return RR_clampF(skill, 0.01f, 0.99f); };
        float skill = within(m_pick.skill_max);
        const float step = (skill - within(m_pick.skill_min)) / static_cast<float>(total - m_pick.first_count);
        for (int i = 0; i < total; i++) {
            if (i >= m_pick.first_count) {
                skill -= step;
            }
            m_skills.push_back(i < m_pick.first_count ? within(m_pick.first_skill) : skill);
        }
    }

    // The next gang that still gets a rider. Not every gang rides in every kind of race. In the original's that never
    // matters; here the other gangs then take its places. False if there is nobody at all.
    bool nextGroup() {
        for (const bool needs_place : {true, false}) {
            for (int i = 0; i < GANG_COUNT; i++) {
                const bool has_place = needs_place ? m_left[m_group] > 0 : m_group != Gang::COPS;
                if (has_place && !m_candidates[m_group].empty()) {
                    return true;
                }
                m_group = after(m_group);
            }
        }
        return false;
    }

    int choosePolice(const std::vector<Candidate>& candidates) {
        const int count = static_cast<int>(candidates.size());
        const int pick = RR_randI(m_random, count * 100) / 100;
        return candidates[static_cast<std::size_t>(pick)].used > 0 ? (pick + 1) % count : pick;
    }

    // The better the skill, the nearer to the start of the list; but now and then the one before or behind that.
    int choose(const std::vector<Candidate>& candidates) {
        const int count = static_cast<int>(candidates.size());
        int pick = wholePart((1.0f - m_skills[m_next_skill++]) * static_cast<float>(count));
        if (pick != 0) {
            const float roll = RR_rand01(m_random);
            if (roll < 0.25f && candidates[static_cast<std::size_t>(pick) - 1].used < 2) {
                pick--;
            } else if (0.75f < roll) {
                pick++;
            }
            pick = count >= 2 ? RR_clampI(pick, 1, count - 1) : 0;
        }
        return RR_clampI(pick, 0, count - 1);
    }

    const RiderPick& m_pick;
    Random& m_random;
    ByGang<std::vector<Candidate>> m_candidates;
    ByGang<int> m_left{};  // how many riders of each gang are still to come
    std::vector<float> m_skills;
    std::size_t m_next_skill = 0;
    Gang m_group = Gang::RUMBLERS;
};

}  // namespace

std::vector<PickedRider> RR_cpuPickRiders(const RiderTables& tables, const RiderPick& pick, const std::vector<Gang>& players, Random& random) {
    const ConsoleFloats float_mode;
    return RiderPicker(tables, pick, random).run(tables, players);
}

RiderCharacter characterOf(const TextId& id, const RiderProfile& profile) {
    return {id, profile.drive, profile.fight, profile.pace};
}

int RR_skinPickUnused(const World& world, int skin) {
    const RiderFigure wanted = originalFigure(skin);
    bool is_taken = false;
    for (const auto [id, rider] : world.riders) {
        is_taken = is_taken || (rider.control == RiderControl::PLAYER && rider.figure == wanted);
    }
    if (!is_taken || skin >= FIRST_POLICE_SKIN) {
        return skin;
    }
    // In the original, too, only the wanted clothes count as taken. With several players somebody can still get those of
    // another one.
    const int first = skin / SKINS_PER_RANGE * SKINS_PER_RANGE;
    return skin == first ? first + 1 : first;
}

namespace {

// The race's for the police has none of its own.
RaceLevel profilesLevel(const World& world) { return world.rules.level == RaceLevel::COP ? RaceLevel::LEVEL_5 : world.rules.level; }

RiderId addComputerRider(World& world, const TextId& id, const RiderProfile& profile, int name) {
    const RiderId added = addRider(world, profile.names[static_cast<std::size_t>(name)], profile.bike, RiderControl::COMPUTER);
    if (Rider* const rider = world.riders.find(added)) {
        rider->figure = originalFigure(RR_skinPickUnused(world, profile.skin));
        rider->character = characterOf(id, profile);
        rider->gang = profile.gang;
        rider->first_weapon = profile.weapon;
        rider->info.is_cop = profile.gang == Gang::COPS;
        rider->is_active = !rider->info.is_cop;
    }
    return added;
}

// Of those who fit, the one who rides the fewest times already.
RiderId addLeastUsed(World& world, bool is_police) {
    const RaceLevel level = profilesLevel(world);
    const auto count_of = [&](const TextId& id) {
        int count = 0;
        for (const auto [other, rider] : world.riders) {
            count += rider.character.profile == id ? 1 : 0;
        }
        return count;
    };
    const TextId* chosen = nullptr;
    const RiderProfile* profile = nullptr;
    int least = 0;
    for (const auto& [id, other] : world.content.riders.profiles) {
        const bool fits = other.level == level && (other.gang == Gang::COPS) == is_police;
        if (const int count = fits ? count_of(id) : 0; fits && (chosen == nullptr || count < least)) {
            chosen = &id;
            profile = &other;
            least = count;
        }
    }
    return chosen != nullptr ? addComputerRider(world, *chosen, *profile, least % 2) : RiderId();
}

}  // namespace

RiderId addPoliceRider(World& world) { return addLeastUsed(world, true); }
RiderId addPoliceRider(World& world, const TextId& profile) {
    const RiderProfile* const found = world.content.riders.profiles.find(profile);
    const RiderId added = found != nullptr ? addComputerRider(world, profile, *found, 0) : RiderId();
    if (Rider* const rider = world.riders.find(added)) {
        rider->gang = Gang::COPS;
        rider->info.is_cop = true;
        rider->is_active = false;
    }
    return added;
}
RiderId addComputerRacer(World& world) { return addLeastUsed(world, false); }

void addComputerRiders(World& world, const RiderGroups* groups) {
    if (modeRules(world).roams) {
        return;  // they only know the way along a track
    }
    constexpr float SKILL_RANGE = 0.5f;  // some are so much better, and some so much worse
    const ComputerRiders& wished = world.rules.computer_riders;
    const int police = std::clamp(world.rules.police.most_riders, 0, MOST_POLICE_RIDERS);
    if (wished.count <= 0 && police <= 0) {
        return;
    }
    std::vector<Gang> players;
    for (auto [id, rider] : world.riders) {
        const BikeKind* const bike = world.content.bikes.find(rider.bike);
        if (groups == nullptr) {
            rider.gang = bike != nullptr ? bike->tuning.gang : Gang::NONE;
        }
        players.push_back(rider.gang);
    }
    RiderPick pick;
    pick.level = profilesLevel(world);
    pick.skill_min = wished.skill - SKILL_RANGE;
    pick.skill_max = wished.skill + SKILL_RANGE;
    // GRID_COLUMNS in the decomp's race_setup.c: the first player's gang and its rivals, and a third one.
    if (wished.count > 0 && groups != nullptr) {
        pick.counts = *groups;
    } else if (wished.count > 0) {
        const int racers = static_cast<int>(players.size()) + std::min(wished.count, MOST_COMPUTER_RIDERS);
        pick.counts[0] = (racers + 2) / 3;
        pick.counts[1] = (racers + 1) / 3;
        pick.counts[3] = racers / 3;
    } else {
        players.clear();  // only the police comes: nobody has to fit into the gangs
    }
    pick.counts[RiderTables::POLICE_GROUP] = police;
    for (const PickedRider& picked : RR_cpuPickRiders(world.content.riders, pick, players, world.random)) {
        addComputerRider(world, picked.profile, *world.content.riders.profiles.find(picked.profile), picked.name);
    }
}
