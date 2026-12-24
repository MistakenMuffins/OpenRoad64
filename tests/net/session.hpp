// A host and its clients, moved along together in simulated time. No sockets: real packets take real
// time, which on a busy PC is long compared with ours. So the same seed always gives the same race.
#pragma once

#include "../debug/quiet.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../check_test.hpp"
#include "bad_network.hpp"
#include "net/client.hpp"
#include "net/host.hpp"
#include "test_scripts.hpp"

constexpr double FRAME_SECONDS = 1.0 / 144;  // deliberately not the race's 60
constexpr RiderInput BRAKE = {0, -127, false, {}};

inline std::uint32_t g_seed = 0;  // another number gives another race on another bad network

// For a main(): no error boxes, and "--seed N" if it is given.
void startTests(int count, char** arguments);
void check(bool is_right, const std::string& what);

inline const BadNetworkSettings GOOD_NETWORK = {};
inline const BadNetworkSettings FAR_NETWORK = {100, 20, 0.05f, 0.02f, 0.02f};
inline const BadNetworkSettings WORSE_NETWORK = {200, 60, 0.15f, 0.05f, 0.05f};

struct TestClient {
    std::unique_ptr<Client> client;
    BadNetwork* network = nullptr;
    Random random;
    std::vector<Hit> hits;
    std::size_t first_hit = 0;  // hits before this client took part aren't sent to it
    bool is_stalled = false;    // its window is being dragged
};

struct JoinSettings {
    std::vector<std::string> names = {"Ann"};
    std::vector<Mod> mods = {baseMod()};
    std::string sent_mods_folder = "net_test_mods/none";
    std::uint64_t rejoin_key = 0;
    BadNetworkSettings network = GOOD_NETWORK;
    MakeScripts make_scripts = makeTestScripts();
};

HostSettings raceSettings(int computer_riders = 4, const std::string& track = "base:long");

class Session {
public:
    Session(HostSettings settings, BadNetworkSettings network);

    // Clients in the race, one for each name.
    void joinAll(const std::vector<std::string>& names);
    TestClient& join(JoinSettings settings);

    using Steering = std::function<RiderInput(TestClient&, std::size_t player)>;
    void run(double seconds, const Steering& steering);
    void idle(double seconds);
    // Everyone rides, crowds together and hits.
    void race(double seconds);
    // Everyone comes to a stop and the last corrections arrive.
    void stop();
    // After stop(): does every client have the race that the host has?
    void checkAgreement();

    // Another place on the same network.
    std::unique_ptr<BadNetwork> open(BadNetworkSettings settings, std::uint32_t seed);

    Host& host() { return *m_host; }
    BadNetwork& hostNetwork() { return *m_host_network; }
    std::vector<std::unique_ptr<TestClient>>& clients() { return m_clients; }
    Client& client(std::size_t i) { return *m_clients[i]->client; }
    const std::vector<Hit>& hits() const { return m_hits; }
    Address address() const { return m_host->address(); }
    double now() const { return m_now; }

    // How far others on the players' screens were from where the host had them at the same step.
    double meanShownError() const { return m_shown_errors == 0 ? 0 : m_shown_error_sum / static_cast<double>(m_shown_errors); }
    // How far from smooth nearby bikes moved on the first screen, in metres a frame: 99 of 100 less.
    float roughness();

private:
    struct Shown {
        RiderId id;
        Vec3f position;
    };
    void compareShown();
    void watchScreen();

    MemoryNetwork m_places;
    BadNetworkSettings m_network;
    BadNetwork* m_host_network = nullptr;
    std::unique_ptr<Host> m_host;
    std::vector<std::unique_ptr<TestClient>> m_clients;
    std::vector<Hit> m_hits;
    std::multimap<std::uint32_t, Shown> m_shown;  // by the step that they were shown for
    std::uint32_t m_compared_step = 0;
    double m_shown_error_sum = 0;
    std::uint64_t m_shown_errors = 0;
    std::vector<ShownRider> m_last_screen;
    std::vector<float> m_jumps;
    double m_now = 0;
};

RiderInput botInput(TestClient& test_client, std::size_t player);
