#include "session.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "game/stand_in_ride.hpp"

namespace {

constexpr float POSITION_TOLERANCE = 0.01f;  // metres; snapshots round to 0.004

float distance(const Vec3f& a, const Vec3f& b) {
    return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
}

}  // namespace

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

HostSettings raceSettings(int computer_riders, const std::string& track) {
    HostSettings settings;
    settings.mods = {baseMod()};
    settings.make_scripts = makeTestScripts();
    settings.track = textId(track);
    settings.seed = 1 + g_seed;
    for (int i = 0; i < computer_riders; i++) {
        settings.computer_riders.push_back({"Computer " + std::to_string(i + 1), textId("base:starter")});
    }
    return settings;
}

Session::Session(HostSettings settings, BadNetworkSettings network) : m_network(network) {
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
    ClientSettings client;
    for (const std::string& name : settings.names) {
        client.players.push_back({name, textId("base:racer")});
    }
    client.mods = std::move(settings.mods);
    client.sent_mods_folder = settings.sent_mods_folder;
    client.make_scripts = settings.make_scripts;
    client.rejoin_key = settings.rejoin_key;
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
        m_host->update(m_now);
        m_hits.insert(m_hits.end(), m_host->hits().begin(), m_host->hits().end());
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
            test_client->hits.insert(test_client->hits.end(), client.hits().begin(), client.hits().end());
            if (!client.localRiders()[0]) {
                test_client->first_hit = m_hits.size();
            }
        }
        compareShown();
        watchScreen();
    }
}

void Session::idle(double seconds) {
    run(seconds, [](TestClient&, std::size_t) { return RiderInput{}; });
}

void Session::race(double seconds) {
    run(seconds, botInput);
}

void Session::stop() {
    for (auto [id, rider] : m_host->world().riders) {
        rider.control = RiderControl::PLAYER;  // nobody steers the computer riders any more, so they roll out
    }
    run(12, [](TestClient&, std::size_t) { return BRAKE; });
}

void Session::compareShown() {
    const std::uint32_t step = m_host->step();
    if (step == m_compared_step) {
        return;
    }
    m_compared_step = step;
    for (auto shown = m_shown.begin(); shown != m_shown.end() && shown->first <= step; shown = m_shown.erase(shown)) {
        const Rider* rider = m_host->world().riders.find(shown->second.id);
        if (shown->first == step && rider != nullptr) {
            m_shown_error_sum += distance(rider->motion.position, shown->second.position);
            m_shown_errors++;
        }
    }
    if (step % 20 == 0) {
        for (const auto& test_client : m_clients) {
            const ClientRace& race = test_client->client->race();
            for (const ShownRider& other : race.judgedRiders()) {
                m_shown.insert({race.step(), {other.id, other.motion.position}});
            }
        }
    }
}

void Session::watchScreen() {
    if (m_clients.empty()) {
        return;
    }
    const auto screen = client(0).shownRiders();
    const auto own = std::find_if(screen.begin(), screen.end(), [](const ShownRider& r) { return r.local_player == 0; });
    for (const ShownRider& now : screen) {
        for (const ShownRider& before : m_last_screen) {
            if (own != screen.end() && now.id == before.id && now.local_player < 0 &&
                distance(now.motion.position, own->motion.position) < 30) {
                const float expected = now.motion.speed * static_cast<float>(FRAME_SECONDS);
                m_jumps.push_back(std::abs(now.motion.position.y - before.motion.position.y - expected));
            }
        }
    }
    m_last_screen = screen;
}

float Session::roughness() {
    std::sort(m_jumps.begin(), m_jumps.end());
    return m_jumps.empty() ? 0 : m_jumps[m_jumps.size() * 99 / 100];
}

