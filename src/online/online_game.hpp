// An online game as the players at this PC see it, from hosting or joining until they leave: first the lobby on the race's
// page, then one race after the other. There is no network before it is made, and none after it is gone.
//
//     std::string problem;
//     auto game = OnlineGame::host(std::move(place), choices, bugs, {port, is_open_to_network}, problem);
//     game->update(now_ns);                       // every picture, as long as no race is shown
//     if (game->wantsRace()) { ... NetRace race(*game); ... game->leaveRace(); }
#pragma once
#include <SDL3/SDL.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "net/client.hpp"
#include "net/host_thread.hpp"
#include "settings/race_choices.hpp"
#include "worlds/added_world.hpp"

constexpr int DEFAULT_PORT = 7764;

// What the game's rules need of the ROM. Every PC has the same.
struct GameData {
    WorldMap map;
    ContentList<Track> tracks;
    Content content;
    std::filesystem::path folder;  // the program's, with mods/ in it
    ModSettings mod_settings = {};  // which of them the player uses, and how
    // The lights of the models that mods' worlds bring along, for scripts. Null: nobody knows them.
    std::function<ObjectLights(std::span<const ModWorld>)> lights_of = nullptr;
};

struct HostPlace {
    int port = DEFAULT_PORT;
    bool is_open_to_network = true;  // false: only for programs on this PC
    bool allows_mod_downloads = false;  // for those who join and don't have all mods
};

class OnlineGame {
public:
    // Null if that can't be; `problem` then says why.
    static std::unique_ptr<OnlineGame> host(GameData data, const RaceChoices& choices, const OriginalBugs& bugs, const HostPlace& place, std::string& problem);
    static std::unique_ptr<OnlineGame> join(GameData data, const RaceChoices& choices, const std::string& address, std::string& problem);

    // Hears what the others say. The time is SDL_GetTicksNS()'s.
    void update(Uint64 now_ns);
    bool isHost() const { return m_host != nullptr; }
    bool isConnected() const { return m_client->state() == ClientState::PLAYING; }
    bool isOver() const { return m_client->state() == ClientState::ENDED; }
    std::string endText() const;     // why, in the player's language
    std::string statusText() const;  // what is going on, and who is there
    std::vector<std::string> missingMods() const;  // of the host, for the player to read: "Loud Horns, version 3 (you have version 2)"
    std::string missingModsSize() const;           // "1.4 MB"
    const std::string& address() const { return m_address; }  // where the others find the host, for them to type
    Client& client() { return *m_client; }
    const Client& client() const { return *m_client; }

    // Bikes and riders of the players here, for the next race.
    void setPlayers(const RaceChoices& choices);

    // --- The lobby. It goes on during a race: then NetRace hears what the others say, instead of update() ---
    // Who is there with which bike, who is ready, the chat, and the host's choices. As the host has told it so far.
    const LobbyState& lobby() const { return m_client->lobby(); }
    // `player` counts those at this PC, from 0. Every start of a race takes the marks away again.
    void setReady(bool is_ready, int player = 0) { m_client->setReady(static_cast<std::size_t>(player), is_ready); }
    // False if it wasn't sent: nothing readable in it, or too many lines in a short time.
    bool say(std::string_view text, int player = 0) { return m_client->say(static_cast<std::size_t>(player), text); }

    // --- Only the host ---
    // Takes LobbyPlayer::number out of the game with all others at his PC. Nobody gets in from his address any more, as
    // long as this game is hosted. Does nothing for the host's own players.
    void kick(std::uint32_t player);
    // What the next race will be. The others see it while they wait.
    void showNextRace(const RaceChoices& choices, const OriginalBugs& bugs);
    // That race it is: everybody picks his bike, and it begins once all are ready.
    void letPick(const RaceChoices& choices, const OriginalBugs& bugs);
    void stopPicking();
    void startRace(const RaceChoices& choices, const OriginalBugs& bugs);  // at once, whoever is ready
    void restartRace();
    void setBugs(const OriginalBugs& bugs);
    // Between two steps of the race that runs, on the host's thread: it must not touch anything of this one.
    void editRace(std::function<void(World& world, const WorldMap& map)> edit);

    // --- The race ---
    // One goes on that these players haven't left yet. Whoever came too late for it watches.
    bool wantsRace() const;
    // They left its picture. Before its end that ends it for everybody if they are the host's, else for them alone.
    void leaveRace();

private:
    OnlineGame(GameData data) : m_data(std::move(data)), m_game_lights(m_data.content.model_lights) { m_data.content.map = &m_data.map; }
    void useWorldsOf(std::span<const Mod> mods);  // puts what they add into the data
    void connect(std::unique_ptr<Transport> transport, Address host, const RaceChoices& choices);
    std::vector<RiderWish> wishesOf(const RaceChoices& choices) const;

    GameData m_data;
    std::shared_ptr<const ObjectLights> m_game_lights;  // without those of the worlds
    AddedWorlds m_worlds;  // that are in it
    std::vector<Mod> m_mods;
    std::unique_ptr<HostThread> m_host;  // before the client, so that it goes last
    std::unique_ptr<Client> m_client;
    std::string m_address;  // where the others find the host
    RaceSetup drawnSetup() const;

    std::optional<RaceSetup> m_setup;  // that the host has been told
    bool m_draws_time = false;  // for each race, see drawSky()
    bool m_draws_weather = false;
    std::vector<RiderWish> m_wishes;
    std::uint32_t m_race_left = 0;  // ClientRace::raceNumber() of the last one whose picture was left
    std::optional<Uint64> m_ends_at_ns;  // the race is over, but the others may still look at the results
    Uint64 m_now_ns = 0;
};
