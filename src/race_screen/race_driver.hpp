// What moves a race on, for the race screen: here on this PC, or later a client of a host somewhere else. The screen
// only reads the World, knows which riders are its own, and hands over what they do.
#pragma once

#include <optional>
#include <span>
#include <vector>

#include "assets/assets.hpp"
#include "game/physics/ride.hpp"
#include "game/world.hpp"
#include "race_choices.hpp"

class RaceDriver {
public:
    virtual ~RaceDriver() = default;

    virtual const World& world() const = 0;
    virtual std::span<const RiderId> ownRiders() const = 0;  // by the number of the player on this PC

    // One step of world().rules.stepSeconds(). `inputs`: by player, as ownRiders(). Adds what happened to `events`, for sounds and
    // the like; they change nothing.
    virtual void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) = 0;

    // Whether the race stands still while somebody has the menu open, and may begin again. Online it doesn't.
    virtual bool canStop() const = 0;
    // From the countdown on, with the same riders; their IDs may be others. Only with canStop().
    virtual void restart() = 0;
    // The original's bugs that the host decides. Does nothing if somebody else is the host.
    virtual void setBugs(const OriginalBugs& bugs) = 0;
};

// A race on this PC alone.
class LocalRace : public RaceDriver {
public:
    // `assets` have to stay. ownRiders() is empty if there is no such race. With the same `seed` and input it goes the
    // same way again; without one each race is another.
    LocalRace(const Assets& assets, const RaceChoices& choices, const OriginalBugs& bugs, std::optional<std::uint32_t> seed = std::nullopt);

    const World& world() const override { return m_world; }
    std::span<const RiderId> ownRiders() const override { return m_riders; }
    void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override;
    bool canStop() const override { return true; }
    void restart() override;
    void setBugs(const OriginalBugs& bugs) override;

private:
    const Assets& m_assets;
    const RaceChoices m_choices;
    const std::optional<std::uint32_t> m_seed;
    World m_world;
    std::vector<RiderId> m_riders;
    std::vector<RiderInput> m_inputs;  // by slot
};