void Session::checkAgreement() {
    const World& truth = m_host->world();
    bool is_playing = true, same_race = true, same_riders = true, same_places = true, same_status = true;
    bool same_values = true, same_hits = true;
    float worst = 0;
    std::size_t compared_hits = 0;
    for (const auto& test_client : m_clients) {
        const Client& client = *test_client->client;
        const World& seen = client.world();
        is_playing &= client.state() == ClientState::PLAYING;
        same_race &= seen.is_running == truth.is_running && seen.track == truth.track;
        same_riders &= seen.riders.size() == truth.riders.size();
        same_values &= seen.sky == truth.sky && seen.shared_values == truth.shared_values;
        for (auto [id, real] : truth.riders) {
            const Rider* rider = seen.riders.find(id);
            if (rider == nullptr) {
                same_riders = false;
                continue;
            }
            same_riders &= rider->name == real.name && rider->bike == real.bike && rider->control == real.control;
            same_places &= rider->place == real.place && rider->finish_step == real.finish_step;
            same_status &= rider->health == real.health && rider->score == real.score;
            worst = std::max(worst, distance(rider->motion.position, real.motion.position));
        }
        // From some hit on, all of them, and that one not later than the client came in.
        const auto& hits = test_client->hits;
        const std::size_t first = hits.empty() ? m_hits.size() : hits.front().number - 1;
        same_hits &= hits.empty() ? test_client->first_hit == m_hits.size()
                                  : first <= test_client->first_hit &&
                                        std::equal(hits.begin(), hits.end(),
                                                   m_hits.begin() + static_cast<std::ptrdiff_t>(first), m_hits.end());
        compared_hits += hits.size();
    }
    check(is_playing && same_race && same_riders,
          std::format("all {} clients are in the same race with the same {} riders", m_clients.size(), truth.riders.size()));
    check(worst <= POSITION_TOLERANCE, std::format("positions agree after stopping: worst {:.4f} m", worst));
    check(same_places, "places and finish agree");
    check(same_status, "health and scores agree");
    check(same_values, "sky and shared values agree");
    check(same_hits, std::format("every hit agrees: {} on the host, {} compared", m_hits.size(), compared_hits));
}

// Rides beside the first player and hits what it can reach.
RiderInput botInput(TestClient& test_client, std::size_t player) {
    const Client& client = *test_client.client;
    const RiderId own_id = client.localRiders()[player];
    RiderInput input;
    const Rider* own = client.world().riders.find(own_id);
    if (own == nullptr) {
        return input;
    }
    const auto steerTo = [&](float x) {
        return static_cast<std::int8_t>(std::clamp((x - own->motion.position.x) * 70, -127.0f, 127.0f));
    };
    std::uint32_t leader = own_id.index;
    for (auto [id, rider] : client.world().riders) {
        if (rider.control == RiderControl::PLAYER) {
            leader = std::min(leader, id.index);
        }
    }
    const bool is_leader = leader == own_id.index;
    input.drive = is_leader ? 90 : 127;
    input.steer = steerTo(0);

    std::vector<ShownRider> others = client.race().judgedRiders();
    for (const RiderId id : client.localRiders()) {
        const Rider* rider = client.world().riders.find(id);
        if (rider != nullptr && !(id == own_id)) {
            others.push_back({id, rider->motion});
        }
    }
    for (const ShownRider& other : others) {
        if (!is_leader && other.id.index == leader) {
            const float side = own_id.index % 2 == 1 ? 1.4f : -1.4f;
            input.steer = steerTo(other.motion.position.x + side);
            const float behind = other.motion.position.y - own->motion.position.y;
            const float wanted_speed = other.motion.speed + behind * 1.5f;
            input.drive = static_cast<std::int8_t>(std::clamp((wanted_speed - own->motion.speed) * 40 + 90, -60.0f, 127.0f));
        }
        if (own->motion.attack_wait == 0 && canReach(own->motion, other.motion, -0.2f) &&
            RR_rand01(test_client.random) < 0.004f) {
            input.attack = true;
        }
    }
    return input;
}
