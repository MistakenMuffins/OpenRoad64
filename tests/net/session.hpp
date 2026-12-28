// A host and its clients, moved along together in simulated time. No sockets: real packets take real
// time, which on a busy PC is long compared with ours. So the same seed always gives the same race.
#pragma once

#include "../debug/quiet.hpp"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "../check_test.hpp"
#include "../game/made_up_world.hpp"
#include "bad_network.hpp"
#include "net/client.hpp"
#include "net/host.hpp"
#include "test_scripts.hpp"

constexpr double FRAME_SECONDS = 1.0 / 144;  // deliberately not a multiple of the race's

inline std::uint32_t g_seed = 0;  // another number gives another race on another bad network

// For a main(): no error boxes, and "--seed N" if it is given.
void startTests(int count, char** arguments);
void check(bool is_right, const std::string& what);

inline const BadNetworkSettings GOOD_NETWORK = {};
inline const BadNetworkSettings FAR_NETWORK = {50, 10, 0.05f, 0.02f, 0.02f};
inline const BadNetworkSettings WORSE_NETWORK = {100, 30, 0.10f, 0.05f, 0.05f};

struct TestClient {
    std::unique_ptr<Client> client;
    BadNetwork* network = nullptr;
    Random random;
    std::vector<RideEvent> events;
    bool is_stalled = false;  // its window is being dragged

    const Rider* rider(std::size_t player = 0) const { return client->world().riders.find(client->localRiders()[player]); }
};

struct JoinSettings {
    std::vector<std::string> names = {"Ann"};
    TextId bike = SPORT_BIKE;
    std::vector<Mod> mods = {baseMod()};
    std::string sent_mods_folder = "net_test_mods/none";
    std::uint64_t rejoin_key = 0;
    BadNetworkSettings network = GOOD_NETWORK;
    MakeScripts make_scripts = makeTestScripts();
    const WorldMap* map = nullptr;  // null: the host's
    std::optional<Content> content;
    std::function<void(std::span<const Mod>, Content&)> change_world;
};

// On the made-up road, unless map and content are set to others.
HostSettings raceSettings(int computer_riders = 4, const TextId& track = LONG_TRACK);
ClientSettings clientSettings(const std::vector<std::string>& names, const HostSettings& host);

class Session {
public:
    Session(HostSettings settings, BadNetworkSettings network);

    // Clients in the race, one for each name.
    void joinAll(const std::vector<std::string>& names);
    TestClient& join(JoinSettings settings);

    using Steering = std::function<RiderInput(TestClient&, std::size_t player)>;
    void run(double seconds, const Steering& steering);
    void idle(double seconds);
    // Everyone rides, crowds together and now and then does something silly.
    void race(double seconds);
    // Do the clients have the race that the host has, to the last bit? Waits a moment for the last news.
    void checkAgreement(std::uint64_t most_disagreements = 0);

    // Another place on the same network.
    std::unique_ptr<BadNetwork> open(BadNetworkSettings settings, std::uint32_t seed);

    // The host's program gets no time meanwhile, as on a busy PC.
    void stallHost(double seconds, const Steering& steering);

    Host& host() { return *m_host; }
    BadNetwork& hostNetwork() { return *m_host_network; }
    std::vector<std::unique_ptr<TestClient>>& clients() { return m_clients; }
    Client& client(std::size_t i) { return *m_clients[i]->client; }
    const std::vector<RideEvent>& events() const { return m_events; }  // the host's
    Address address() const { return m_host->address(); }
    double now() const { return m_now; }

private:
    MemoryNetwork m_places;
    BadNetworkSettings m_network;
    HostSettings m_settings;
    BadNetwork* m_host_network = nullptr;
    std::unique_ptr<Host> m_host;
    std::vector<std::unique_ptr<TestClient>> m_clients;
    std::vector<RideEvent> m_events;
    std::map<std::uint32_t, std::uint32_t> m_truth;  // the host's World after each of the last steps
    double m_now = 0;
    bool m_is_host_stalled = false;
};

RiderInput botInput(TestClient& test_client, std::size_t player);
