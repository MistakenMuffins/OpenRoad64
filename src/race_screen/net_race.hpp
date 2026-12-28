// An online race for the race screen. It is the same for the host's own players and for all others: the World is that of
// this PC's client, which rides ahead of the host's news. See docs/online.md.
#pragma once

#include "online/online_game.hpp"
#include "race_driver.hpp"

class NetRace : public RaceDriver {
public:
    // `game` has to stay, and to have a race: wantsRace().
    explicit NetRace(OnlineGame& game);
    ~NetRace() override;
    NetRace(const NetRace&) = delete;
    NetRace& operator=(const NetRace&) = delete;

    const World& world() const override { return m_game.client().world(); }
    std::span<const RiderId> ownRiders() const override { return m_riders; }
    Uint64 nextStep(Uint64 planned_ns, Uint64 now_ns) override;
    void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override;
    std::vector<Mod> mods() const override { return m_game.client().mods(); }
    bool hasOthers() const override { return true; }
    bool canStop() const override { return false; }
    bool canRestart() const override { return m_game.isHost(); }
    void restart() override { m_game.restartRace(); }
    std::uint32_t raceNumber() const override { return m_game.client().race().raceNumber(); }
    void setBugs(const OriginalBugs& bugs) override { m_game.setBugs(bugs); }
    bool canEdit() const override { return m_game.isHost(); }
    void edit(const RaceEdit& edit) override { m_game.editRace(edit); }
    void restartWith(const RaceChoices& choices, const OriginalBugs& bugs) override { m_game.startRace(choices, bugs); }
    std::span<const RiderCorrection> corrections() const override { return m_game.client().race().corrections(); }
    bool isOver() const override { return m_game.isOver() || !world().is_running; }
    std::string notice() const override;
    std::optional<Replay> takeReplay() override;

private:
    OnlineGame& m_game;
    ReplayRecorder m_recorder;
    std::vector<RiderId> m_riders;
    Uint64 m_now_ns = 0;
    Uint64 m_waits_until_ns = 0;  // the host is silent, so there was no step to do
};
