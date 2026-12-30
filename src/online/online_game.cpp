#include "online_game.hpp"

#include <algorithm>
#include <format>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "game/race/race_content.hpp"
#include "mods/mod.hpp"
#include "mods/race_scripts.hpp"

namespace {

constexpr Uint64 RESULTS_NS = 15 * SDL_NS_PER_SECOND;  // so long the others have for the results after the host has left them

double secondsOf(Uint64 ns) { return static_cast<double>(ns) / 1e9; }

// All that are there. With `settings` those that are on, in their order.
std::vector<Mod> ownMods(const std::filesystem::path& folder, const ModSettings* settings) {
    std::error_code error;
    if (!std::filesystem::is_directory(folder / "mods", error)) {
        return {};
    }
    std::vector<std::string> problems;
    std::vector<Mod> mods = readMods(folder / "mods", problems);
    if (settings != nullptr) {
        mods = chooseMods(std::move(mods), *settings, problems);
    }
    for (const std::string& problem : problems) {
        LOG_WARNING("mods", "{}", problem);
    }
    return mods;
}

RaceSetup setupOf(const RaceChoices& choices, const OriginalBugs& bugs) {
    RaceSetup setup = {choices.track, rulesOf(choices), bugs.only(BugScope::IN_RACE)};
    setup.rules.goes_on_without_players = false;  // nobody but the host could end it then, and all would wait for the next race
    return setup;
}

bool isSame(const RaceSetup& a, const RaceSetup& b) {
    return a.track == b.track && a.bugs == b.bugs && a.rules.mode == b.rules.mode && a.rules.level == b.rules.level && a.rules.steps_per_second == b.rules.steps_per_second &&
           a.rules.has_n64_jumps == b.rules.has_n64_jumps && a.rules.wheelie_steps == b.rules.wheelie_steps && a.rules.handling == b.rules.handling &&
           a.rules.everybodys_power == b.rules.everybodys_power && a.rules.computer_riders == b.rules.computer_riders && a.rules.vehicles_per_km == b.rules.vehicles_per_km &&
           a.rules.people_per_km == b.rules.people_per_km && a.rules.police == b.rules.police && a.rules.sun_height == b.rules.sun_height &&
           a.rules.day_minutes == b.rules.day_minutes && a.rules.weather == b.rules.weather && a.rules.weather_minutes == b.rules.weather_minutes;
}

}  // namespace

std::unique_ptr<OnlineGame> OnlineGame::host(GameData data, const RaceChoices& choices, const OriginalBugs& bugs, const HostPlace& place, std::string& problem) {
    const auto port = static_cast<std::uint16_t>(place.port);
    auto transport = openUdp(port, place.is_open_to_network);
    auto own_transport = openUdp(0, false);
    if (!transport || !own_transport) {
        problem = langText("online.port_taken", {{"port", std::to_string(place.port)}});
        return nullptr;
    }
    std::unique_ptr<OnlineGame> game(new OnlineGame(std::move(data)));
    game->m_mods = ownMods(game->m_data.folder, &game->m_data.mod_settings);
    game->useWorldsOf(game->m_mods);
    HostSettings settings;
    settings.map = &game->m_data.map;
    settings.content = game->m_data.content;
    settings.mods = game->m_mods;
    settings.make_scripts = makeLuaScripts;
    settings.own_client = own_transport->address();
    settings.late_players_ride = false;
    settings.allows_mod_downloads = place.allows_mod_downloads;
    settings.seed = static_cast<std::uint32_t>(SDL_GetPerformanceCounter());
    game->m_host = std::make_unique<HostThread>(std::move(transport), std::move(settings));
    game->connect(std::move(own_transport), *parseAddress("127.0.0.1", port), choices);
    game->showNextRace(choices, bugs);
    std::string addresses;
    for (const Address& address : place.is_open_to_network ? ownAddresses() : std::vector{*parseAddress("127.0.0.1", port)}) {
        addresses += (addresses.empty() ? "" : ", ") + addressText({address.ip, port});
    }
    game->m_address = addresses;
    LOG_INFO("online", "hosts on port {}, {}", port, place.is_open_to_network ? "open to the network" : "for this PC only");
    return game;
}

