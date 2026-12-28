#include "net_race.hpp"

#include <algorithm>
#include <cmath>

#include "core/lang.hpp"

NetRace::NetRace(OnlineGame& game) : m_game(game), m_riders(game.client().localRiders()), m_now_ns(SDL_GetTicksNS()) {
    game.client().setWatcher(&m_recorder);
}

NetRace::~NetRace() { m_game.client().setWatcher(nullptr); }

std::optional<Replay> NetRace::takeReplay() {
    Replay replay = m_recorder.take();
    if (replay.steps.empty()) {
        return std::nullopt;
    }
    replay.own_riders = m_riders;
    replay.mods = m_game.client().mods();
    replay.content = checksumOf(world().content);
    return replay;
}

Uint64 NetRace::nextStep(Uint64 planned_ns, Uint64 now_ns) {
    Client& client = m_game.client();
    m_now_ns = now_ns;
    const double now = static_cast<double>(now_ns) / 1e9;
    client.receive(now);
    client.send(now);  // the second copy of the last input, mostly nothing
    m_riders = client.localRiders();
    const double due = client.nextStepTime();
    if (!std::isfinite(due)) {
        return std::max(planned_ns, now_ns + 1);
    }
    return std::max(static_cast<Uint64>(std::max(due, 0.0) * 1e9), m_waits_until_ns);
}

void NetRace::step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) {
    Client& client = m_game.client();
    const double now = static_cast<double>(m_now_ns) / 1e9;
    const std::uint32_t before = client.race().step();
    client.step(now, inputs, events);
    client.send(now);
    if (client.race().step() == before) {
        m_waits_until_ns = m_now_ns + static_cast<Uint64>(static_cast<double>(world().realStepSeconds()) * 1e9);
    } else {
        m_waits_until_ns = 0;
    }
}

std::string NetRace::notice() const { return m_waits_until_ns != 0 ? langText("online.silent_host") : std::string(); }
