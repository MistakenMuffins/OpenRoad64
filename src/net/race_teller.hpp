// Tells the clients everything in the World that players must agree on, except movement. It remembers
// what they were told and looks for differences after every step, so the host's code, scripts and
// the console may change the World as they like, without thinking of the network.
#pragma once

#include <functional>
#include <map>
#include <vector>

#include "net/messages.hpp"

class RaceTeller {
public:
    // Sends one reliable message to whomever it should reach.
    using Send = std::function<void(const ByteWriter&)>;

    // A race began or ended at this step of the host. Call it before telling anything else of it.
    void tellRace(const World& world, std::uint32_t step, const Send& to_all);
    void tellChanges(const World& world, std::uint32_t step, const Send& to_all);
    // To somebody new: what all the others know.
    void tellEverything(const Send& to_one) const;

    std::uint32_t race() const { return m_race; }

private:
    struct ToldRider {
        RiderId id;  // nobody: that slot is free
        Rider rider;
        std::uint32_t told_at = 0;  // step
    };
    struct ToldValue {
        SharedValue value;
        std::uint32_t told_at = 0;
    };

    // The number that stands for a TextId; tells it first if it is new.
    std::uint32_t numberOf(const TextId& id, const Send& to_all);
    ByteWriter raceMessage() const;
    ByteWriter riderMessage(const ToldRider& told) const;
    ByteWriter skyMessage() const;
    ByteWriter valueMessage(const TextId& id, const SharedValue& value) const;
    void tellRiders(const World& world, std::uint32_t step, const Send& to_all);
    void tellValues(const World& world, std::uint32_t step, const Send& to_all);

    std::vector<TextId> m_names;
    std::map<TextId, std::uint32_t> m_name_numbers;
    std::uint32_t m_race = 0;  // 1 is the first
    std::uint32_t m_race_began = 0;
    bool m_is_running = false;
    TextId m_track;
    std::vector<ToldRider> m_riders;  // by slot
    Sky m_sky;
    std::uint32_t m_sky_told_at = 0;
    std::map<TextId, ToldValue> m_values;
};
