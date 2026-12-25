// The race as one client sees it: its own riders run ahead of the host, so that they answer at once,
// and are corrected when the host saw it differently. All other riders are moved forward to the same
// moment. At racing speed, showing them where the news left them would be many metres wrong.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "game/stand_in_ride.hpp"
#include "net/messages.hpp"

// Learns how one clock runs against another from packets that take unevenly long. It keeps the
// latest samples and answers with nearly the lowest, so that slow packets are on time too.
class ClockSamples {
public:
    void add(double sample);
    double nearlyLowest() const;
    bool isEmpty() const { return m_count == 0; }

private:
    std::array<double, 64> m_samples{};
    std::size_t m_count = 0;
};

// A clock beside local time that is steered gently, because a jump would show.
struct SteeredClock {
    double offset = 0;  // steps to add to local time
    bool is_started = false;
    void steer(double target, double elapsed_steps);
};

struct ShownRider {
    RiderId id;
    RiderMotion motion;
    int local_player = -1;  // which of ours, or -1
};

struct ClientStats {
    std::uint64_t snapshots = 0;  // steps for which any packet came
    std::uint64_t parts_expected = 0;
    std::uint64_t parts_received = 0;
    std::uint64_t snapshots_whole = 0;
    std::uint64_t attacks_touched = 0;  // own attacks that reached somebody on this screen
    std::uint64_t corrections = 0;      // own riders moved more than 5 cm by the host
    float largest_correction = 0;       // metres
    double total_correction = 0;
};

class ClientRace {
public:
    explicit ClientRace(std::size_t local_players) : m_locals(local_players) { m_world.rules.steps_per_second = STEPS_PER_SECOND; }

    World& world() { return m_world; }
    const World& world() const { return m_world; }

    // --- What the host tells ---
    void begin(std::uint32_t race, std::uint32_t began_at, bool is_running, const TextId& track);
    // New, or changed. The caller has limited the slot.
    void putRider(RiderId id, Rider rider);
    void removeRider(RiderId id);
    void setLocalRiders(const std::vector<RiderId>& riders);
    // Gives the round trip in seconds if this packet shows one.
    std::optional<double> receiveSnapshot(ByteReader& reader);

    // --- Every frame: startUpdate(), then what has arrived, then advance() ---
    void startUpdate(double now);
    // Runs the steps of the own riders that are due. True if there were any: then send inputBody().
    bool advance(std::span<const RiderInput> inputs, double round_trip);
    ByteWriter inputBody() const;

    std::vector<RiderId> localRiders() const;
    // Everyone as they should be drawn now.
    std::vector<ShownRider> shownRiders() const;
    // The others where they are at step(), exactly as the host will rebuild it to judge an attack.
    std::vector<ShownRider> judgedRiders() const { return othersAt(lookBack()); }
    // Of the host's steps: the last one that the own riders have done.
    std::uint32_t step() const { return m_step; }
    float lookBack() const;  // steps from there to the news about others
    const ClientStats& stats() const { return m_stats; }

private:
    struct Sample {
        std::uint32_t step;
        RiderMotion motion;
    };
    struct Other {  // kept for every slot beside its Rider
        std::vector<Sample> samples;  // oldest first
        RiderMotion drawn;            // follows the real place smoothly
        bool is_drawn = false;
    };
    struct Local {
        RiderId id;
        bool is_placed = false;  // the host has said where it is
        RiderMotion before;      // a step ago, for drawing between steps
        Vec3f error;             // what is left to smooth away of the last corrections
        bool wants_attack = false;
    };
    struct LocalStep {  // what the own riders did in one step
        std::uint32_t step = 0;
        std::vector<SeenInput> inputs;   // one for each
        std::vector<RiderMotion> after;
        double clock_offset = 0;  // the own clock's at that time
        double local_time = 0;
    };

    LocalStep& stepAt(std::uint32_t step) { return m_steps[step % STEP_HISTORY]; }
    // Null if that player's rider isn't steered here: gone, or given to the computer by a script.
    Rider* steeredRider(std::size_t player);
    int localPlayer(RiderId id) const;
    bool isSteeredHere(RiderId id) const;
    void setRaceStep();
    void reconcile(const SnapshotStart& start);
    std::vector<bool> moveLocals(const std::vector<SeenInput>& inputs, std::uint32_t step);
    std::vector<RiderMotion> localMotions();
    void stepLocals(std::span<const RiderInput> wanted);
    void aim(std::size_t player, SeenInput& seen);
    std::vector<ShownRider> othersAt(float look_back) const;
    void smoothOthers(float elapsed);

    World m_world;
    std::uint32_t m_race = 0;
    std::uint32_t m_race_began = 0;
    std::vector<Local> m_locals;
    std::vector<Other> m_others;  // by slot

    double m_last_update = -1;
    double m_elapsed = 0;           // steps since the last update
    double m_local_time = 0;        // in steps
    SteeredClock m_view_clock;      // the host's steps, as other riders are shown
    SteeredClock m_own_clock;       // the host's steps for the own riders; runs ahead
    ClockSamples m_view_samples;
    ClockSamples m_own_samples;
    std::optional<double> m_new_view_sample;  // of this update
    std::optional<double> m_new_own_sample;

    std::uint32_t m_newest_snapshot = 0;
    std::uint32_t m_newest_echo = 0;  // the newest input that the host has confirmed
    std::uint32_t m_parts_seen = 0;
    std::uint32_t m_step = 0;
    std::vector<LocalStep> m_steps = std::vector<LocalStep>(STEP_HISTORY);
    ClientStats m_stats;
};
