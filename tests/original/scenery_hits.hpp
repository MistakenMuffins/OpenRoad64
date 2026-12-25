// What the computer's riders run into in a whole race, in the original and in ours, and why they didn't ride round it.
#pragma once

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "game/race/track_path.hpp"
#include "race.hpp"

// Why a thing wasn't avoided.
enum class HitReason {
    RACE_SIGN,     // the race's own signs are never in the list of obstacles
    TRUCK,         // nor are parked lorries
    BESIDE_ROAD,   // it stands further out than the list goes: beyond the shoulders' inner band
    LONG_PATH,     // that too, but only because on paths over 10 km less of the band counts
    FORGOTTEN,     // there was no room for it in the list
    LATER_ROUND,   // on a circuit nobody looks at the list any more
    KNOWN,         // it was in the list, and they hit it all the same
};
constexpr std::size_t HIT_REASON_COUNT = 7;
constexpr const char* HIT_REASONS[HIT_REASON_COUNT] = {"a sign of the race",  "a parked lorry",  "too far beside the road", "long path, so less of the shoulder counts",
                                                       "forgotten, no room", "a later round", "in the list"};

struct SceneryHit {
    float seconds = 0;
    RiderId rider;
    int kind = 0;       // in WorldMap::object_kinds
    Vec2f place;        // of the thing
    float impulse = 0;  // the hardest while they touch
    int lap = 0;
    HitReason reason = HitReason::KNOWN;
    bool is_after_target = false;  // a rider that they want to hit decided where they wanted to ride
    bool is_at_start = false;      // the first 100 m, where everybody keeps their place
    bool was_off_road = false;     // they were beside the road already
    bool was_touched = false;      // by another rider or a blow, within 2 seconds
    bool was_upright = false;      // not sliding or in the air
    bool has_rider = false;        // else it is only the bike that slides on
};

// Counts single steps in which a bike touches something; a hit is all of them until they are apart for 2 seconds.
class SceneryHits {
public:
    explicit SceneryHits(OriginalRace& race);

    // For each step of ours, with the race before it: compares who touched what and how hard. False if it isn't the same.
    bool addStep(const World& before, const std::vector<RideEvent>& ours, float seconds);

    const std::vector<SceneryHit>& hits() const { return m_hits; }
    int touches() const { return m_touches; }

private:
    struct Touched {
        RiderId rider;
        int kind = 0;
        Vec2f place;
        float radius = 0;
        bool is_placed = false;
        bool is_box = false;
        float impulse = 0;
        struct Thing {
            int kind;
            Vec2f place;
            float radius;
            bool is_placed;
        };
        std::optional<Thing> found = {};
    };

    void noteTouch(u32 function, bool is_box);
    HitReason reasonFor(const World& world, const Rider& rider, const Touched& touched) const;

    OriginalRace& m_race;
    std::vector<Touched> m_original;                    // in this step
    // Where somebody wanted to ride before they looked at what is in the way.
    struct Wish {
        float wanted = 0, cruise_offset = 0, left_edge = 0, right_edge = 0;
    };
    std::map<u32, Wish> m_wishes, m_wishes_before;      // of this step and the last one, by the rider's number
    std::map<u32, float> m_touched_by_others;           // when, by the rider's number
    std::vector<SceneryHit> m_hits;
    std::map<std::pair<u32, std::pair<float, float>>, std::pair<std::size_t, float>> m_open;  // the hit, and when they last touched
    int m_touches = 0;
};

// Numbers of hits by bikes with their rider on.
struct HitSummary {
    using Counts = std::array<int, HIT_REASON_COUNT>;
    int all = 0, hard = 0, without_rider = 0, at_start = 0, later_rounds = 0;
    Counts by_reason{}, off_road{}, after_target{}, touched{}, tumbling{};
    std::map<int, Counts> by_kind;
    int together = 0;  // two riders or more hit the same thing within 3 seconds
    int together_after_target = 0, most_together = 0;
    Counts together_by_reason{};
    int several_things = 0;  // a rider hits another thing within 3 seconds
};
HitSummary summarize(const std::vector<SceneryHit>& hits);
