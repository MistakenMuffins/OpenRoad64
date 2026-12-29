// What moves a race on, for the race screen: a race on this PC alone, or an online one (net_race.hpp). The screen
// only reads the World, knows which riders are its own, and hands over what they do.
#pragma once

#include <SDL3/SDL.h>

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "assets/assets.hpp"
#include "game/correction.hpp"
#include "game/physics/ride.hpp"
#include "game/world.hpp"
#include "mods/mod.hpp"
#include "mods/race_scripts.hpp"
#include "net/script_steps.hpp"
#include "replay/replay.hpp"
#include "settings/race_choices.hpp"

// Changes the race between two steps. It may run later, more than once and on another thread, so it has to bring everything along.
using RaceEdit = std::function<void(World& world, const WorldMap& map)>;

class ReplayRace;

class RaceDriver {
public:
    virtual ~RaceDriver() = default;

    virtual const World& world() const = 0;
    virtual std::span<const RiderId> ownRiders() const = 0;  // by the number of the player on this PC

    // When the next step is due, in SDL_GetTicksNS()'s time. By its own count the screen has `planned_ns`, a step after
    // the last one. Online the host's clock counts. Call it before each step.
    virtual Uint64 nextStep(Uint64 planned_ns, Uint64 /*now_ns*/) { return planned_ns; }
    // From one step to the next.
    virtual double stepSeconds() const { return world().realStepSeconds(); }
    // One step of world().rules.stepSeconds(). `inputs`: by player, as ownRiders(). Adds what happened to `events`, for sounds and
    // the like; they change nothing.
    virtual void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) = 0;

    // Whether the last step can be done again with other input. Then the screen does each step as soon as its time begins,
    // and again whenever a player does something else before it ends: what he does shows at once, and the race still
    // goes exactly as if each step had been done once, at its end.
    virtual bool canRedo() const { return false; }
    // Instead of the last step. Its events come again.
    virtual void redo(std::span<const RiderInput>, std::vector<RideEvent>&) {}

    // Those that the race is ridden with, for the models that they bring along.
    virtual std::vector<Mod> mods() const { return {}; }

    // Others are there to talk to, and to watch once one can't ride any more: the race goes on without him.
    virtual bool hasOthers() const { return false; }
    // Whether the race stands still while somebody has the menu open, and may begin again. Online it doesn't.
    virtual bool canStop() const = 0;
    // From the countdown on, with the same riders; their IDs may be others. Only the host can.
    virtual bool canRestart() const = 0;
    virtual void restart() = 0;
    // Another number: another race has begun, perhaps on another track.
    virtual std::uint32_t raceNumber() const = 0;
    // The original's bugs that the host decides. Does nothing if somebody else is the host.
    virtual void setBugs(const OriginalBugs& bugs) = 0;

    // Whether the players here decide what happens in the race: not in a demo, and online only the host.
    virtual bool canEdit() const = 0;
    virtual void edit(const RaceEdit& edit) = 0;
    // Another race instead of this one, with the same players. Does nothing if canEdit() is false.
    virtual void restartWith(const RaceChoices& choices, const OriginalBugs& bugs) = 0;

    // The race so far, to be watched again; nothing if none is kept. Only once, when it is over or has been left.
    virtual std::optional<Replay> takeReplay() { return std::nullopt; }
    // Not null if this is one that is watched.
    virtual ReplayRace* replay() { return nullptr; }

    // Where to show riders until they have glided to where they are.
    virtual std::span<const RiderCorrection> corrections() const { return {}; }
    // There is no race any more: the host has ended it, or is gone.
    virtual bool isOver() const { return false; }
    // Something the players should know now, such as that nothing is heard from the host.
    virtual std::string notice() const { return {}; }
};

// A race on this PC alone.
class LocalRace : public RaceDriver {
public:
    // `assets` have to stay. ownRiders() is empty if there is no such race.
    // In a demo it is the computer rider who is watched. With the same `seed` and input it goes the
    // same way again; without one each race is another.
    // `mods`: in the order to load; only the gameplay ones count. Their worlds have to be in the assets already.
    LocalRace(const Assets& assets, const RaceChoices& choices, const OriginalBugs& bugs, std::optional<std::uint32_t> seed = std::nullopt, std::span<const Mod> mods = {});

    // Why there is no race; empty if there is one, or if the track isn't there.
    const std::string& problem() const { return m_problem; }

    const World& world() const override { return m_world; }
    std::span<const RiderId> ownRiders() const override { return m_riders; }
    void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override;
    bool canRedo() const override { return true; }
    void redo(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override;
    std::vector<Mod> mods() const override { return m_mods; }
    bool isOver() const override { return m_is_over; }
    bool canStop() const override { return !m_choices.demo; }
    bool canRestart() const override;  // in the Big Game only before the start: leaving costs money after it
    void restart() override;
    std::uint32_t raceNumber() const override { return m_race_number; }
    void setBugs(const OriginalBugs& bugs) override;
    bool canEdit() const override { return !m_choices.demo; }
    void edit(const RaceEdit& edit) override;
    void restartWith(const RaceChoices& choices, const OriginalBugs& bugs) override;
    std::optional<Replay> takeReplay() override;

private:
    bool loadMods(std::span<const Mod> mods);
    void addDemoRiders();
    void runScripts();  // after the last step, when nothing can change it any more
    void keepStep();  // the last one, for the replay: nothing can change it any more
    // Copies a race without what it has to ride, which is large and stays the same.
    static void copyRace(World& from, World& to);

    const Assets& m_assets;
    RaceChoices m_choices;
    const std::optional<std::uint32_t> m_seed;
    World m_world;
    World m_before;  // the last step; without its content
    std::uint32_t m_race_number = 0;
    std::vector<RiderId> m_riders;
    std::vector<RiderInput> m_inputs;  // by slot
    ReplayRecorder m_recorder;
    std::vector<Mod> m_mods;
    std::unique_ptr<RaceScripts> m_scripts;  // null if the mods have none that want to hear of the race
    ScriptSteps m_script_steps;
    std::vector<PartKey> m_changed;  // what the scripts have changed in the World before the last step
    std::string m_problem;
    bool m_is_over = false;          // a script has ended the race
    std::vector<RideEvent> m_events;  // of the last step
    bool m_has_step = false;          // one that isn't kept yet
    int m_changed_steps = 0;          // so many from the last one on begin with a race that was changed
};