std::unique_ptr<OnlineGame> OnlineGame::join(GameData data, const RaceChoices& choices, const std::string& address, std::string& problem) {
    const std::optional<Address> host = parseAddress(address, DEFAULT_PORT);
    if (!host) {
        problem = langText("online.bad_address");
        return nullptr;
    }
    constexpr std::uint32_t THIS_PC = 127;
    auto transport = openUdp(0, host->ip >> 24 != THIS_PC);
    if (!transport) {
        problem = langText("online.no_network");
        return nullptr;
    }
    std::unique_ptr<OnlineGame> game(new OnlineGame(std::move(data)));
    game->m_mods = ownMods(game->m_data.folder, nullptr);  // also those that he has switched off: the host decides
    game->m_address = address;
    game->connect(std::move(transport), *host, choices);
    LOG_INFO("online", "joins");  // the address is nobody's business who reads the log
    return game;
}

void OnlineGame::connect(std::unique_ptr<Transport> transport, Address host, const RaceChoices& choices) {
    m_wishes = wishesOf(choices);
    ClientSettings settings;
    settings.map = &m_data.map;
    settings.content = m_data.content;
    settings.players = m_wishes;
    settings.mods = m_mods;
    settings.sent_mods_folder = m_data.folder / "mods_from_hosts";
    settings.make_scripts = makeLuaScripts;
    settings.change_world = [this](std::span<const Mod> mods, Content& content) {
        useWorldsOf(mods);
        content.tracks = m_data.content.tracks;
        content.things = m_data.content.things;
        content.model_lights = m_data.content.model_lights;
        content.road_map = m_data.content.road_map;
        content.added_world = m_data.content.added_world;
        content.map = m_data.content.map;
    };
    m_client = std::make_unique<Client>(std::move(transport), host, std::move(settings));
}

// The host's thread reads the same map. Its own player has the same mods, so nothing is changed for him.
void OnlineGame::useWorldsOf(std::span<const Mod> mods) {
    const std::vector<ModWorld> worlds = worldsOf(mods);
    if (checksumOf(worlds) != m_worlds.checksum) {
        removeWorlds(m_data.map, m_data.tracks, m_worlds);
        m_worlds = addWorlds(m_data.map, m_data.tracks, worlds);
        takeWorld(m_data.content, m_data.map, m_data.tracks);
        if (m_data.lights_of) {
            ObjectLights lights = m_data.lights_of(worlds);
            if (m_game_lights) {
                lights.insert(m_game_lights->begin(), m_game_lights->end());
            }
            m_data.content.model_lights = std::make_shared<const ObjectLights>(std::move(lights));
        }
    }
}

std::vector<RiderWish> OnlineGame::wishesOf(const RaceChoices& choices) const {
    std::vector<RiderWish> wishes;
    for (int i = 0; i < choices.player_count; i++) {
        const PlayerChoice& choice = choices.players[static_cast<std::size_t>(i)];
        const std::string name = choice.name.empty() ? langText("online.nameless") : choice.name  /* the host adds numbers */;
        wishes.push_back({name, choice.bike, figureOf(choice, m_data.content), choice.weapon});
    }
    return wishes;
}

void OnlineGame::update(Uint64 now_ns) {
    m_now_ns = now_ns;
    m_client->update(secondsOf(now_ns), std::vector<RiderInput>(m_wishes.size()));
    if (m_ends_at_ns && now_ns >= *m_ends_at_ns) {
        m_ends_at_ns.reset();
        m_host->run([](Host& host) { host.world().request = RaceRequest{}; });
    }
}

std::string OnlineGame::endText() const {
    // A host that couldn't start knows better why.
    const EndReason reason = m_host && m_host->status().state == HostState::ENDED ? m_host->status().end_reason : m_client->endReason();
    std::string detail = reason.detail;
    if (reason.key == END_MODS_MISSING) {
        detail.clear();
        for (const std::string& mod : missingMods()) {
            detail += (detail.empty() ? "" : "; ") + mod;
        }
    }
    return langText(reason.key, {{"detail", detail}});
}

std::vector<std::string> OnlineGame::missingMods() const {
    std::vector<std::string> names;
    for (const ModInfo& info : m_client->missingMods()) {
        const auto own = std::ranges::find(m_mods, info.id, [](const Mod& mod) { return mod.info.id; });
        const char* const key = own == m_mods.end() ? "online.mod" : own->info.version != info.version ? "online.mod.other_version" : "online.mod.changed";
        const std::string own_version = own != m_mods.end() ? std::to_string(own->info.version) : "";
        names.push_back(langText(key, {{"name", m_client->modName(info.id)}, {"version", std::to_string(info.version)}, {"own", own_version}}));
    }
    return names;
}

std::string OnlineGame::missingModsSize() const {
    double bytes = 0;
    for (const ModInfo& info : m_client->missingMods()) {
        bytes += info.size;
    }
    return std::format("{:.1f} MB", std::max(bytes / (1024 * 1024), 0.1));
}

