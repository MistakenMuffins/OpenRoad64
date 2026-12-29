#include "session.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <stdexcept>

#include "../road_input.hpp"
#include "game/race/race.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/race_step.hpp"

void startTests(int count, char** arguments) {
    keepErrorsQuiet();
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (count == 3 && std::strcmp(arguments[1], "--seed") == 0) {
        g_seed = static_cast<std::uint32_t>(std::stoul(arguments[2]));
    }
}

void check(bool is_right, const std::string& what) {
    expect(is_right, what.c_str());
}

HostSettings raceSettings(int computer_riders, const TextId& track) {
    HostSettings settings;
    settings.map = &madeUpMap();
    settings.content = madeUpContent();
    settings.content.map = settings.map;
    settings.mods = {baseMod()};
    settings.make_scripts = makeTestScripts();
    settings.race.track = track;
    settings.seed = 1 + g_seed;
    settings.allows_mod_downloads = true;
    settings.race.rules.computer_riders.count = computer_riders;
    return settings;
}

ClientSettings clientSettings(const std::vector<std::string>& names, const HostSettings& host) {
    ClientSettings settings;
    settings.map = host.map;
    settings.content = host.content;
    for (const std::string& name : names) {
        settings.players.push_back({name, SPORT_BIKE});
    }
    settings.mods = {baseMod()};
    settings.make_scripts = makeTestScripts();
    return settings;
}

Session::Session(HostSettings settings, BadNetworkSettings network) : m_network(network), m_settings(settings) {
    auto transport = open(network, 11 + g_seed * 1000);
    m_host_network = transport.get();
    EndReason why;
    m_host = Host::start(std::move(transport), std::move(settings), why);
    if (!m_host) {
        throw std::runtime_error("the host didn't start: " + why.key + " " + why.detail);
    }
}

std::unique_ptr<BadNetwork> Session::open(BadNetworkSettings settings, std::uint32_t seed) {
    return std::make_unique<BadNetwork>(m_places.open(), settings, seed);
}

TestClient& Session::join(JoinSettings settings) {
    auto joined = std::make_unique<TestClient>();
    const auto seed = static_cast<std::uint32_t>(g_seed * 1000 + 100 + m_clients.size());
    auto network = open(settings.network, seed);
    joined->network = network.get();
    joined->random.seed = seed + 500;
    ClientSettings client = clientSettings(settings.names, m_settings);
    for (RiderWish& player : client.players) {
        player.bike = settings.bike;
    }
    client.mods = std::move(settings.mods);
    client.sent_mods_folder = settings.sent_mods_folder;
    client.make_scripts = settings.make_scripts;
    client.rejoin_key = settings.rejoin_key;
    client.map = settings.map != nullptr ? settings.map : client.map;
    client.content = settings.content ? std::move(*settings.content) : std::move(client.content);
    client.change_world = settings.change_world;
    joined->client = std::make_unique<Client>(std::move(network), address(), std::move(client));
    m_clients.push_back(std::move(joined));
    return *m_clients.back();
}

void Session::joinAll(const std::vector<std::string>& names) {
    for (const std::string& name : names) {
        JoinSettings settings;
        settings.names = {name};
        settings.network = m_network;
        join(std::move(settings));
    }
    idle(3);
}

void Session::run(double seconds, const Steering& steering) {
    for (const double end = m_now + seconds; m_now < end; m_now += FRAME_SECONDS) {
        const std::uint32_t step = m_host->step();
        if (!m_is_host_stalled) {
            m_host->update(m_now);
            m_events.insert(m_events.end(), m_host->events().begin(), m_host->events().end());
        }
        if (m_host->step() != step) {
            m_truth[m_host->step()] = checksumOf(partsOf(m_host->world()));
            m_truth.erase(m_truth.begin(), m_truth.lower_bound(m_host->step() - std::min(m_host->step(), 500u)));
        }
        for (auto& test_client : m_clients) {
            if (test_client->is_stalled) {
                continue;
            }
            Client& client = *test_client->client;
            std::vector<RiderInput> inputs;
            for (std::size_t i = 0; i < client.localRiders().size(); i++) {
                inputs.push_back(steering(*test_client, i));
            }
            client.update(m_now, inputs);
            test_client->events.insert(test_client->events.end(), client.events().begin(), client.events().end());
        }
    }
}

