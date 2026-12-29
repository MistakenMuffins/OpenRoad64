// The race as one client has it, twice:
//
// - The confirmed World is the host's, to the last bit, as far as the host's news have come. It does the same steps with
//   the same input as the host did.
// - The shown World runs ahead of it to the moment at which the host will be when our input gets there. So the own riders
//   answer at once, and all others are shown at that same moment, with the real physics: who is beside whom is beside
//   him. What the others press by then isn't known yet; they go on as they last did.
//
// Every news of the host either says what we had assumed, or the steps since then are done again. What that changes glides
// into the picture, see corrections().
#pragma once

#include <array>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "game/correction.hpp"
#include "game/physics/ride.hpp"
#include "net/light_delay.hpp"
#include "net/messages.hpp"
#include "net/race_watcher.hpp"

// Learns how one clock runs against another from packets that take unevenly long. It keeps the
// latest samples and answers with nearly the lowest, so that slow packets are on time too.
class ClockSamples {
public:
    void add(double sample);
    double nearlyLowest() const;
    bool isEmpty() const { return m_count == 0; }
    void clear() { m_count = 0; }

private:
    std::array<double, 64> m_samples{};
    std::size_t m_count = 0;
};

// A clock beside local time that is steered gently, because a jump would show.
struct SteeredClock {
    double offset = 0;  // seconds to add to local time
    bool is_started = false;
    void steer(double target, double elapsed);
};

struct ClientStats {
    std::uint64_t steps_confirmed = 0;
    std::uint64_t reruns = 0;           // how often the shown World was built anew
    std::uint64_t steps_again = 0;      // done for that
    std::uint64_t whole_worlds = 0;     // got from the host
    std::uint64_t disagreements = 0;    // a checksum differed, or a change made no sense
    // Of the pictures, so of riders whose place jumped more than 5 cm:
    std::uint64_t own_corrections = 0;
    std::uint64_t other_corrections = 0;
    std::uint64_t cuts = 0;  // too far to glide
    float largest_own = 0;   // metres
    float largest_other = 0;
    double total_own = 0;
    double total_other = 0;
};

class ClientRace {
public:
    ClientRace(const WorldMap& map, std::size_t players) : m_map(map), m_players(players) {}

    // Where the scripts put their content, before anything comes from the host.
    World& startWorld() { return m_confirmed; }
    const Content& content() const { return m_confirmed.content; }
    void setPlayers(std::vector<std::uint32_t> numbers) { m_players = std::move(numbers); }
    // Of the confirmed World. Has to stay until there is another one, or null.
    void setWatcher(RaceWatcher* watcher) { m_watcher = watcher; }

    // --- What the host tells. False: it makes no sense ---
    bool receiveWhole(ByteReader& reader);
    bool receiveChanges(ByteReader& reader);
    // Gives the round trip in seconds if this packet shows one.
    std::optional<double> receiveSteps(ByteReader& reader, double now);
    // Something was wrong since the last call, and the whole World has to come again.
    bool takeAskWhole() { return std::exchange(m_asks_whole, false); }

    // --- Every frame: what has arrived, then catchUp(), then the steps that are due ---
    void catchUp(double now);
    // When the next step is due, in the same seconds as `now`. Never before the first news.
    double nextStepTime() const;
    // Does it. Adds what happens to the own riders, and what the host has confirmed for the others. False if that
    // isn't possible: nothing has been heard from the host for too long.
    bool step(double now, std::span<const RiderInput> inputs, std::vector<RideEvent>& events);
    InputPacket inputPacket() const;

    // The shown World. is_running is false while the host has no race on.
    const World& world() const { return m_shown; }
    const World& confirmedWorld() const { return m_confirmed; }
    std::uint32_t step() const { return m_step; }  // of the shown World, in the host's count
    std::uint32_t confirmedStep() const { return m_confirmed_step; }
    bool hasWorld() const { return m_has_world; }
    // Counts the races that have begun, so that the picture can begin anew too.
    std::uint32_t raceNumber() const { return m_race_number; }
    // By player at this PC; RiderId() for one who has none.
    std::vector<RiderId> localRiders() const;
    std::span<const RiderCorrection> corrections() const { return m_corrections; }
    const ClientStats& stats() const { return m_stats; }

private:
    struct Change {
        PartKey key;
        Bytes bytes;
    };
    bool takeChange(std::uint32_t before_step, ByteReader& reader);
    // The host's news of one step, as they come in.
    struct News {
        std::vector<Bytes> pieces;
        std::uint32_t missing = 0;
        std::vector<Change> changes;
    };
    struct Whole {  // on its way
        std::uint32_t step = 0;
        std::uint32_t parts = 0;
        std::vector<RiderInput> inputs;
        std::vector<Change> changes;
    };
    struct OwnStep {
        std::uint32_t step = 0;
        double at = 0;  // local time
        double clock_offset = 0;
        std::vector<RiderInput> players;  // what the own ones did
        std::vector<RiderInput> assumed;  // what everybody did, by slot
    };
    struct Reported {
        RideEventKind kind;
        RiderId rider;
        VehicleId vehicle;
        std::uint32_t step;
    };

    bool isOwn(const Rider& rider) const;
    // Whether it happened to one of ours, or to the vehicle that they drive.
    bool isOwn(const RideEvent& event, const World& world) const;
    double stepSeconds() const { return m_shown.realStepSeconds(); }
    OwnStep& ownStep(std::uint32_t step) { return m_own_steps[step % INPUT_HISTORY]; }
    void startOver(const char* why);
    bool takeWhole();
    void noteRace();
    bool confirmStep(News& news);
    void rerun();
    std::vector<RiderInput> assumedInputs(std::uint32_t step);
    void reportConfirmed(std::span<const RideEvent> events);
    bool wasReported(const RideEvent& event, std::uint32_t step) const;
    void glide(const World& before);
    void fadeCorrections();
    void showLights();

    const WorldMap& m_map;
    std::vector<std::uint32_t> m_players;  // Rider::player of those at this PC

    World m_confirmed;
    World m_shown;
    std::uint32_t m_confirmed_step = 0;
    std::uint32_t m_step = 0;
    bool m_has_world = false;
    bool m_is_fresh = false;  // the confirmed World just came whole
    bool m_is_assumed_right = false;  // every step since the shown World was last built went as assumed
    std::vector<RiderInput> m_confirmed_inputs;  // of the confirmed step, by slot
    std::map<std::uint32_t, News> m_news;        // of steps to come
    std::optional<Whole> m_whole;
    bool m_asks_whole = false;
    RaceWatcher* m_watcher = nullptr;
    std::uint32_t m_race_number = 0;
    std::uint32_t m_race_began = 0;  // before which step

    std::vector<OwnStep> m_own_steps = std::vector<OwnStep>(INPUT_HISTORY);
    std::vector<RideEvent> m_waiting_events;  // confirmed, for the next step()
    std::vector<Reported> m_reported;
    std::vector<RiderCorrection> m_corrections;
    LightDelay m_light_delay;

    SteeredClock m_clock;  // local time to that of the shown steps
    ClockSamples m_samples;
    double m_last_time = -1;
    std::uint32_t m_newest_news = 0;
    std::uint32_t m_newest_echo = 0;  // the newest input that the host has confirmed
    ClientStats m_stats;
};