std::string OnlineGame::statusText() const {
    switch (m_client->state()) {
        case ClientState::CONNECTING: return m_host ? langText("online.starting") : langText("online.connecting", {{"address", m_address}});
        case ClientState::ASKING_FOR_MODS: return langText("online.mods_differ", {{"n", std::to_string(m_client->missingMods().size())}, {"size", missingModsSize()}});
        case ClientState::GETTING_MODS: {
            const ModProgress progress = m_client->modProgress();
            return langText("online.getting_mods", {{"percent", std::to_string(progress.received * 100 / std::max<std::uint64_t>(progress.total, 1))}});
        }
        case ClientState::ENDED: return endText();
        case ClientState::PLAYING: break;
    }
    return m_host ? langText("online.lobby.host", {{"address", m_address}}) : langText("online.lobby.waiting");
}

void OnlineGame::setPlayers(const RaceChoices& choices) {
    std::vector<RiderWish> wishes = wishesOf(choices);
    if (isConnected() && wishes != m_wishes) {
        m_wishes = wishes;
        m_client->setWishes(std::move(wishes));
    }
}

// --- Only the host ---

void OnlineGame::kick(std::uint32_t player) {
    if (m_host) {
        m_host->run([player](Host& host) { host.removePlayer(player); });
    }
}

void OnlineGame::showNextRace(const RaceChoices& choices, const OriginalBugs& bugs) {
    const RaceSetup setup = setupOf(choices, bugs);
    if (!m_host || (m_setup && isSame(setup, *m_setup)) || m_client->world().is_running) {
        return;
    }
    m_setup = setup;
    m_host->run([setup](Host& host) { host.showNextRace(setup); });
}

// With a sky for this race, where that is left to chance.
RaceSetup OnlineGame::drawnSetup() const {
    RaceSetup setup = *m_setup;
    drawSky(setup.rules, m_draws_time, m_draws_weather, static_cast<std::uint32_t>(SDL_GetPerformanceCounter()));
    return setup;
}

void OnlineGame::letPick(const RaceChoices& choices, const OriginalBugs& bugs) {
    if (m_host) {
        m_setup = setupOf(choices, bugs);
        m_draws_time = !choices.sun_height;
        m_draws_weather = !choices.weather;
        m_ends_at_ns.reset();
        m_host->run([setup = drawnSetup()](Host& host) { host.letPick(setup); });
    }
}

void OnlineGame::stopPicking() {
    if (m_host) {
        m_host->run([](Host& host) { host.stopPicking(); });
    }
}

void OnlineGame::startRace(const RaceChoices& choices, const OriginalBugs& bugs) {
    if (m_host) {
        m_setup = setupOf(choices, bugs);
        m_draws_time = !choices.sun_height;
        m_draws_weather = !choices.weather;
        m_ends_at_ns.reset();
        restartRace();
    }
}

void OnlineGame::restartRace() {
    if (m_host && m_setup) {
        m_host->run([setup = drawnSetup()](Host& host) { host.startRace(setup); });
    }
}

void OnlineGame::setBugs(const OriginalBugs& bugs) {
    const OriginalBugs wanted = bugs.only(BugScope::IN_RACE);
    if (m_host && m_setup && !(m_setup->bugs == wanted)) {
        m_setup->bugs = wanted;
        m_host->run([wanted](Host& host) { host.world().bugs = wanted; });
    }
}

void OnlineGame::editRace(std::function<void(World& world, const WorldMap& map)> edit) {
    if (m_host) {
        m_host->run([edit = std::move(edit), &map = std::as_const(m_data.map)](Host& host) {
            if (host.world().is_running) {
                edit(host.world(), map);
            }
        });
    }
}

// --- The race ---

bool OnlineGame::wantsRace() const {
    const World& world = m_client->world();
    return isConnected() && world.is_running && world.race.phase != RacePhase::OVER && m_client->race().raceNumber() != m_race_left;
}

void OnlineGame::leaveRace() {
    const World& world = m_client->world();
    m_race_left = m_client->race().raceNumber();
    const bool goes_on = isConnected() && world.is_running;
    if (goes_on && m_host) {
        const bool shows_results = world.race.phase == RacePhase::OVER;
        m_ends_at_ns = m_now_ns + (shows_results ? RESULTS_NS : 0);
        m_setup.reset();  // to be told again once it has ended
    } else if (goes_on && world.race.phase != RacePhase::OVER) {
        m_client->leave();
    }
}
