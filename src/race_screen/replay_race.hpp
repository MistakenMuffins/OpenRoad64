// A replay for the race screen: the whole race, in which one can go to any moment, or only its best crashes. It is ridden again
// step by step, so it can be seen from everywhere and sounds as it did.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "mods/race_scripts.hpp"
#include "race_driver.hpp"
#include "replay/highlights.hpp"

enum class ReplayPart { WHOLE_RACE, CRASHES };

class ReplayRace : public RaceDriver {
public:
    // `assets` have to stay. Null if it can't be shown here; `problem` then says why. `goes_on` is asked for each picture whether there
    // is still time for it: online the next race doesn't wait.
    static std::unique_ptr<ReplayRace> open(const Assets& assets, std::shared_ptr<const Replay> replay, ReplayPart part, std::function<bool(Uint64 now_ns)> goes_on,
                                            std::string& problem);

    const World& world() const override { return m_world; }
    std::span<const RiderId> ownRiders() const override { return {&m_watched, 1}; }  // who is watched
    void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override;
    double stepSeconds() const override;
    std::vector<Mod> mods() const override { return m_replay->mods; }
    bool canStop() const override { return true; }
    bool canRestart() const override { return false; }
    void restart() override {}
    std::uint32_t raceNumber() const override { return m_jumps; }  // another one after each jump, as the pictures have to begin anew
    void setBugs(const OriginalBugs&) override {}
    bool canEdit() const override { return false; }
    void edit(const RaceEdit&) override {}
    void restartWith(const RaceChoices&, const OriginalBugs&) override {}
    bool isOver() const override { return m_is_over; }
    ReplayRace* replay() override { return this; }

    void update(Uint64 now_ns);  // for each picture
    bool showsCrashes() const { return m_part == ReplayPart::CRASHES; }

    // --- What the viewer does ---
    void leave() { m_is_over = true; }
    bool isPaused() const { return m_is_paused; }
    void pause(bool is_paused);  // going on at the end begins anew
    float speed() const { return SPEEDS[m_speed]; }
    void changeSpeed(int direction);
    float seconds() const { return static_cast<float>(m_next) / rate(); }
    float length() const { return m_replay->seconds(); }
    void goTo(float seconds);  // with the next update()
    void watchNext(int direction);
    const Rider* watched() const { return m_world.riders.find(m_watched); }
    // The crashes.
    std::size_t crash() const { return m_clip; }
    std::size_t crashCount() const { return m_clips.size(); }
    void nextCrash();
    void setSlow(bool is_slow) { m_is_slow = is_slow; }  // as long as the viewer wants
    bool isSlow() const { return m_is_slow; }

private:
    static constexpr float SPEEDS[] = {0.1f, 0.25f, 0.5f, 1, 2, 4};
    static constexpr int USUAL_SPEED = 3;

    ReplayRace(const Assets& assets, std::shared_ptr<const Replay> replay, ReplayPart part, std::function<bool(Uint64)> goes_on);
    bool load(std::string& problem);
    void jump(std::uint32_t step);
    bool begin(const ReplayStep& step);
    float rate() const { return static_cast<float>(m_replay->steps_per_second); }
    std::uint32_t stepCount() const { return static_cast<std::uint32_t>(m_replay->steps.size()); }

    const Assets& m_assets;
    const std::shared_ptr<const Replay> m_replay;
    const ReplayPart m_part;
    const std::function<bool(Uint64)> m_goes_on;
    const std::vector<Highlight> m_clips;
    std::unique_ptr<RaceScripts> m_scripts;  // what they have done is in the replay: they only bring the race's content
    World m_world;
    RiderId m_watched;
    std::uint32_t m_next = 0;  // the step that comes next
    std::uint32_t m_jumps = 1;
    std::size_t m_clip = 0;
    int m_speed = USUAL_SPEED;
    std::optional<float> m_wanted;  // see goTo()
    bool m_is_slow = false;  // only for the crashes
    bool m_is_paused = false;
    bool m_is_over = false;
};
