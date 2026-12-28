// The host: the only place where the race is decided. Everyone connects to it in the same way, also the players at the
// host's own PC.
//
// It sends no places and speeds. The race goes the same way on every PC as long as everybody does the same in the same
// step, so in each step the clients are told what everybody did (up to 5 bytes for a rider, and only what has changed),
// and what scripts, the console or people who come and go have changed in the World. See docs/online.md.
#pragma once

#include <deque>
#include <memory>
#include <optional>
#include <vector>

#include "game/physics/ride.hpp"
#include "net/end_reason.hpp"
#include "net/link.hpp"
#include "net/lobby.hpp"
#include "net/messages.hpp"
#include "net/script_steps.hpp"

struct HostSettings {
    const WorldMap* map = nullptr;  // has to stay
    Content content;                // before the mods add theirs
    std::vector<Mod> mods;  // those chosen for this race; players only need the gameplay ones
    MakeScripts make_scripts;
    RaceSetup race;         // without a track: no race yet
    std::size_t max_players = 256;
    // From where the players at the host's own PC connect. Nobody can remove them. Those in this program always count as such.
    Address own_client;
    // For sending mods, to all clients together. More than the host's line can take would slow the race.
    double mod_bytes_per_second = 500000;
    bool allows_mod_downloads = false;       // false: only who has all of the mods already gets in
    std::uint32_t seed = 1;                  // of the race's random numbers
    bool late_players_ride = true;           // false: whoever comes during a race watches it, and rides in the next one
};

struct HostStats {
    std::uint64_t inputs_missing = 0;  // steps for which a client's input hadn't come in time
    std::uint64_t whole_worlds = 0;    // sent
};

struct ConnectedPlayer {
    std::string name;
    RiderId rider;
    double round_trip = 0;   // seconds
    bool is_silent = false;  // the computer rides until the player is heard again
    bool is_in_game = false;  // has all mods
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

    // A new race with everybody who is here. False, and no change, if there is no such track.
    bool startRace(const RaceSetup& setup);
    // Without a race, what the next one would be: for the players who wait.
    void showNextRace(const RaceSetup& setup);
    // The race is decided, and everybody picks his bike. It begins by itself once all who are here are ready. False, and no
    // change, if there is no such track.
    bool letPick(const RaceSetup& setup);
    void stopPicking();  // back to choosing the race

    // Takes this player out, with all others at his PC, and lets nobody in from that address any more, except those who are
    // here already. Only this program can do it: there is no message for it.
    void removePlayer(std::uint32_t number);

    // Anything may be changed between updates, such as by the console; the players are told. Set
    // world().request to change or leave the race.
    World& world() { return m_world; }
    const World& world() const { return m_world; }
    // For the console, between updates: runScriptLine(host.scripts(), host.world(), line).
    RaceScripts& scripts() { return *m_scripts; }
    // Of all races since the start. A client's ClientRace::step() counts the same.
    std::uint32_t step() const { return m_step; }
    // Those of the last update().
    const std::vector<RideEvent>& events() const { return m_events; }

    std::vector<ConnectedPlayer> players() const;
    std::vector<TrafficCount> traffic() const;  // sent to each client
    const HostStats& stats() const { return m_stats; }
    Address address() const { return m_transport->address(); }

private:
    struct StepInput {
        std::uint32_t step = 0;
        std::vector<RiderInput> players;
    };
    struct Player {
        std::uint32_t number = 0;  // Rider::player
        RiderWish wish;
        RiderId rider;
        RiderInput input;             // of the last step
        RideButtons late_buttons;  // pressed in a step whose input came too late
        ModButtons late_mod_buttons;
        bool is_ready = false;     // for the next race
    };
    struct SentStep {
        std::uint32_t step = 0;
        double at = 0;
        int times = 0;
    };
    struct Client {
        explicit Client(Link new_link) : link(std::move(new_link)) {}
        Link link;
        std::uint64_t rejoin_key = 0;
        double last_heard = 0;
        bool is_in_game = false;   // has the mods and takes part
        bool is_silent = false;    // nothing heard for a while: gets nothing, and the computer rides
        bool needs_whole = false;  // the World has to be sent before the next step
        std::vector<Player> players;
        std::vector<StepInput> inputs = std::vector<StepInput>(INPUT_HISTORY);
        std::uint32_t newest_input = 0;
        float input_lead = 0;
        std::uint32_t confirmed = 0;  // it has heard of all steps up to this one
        std::vector<SentStep> sent = std::vector<SentStep>(INPUT_HISTORY);
        std::vector<bool> mods_requested;
        std::deque<std::uint32_t> mods_to_send;
        std::size_t mod_bytes_sent = 0;  // of the first of those
        std::uint64_t resent_bytes_charged = 0;
        ChatLimit chat_limit{HOST_LINES_AT_ONCE};
        std::uint32_t chat_told = 0;  // the last line that it was sent
    };