void Session::stallHost(double seconds, const Steering& steering) {
    m_is_host_stalled = true;
    run(seconds, steering);
    m_is_host_stalled = false;
}

void Session::idle(double seconds) {
    run(seconds, [](TestClient&, std::size_t) { return RiderInput{}; });
}

void Session::race(double seconds) {
    run(seconds, botInput);
}

void Session::checkAgreement(std::uint64_t most_disagreements) {
    idle(1);
    // On a bad network a message may get lost three times in a row.
    const auto isBehind = [&](const auto& test_client) { return m_host->step() - test_client->client->race().confirmedStep() > 10; };
    for (int i = 0; i < 4 && std::ranges::any_of(m_clients, isBehind); i++) {
        idle(0.25);
    }
    const auto hasTruth = [&](const ClientRace& race) {
        const auto truth = m_truth.find(race.confirmedStep());
        return truth != m_truth.end() && truth->second == checksumOf(partsOf(race.confirmedWorld()));
    };
    // The test's scripts change things after the step, which the clients hear of before the next one. Whoever is just between the two
    // is looked at again a moment later. A real difference is still there then.
    const auto differs = [&](const auto& test_client) { return !hasTruth(test_client->client->race()); };
    for (int i = 0; i < 3 && std::ranges::any_of(m_clients, differs); i++) {
        idle(0.1);
    }
    bool is_playing = true, is_same = true, is_near = true, same_values = true;
    std::uint64_t disagreements = 0;
    std::uint32_t most_behind = 0;
    for (const auto& test_client : m_clients) {
        const Client& client = *test_client->client;
        const ClientRace& race = client.race();
        is_playing = is_playing && client.state() == ClientState::PLAYING;
        is_same = is_same && hasTruth(race);
        same_values = same_values && race.confirmedWorld().shared_values == m_host->world().shared_values;
        disagreements += race.stats().disagreements;
        most_behind = std::max(most_behind, m_host->step() - race.confirmedStep());
        is_near = is_near && race.step() >= m_host->step() && client.world().riders.size() == m_host->world().riders.size();
    }
    check(is_playing, std::format("all {} clients are there", m_clients.size()));
    check(is_same && same_values, std::format("they have the host's race with its {} riders, bit for bit, at most {} steps behind", m_host->world().riders.size(), most_behind));
    check(is_near, "and show it at least as far as the host is");
    check(disagreements <= most_disagreements, std::format("their steps gave the same as the host's: {} exceptions", disagreements));
}

// Rides close to the first player, so that there is a lot of contact, and does something odd now and then.
RiderInput botInput(TestClient& test_client, std::size_t player) {
    const Client& client = *test_client.client;
    const RiderId own_id = client.localRiders()[player];
    const Rider* const own = client.world().riders.find(own_id);
    if (own == nullptr || !client.world().is_running || !own->is_active) {
        return {};
    }
    RiderInput input = roadInput(client.world(), *own, own_id.index % 2 == 0 ? 0.6f : -0.6f);
    for (const auto [id, rider] : client.world().riders) {
        if (rider.control == RiderControl::PLAYER) {
            // Whoever is ahead of the first one waits a little for him.
            const float ahead = trackPosOf(client.world(), *own).dist - trackPosOf(client.world(), rider).dist;
            input.throttle = !(id == own_id) && ahead > 8 ? std::uint8_t{100} : input.throttle;
            break;
        }
    }
    if (RR_rand01(test_client.random) < 0.002f) {
        input.steer = static_cast<std::int8_t>(RR_randI(test_client.random, 255) - 127);
        input.buttons = RideButtons::fromBits(static_cast<std::uint8_t>(RR_randI(test_client.random, 256)));
    }
    return input;
}
