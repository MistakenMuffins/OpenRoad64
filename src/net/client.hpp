// The players of one program in a race, whether the host runs in the same program or across the
// world. Several players at one PC share one Client: they are on one connection.
#pragma once

#include <cmath>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

#include "net/client_race.hpp"
#include "net/end_reason.hpp"
#include "net/link.hpp"

struct ClientSettings {
    const WorldMap* map = nullptr;   // has to stay
    Content content;                 // before the mods add theirs; has to be the host's
    std::vector<RiderWish> players;  // those at this PC, 1 to MAX_PLAYERS_PER_CLIENT
    std::vector<Mod> mods;           // the player's own, from readMods()
    std::filesystem::path sent_mods_folder;  // where mods from hosts are kept
    MakeScripts make_scripts;
    std::uint64_t rejoin_key = 0;  // from an earlier Client, to get the same riders back
};

enum class ClientState : std::uint8_t { CONNECTING, ASKING_FOR_MODS, GETTING_MODS, PLAYING, ENDED };

struct ModProgress {
    std::uint64_t received = 0;  // bytes
    std::uint64_t total = 0;
};

class Client {
public:
    Client(std::unique_ptr<Transport> transport, Address host, ClientSettings settings);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    // Once a frame: receive(), then step() while nextStepTime() has come, then send(). `now` is in seconds.
    void receive(double now);
    // Of a clock that is steered gently, to be early enough at the host. Infinity while there are no steps to do.
    double nextStepTime() const { return m_state == ClientState::PLAYING ? m_race.nextStepTime() : INFINITY; }
    // `inputs` has one for each player at this PC. Adds what happened, each thing once.
    void step(double now, std::span<const RiderInput> inputs, std::vector<RideEvent>& events);
    void send(double now);
    // All of it, for whoever needs no more. A button that is pressed between two steps counts in the next one.
    void update(double now, std::span<const RiderInput> inputs);
    const std::vector<RideEvent>& events() const { return m_events; }  // of the last update()

    // For the next race.
    void setWishes(std::vector<RiderWish> wishes);
    // The riders disappear at once.
    void leave() { end(END_LEFT); }

    ClientState state() const { return m_state; }
    const EndReason& endReason() const { return m_end_reason; }

    // In ASKING_FOR_MODS: what the player would have to fetch, and the answer. No ends it.
    std::vector<ModInfo> missingMods() const;
    void answerMods(bool get_them);
    ModProgress modProgress() const;

    // In PLAYING. is_running is false while the host has no race on; then track and rules are those of the next one.
    const World& world() const { return m_race.world(); }
    std::vector<RiderId> localRiders() const { return m_race.localRiders(); }
    // Everybody who is there, by the host's numbers: Rider::player.
    struct Name {
        std::uint32_t player = 0;
        std::string name;
    };
    const std::vector<Name>& players() const { return m_names; }

    std::uint64_t rejoinKey() const { return m_rejoin_key; }
    const ClientRace& race() const { return m_race; }
    const Link* link() const { return m_link.get(); }
    Address address() const { return m_transport->address(); }

private:
    struct WantedMod {
        ModInfo info;
        std::optional<Mod> mod;  // once we have it
        std::string received;
    };

    void end(const char* key, std::string detail = {});
    void sendHello(double now);
    void receivePacket(Address from, std::span<const std::uint8_t> packet, double now);
    // False if it makes no sense.
    bool receiveMessage(const Bytes& message);
    bool receiveModEntry(ByteReader& reader);
    bool receiveModData(ByteReader& reader);
    bool receivePlayers(ByteReader& reader);
    void checkMods();
    void startPlaying();

    std::unique_ptr<Transport> m_transport;
    Address m_host;
    ClientSettings m_settings;
    ClientState m_state = ClientState::CONNECTING;
    EndReason m_end_reason;
    std::unique_ptr<Link> m_link;
    std::uint64_t m_salt = 0;
    std::uint64_t m_rejoin_key = 0;
    double m_last_hello = -1;
    double m_last_heard = -1;

    bool m_is_welcome = false;
    std::size_t m_mods_expected = 0;
    std::vector<WantedMod> m_mods;
    std::unique_ptr<RaceScripts> m_scripts;

    ClientRace m_race;
    std::vector<Name> m_names;
    std::vector<RideEvent> m_events;
    std::vector<RideButtons> m_pressed;  // since the last step, by player
    double m_last_input = -1;            // when it was sent
    int m_times_sent = 0;                // the input of the newest step
    std::uint32_t m_step_sent = 0;
    std::uint64_t m_disagreements = 0;   // of those that were told to the host
};
