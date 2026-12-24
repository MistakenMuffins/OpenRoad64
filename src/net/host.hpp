// The host: the only place where the race really happens. Everyone connects to it in the same way,
// also a single player in the same program.
#pragma once

#include <deque>
#include <memory>
#include <optional>
#include <vector>

#include "net/end_reason.hpp"
#include "net/link.hpp"
#include "net/messages.hpp"
#include "net/race_teller.hpp"

struct HostSettings {
    std::vector<Mod> mods;  // those chosen for this race; players only need the gameplay ones
    MakeScripts make_scripts;
    TextId track;                         // nothing: no race yet, until a RaceRequest starts one
    std::vector<RiderWish> computer_riders;  // in every race
    std::size_t max_players = 256;
    std::size_t snapshot_packets = 2;        // at most this many for one client per snapshot
    // For sending mods, to all clients together. More than the host's line can take would slow the race.
    double mod_bytes_per_second = 500000;
    std::uint32_t seed = 1;                  // of the race's random numbers
};

struct HostStats {
    std::uint64_t inputs_missing = 0;  // steps for which a client's input hadn't come in time
    std::uint64_t attacks = 0;         // by players, as are the others
    std::uint64_t attacks_landed = 0;
    std::uint64_t attacks_traded = 0;   // begun before the attacker could know it had been hit
    std::uint64_t attacks_refused = 0;  // the player saw a swing that never happened
};

struct ConnectedPlayer {
    std::string name;
    RiderId rider;
    double round_trip = 0;   // seconds
    bool is_silent = false;  // the computer rides until the player is heard again
};

class Host {
public:
    // Null if it can't start; `why` then says so.
    static std::unique_ptr<Host> start(std::unique_ptr<Transport> transport, HostSettings settings, EndReason& why);
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    // Receives, runs the steps that are due, and sends. Call it more often than there are steps, or
    // use HostThread. `now` is in seconds.
    void update(double now);

    // Anything may be changed between updates, such as by the console; the players are told. Set
    // world().request to change or leave the race.
    World& world() { return m_world; }
    const World& world() const { return m_world; }
    // For the console, between updates: runScriptLine(host.scripts(), host.world(), line).
    RaceScripts& scripts() { return *m_scripts; }
    // Of all races since the start. A client's ClientRace::step() counts the same.
    std::uint32_t step() const { return m_step; }
    // Those of the last update().
    const std::vector<Hit>& hits() const { return m_hits; }

    std::vector<ConnectedPlayer> players() const;
    std::vector<TrafficCount> traffic() const;  // sent to each client
    const HostStats& stats() const { return m_stats; }
    Address address() const { return m_transport->address(); }

private:
    struct StepInput {
        std::uint32_t step = 0;
        std::vector<SeenInput> players;
    };
    struct Player {
        std::string name;
        TextId bike;
        RiderId rider;
        SeenInput input;  // for the step being run
        std::uint32_t input_step = 0;
        std::optional<SeenInput> late_attack;
        std::uint32_t late_step = 0;
        std::uint32_t last_hit_step = 0;  // when this rider was last hit
    };
    struct Client {
        explicit Client(Link new_link) : link(std::move(new_link)) {}
        Link link;
        std::uint64_t rejoin_key = 0;
        double last_heard = 0;
        bool is_ready = false;   // has the mods and takes part
        bool is_silent = false;  // nothing heard for a while: gets nothing, and the computer rides
        std::vector<Player> players;
        std::vector<StepInput> inputs = std::vector<StepInput>(STEP_HISTORY);
        std::uint32_t newest_input = 0;
        std::int16_t input_lead = 0;
        std::vector<float> urgency;  // by slot: grows until that rider is sent
        std::vector<bool> mods_requested;
        std::deque<std::uint32_t> mods_to_send;
        std::size_t mod_bytes_sent = 0;  // of the first of those
        std::uint64_t resent_bytes_charged = 0;
    };
    struct PastRider {
        std::uint32_t generation = 0;  // 0: nobody
        RiderMotion motion;
    };
    struct PastStep {
        std::uint32_t step = 0;
        std::vector<PastRider> riders;  // by slot
    };

    Host(std::unique_ptr<Transport> transport, HostSettings settings);

    // Connections
    std::uint64_t sessionFor(Address from, std::uint64_t salt) const;
    Client* findClient(Address from, std::uint64_t session);
    void receivePacket(Address from, std::span<const std::uint8_t> packet, double now);
    void receiveHello(Address from, ByteReader& reader, double now);
    void receiveMessage(Client& client, const Bytes& message);
    void receiveInput(Client& client, ByteReader& reader);
    void sendToAll(const ByteWriter& message);
    void sendModPieces(double now);
    void watchSilence(double now);
    void goSilent(Client& client);
    void dropClient(Client& client);

    // Players
    void readyClient(Client& client, ByteReader& reader);
    void placeRider(Player& player, RiderControl control);
    void removeRiders(Client& client);
    void sendYourRiders(Client& client);
    void sendWholeRace(Client& client);

    // The race
    void beginRace();
    void step(double now);
    void runRace();
    void takeInput(Client& client);
    void allowTrades(std::vector<RiderId>& attackers, std::span<const RiderInput> inputs);
    void judgeAttack(RiderId attacker, const RiderInput& input, const Player* player);
    Player* playerOf(RiderId rider);
    bool isAtSamePc(RiderId a, RiderId b) const;
    void tidyWorld();
    void rememberStep();
    std::optional<RiderMotion> pastMotion(RiderId id, float step) const;
    void sendSnapshot(Client& client, double now);

    std::unique_ptr<Transport> m_transport;
    HostSettings m_settings;
    std::vector<ModInfo> m_mods;             // the gameplay ones, in the order to load
    std::vector<std::string> m_packed_mods;  // the same ones
    std::unique_ptr<RaceScripts> m_scripts;
    World m_world;
    RaceTeller m_teller;
    std::vector<std::unique_ptr<Client>> m_clients;

    std::uint32_t m_step = 0;
    std::vector<PastStep> m_past = std::vector<PastStep>(STEP_HISTORY);
    std::vector<Hit> m_hits;
    std::uint32_t m_hit_count = 0;
    HostStats m_stats;

    std::uint64_t m_secret[2] = {};
    double m_next_step = -1;
    double m_last_update = -1;
    double m_mod_budget = 0;  // bytes that may be sent now
    std::size_t m_next_mod_client = 0;
};