    struct Removed {  // by removePlayer()
        Address address;
        std::uint64_t session = 0;
    };

    Host(std::unique_ptr<Transport> transport, HostSettings settings);

    // Connections
    std::uint64_t sessionFor(Address from, std::uint64_t salt) const;
    Client* findClient(Address from, std::uint64_t session);
    void receivePacket(Address from, std::span<const std::uint8_t> packet, double now);
    void receiveHello(Address from, ByteReader& reader, double now);
    void refuse(Address from, std::uint64_t salt, RefusedReason reason);
    void answerSearch(Address from, ByteReader& reader);
    void takeOver(Client& client, std::size_t player_count, std::vector<std::unique_ptr<Client>>::iterator old);
    void sendWelcome(Client& client);
    void receiveMessage(Client& client, const Bytes& message);
    void receiveInput(Client& client, ByteReader& reader);
    bool isOwn(Address address) const { return address.ip == 0 || address == m_settings.own_client; }
    bool isRemoved(Address address) const;
    void sendToAll(const ByteWriter& message);
    void sendModPieces(double now);
    void watchSilence(double now);
    void goSilent(Client& client);
    void dropClient(Client& client);

    // Players
    void admitClient(Client& client, ByteReader& reader);
    bool isNameTaken(const Player& player) const;
    void takeWishes(Client& client, ByteReader& reader);
    void placeRider(Player& player, RiderControl control);
    void removeRiders(Client& client);
    void returnRiders(Client& client);

    // The lobby
    void takeReady(Client& client, ByteReader& reader);
    void takeChat(Client& client, ByteReader& reader);
    void tellLobby(double now);
    void clearReady();
    void startIfAllAreReady();
    void tellPlayers();
    void tellPings();
    void tellChat(Client& client);

    // The race
    void beginRace();
    void step(double now);
    void forgetInputs();
    void takeInput(Client& client);
    void collectInputs();
    std::uint32_t tellChanges();
    void sendWhole(Client& client);
    void sendSteps(Client& client, double now);
    double stepSeconds() const { return m_world.realStepSeconds(); }

    std::unique_ptr<Transport> m_transport;
    HostSettings m_settings;
    std::vector<ModInfo> m_mods;             // the gameplay ones, in the order to load
    std::vector<std::string> m_mod_names;    // the same ones
    std::vector<std::string> m_packed_mods;  // the same ones
    std::vector<ByteWriter> m_mod_options;   // how they are set, see writeOptions()
    std::unique_ptr<RaceScripts> m_scripts;
    World m_world;
    std::vector<std::unique_ptr<Client>> m_clients;

    std::uint32_t m_step = 0;
    double m_step_seconds = 0;         // stepSeconds() in the last step
    std::uint32_t m_rate_step = 0;     // the first one with that
    WorldParts m_told;                 // the World as the clients know it after the last step
    std::vector<RiderInput> m_inputs;  // of that step, by slot
    std::vector<Bytes> m_packed_steps = std::vector<Bytes>(INPUT_HISTORY);  // the last ones, by step
    std::vector<RideEvent> m_events;
    ScriptSteps m_script_steps;
    std::uint32_t m_next_player = 1;

    std::deque<ChatLine> m_chat;
    std::uint32_t m_next_line = 1;
    std::vector<Removed> m_removed;
    bool m_is_picking = false;
    bool m_is_list_stale = false;    // something in the list of players has changed since it was sent
    double m_players_told_at = -1;
    double m_pings_told_at = -1;
    HostStats m_stats;

    std::uint64_t m_secret[2] = {};
    std::uint64_t m_game_number = 0;  // for GameSearch, which may reach this game in several ways
    double m_next_step = -1;
    double m_last_update = -1;
    double m_now = 0;  // of this update
    double m_mod_budget = 0;  // bytes that may be sent now
    std::size_t m_next_mod_client = 0;
};
