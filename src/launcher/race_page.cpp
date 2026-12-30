#include "race_page.hpp"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <format>
#include <future>
#include <iterator>
#include <optional>
#include <set>
#include <utility>

#include "assets/assets.hpp"
#include "core/lang.hpp"
#include "debug/log.hpp"
#include "game/race/police.hpp"
#include "game/race/race_content.hpp"
#include "game/race/rules.hpp"
#include "game/race/track_path.hpp"
#include "mods/mod_content.hpp"
#include "online/online_ui.hpp"
#include "program/object_files.hpp"
#include "program/replacements.hpp"
#include "settings/weapon_names.hpp"
#include "game/weather_kinds.hpp"
#include "worlds/map_set.hpp"

namespace {

constexpr const char* PAGE = "base:main";
constexpr const char* TITLE = "base:title";
constexpr const char* INTRO = "base:intro";
constexpr const char* JOIN = "base:join";
constexpr const char* PICK = "base:pick";
constexpr const char* LOADING = "base:loading";
constexpr const char* PAGES_OF_GAME[] = {"base:hosting", "base:watch"};  // with all that is opened over them
constexpr std::string_view PAGES_AFTER_RACE[] = {"base:statistics", "base:race_finished", "base:wrecked", "base:busted"};
constexpr std::size_t LONGEST_TEXT = 24;  // of names and addresses, in letters

std::string shortText(const UiArgs& args, std::size_t number) {
    std::string text = args.text(number);
    if (SDL_utf8strlen(text.c_str()) > LONGEST_TEXT) {
        args.fail("this can have " + std::to_string(LONGEST_TEXT) + " letters at most");
    }
    return text;
}

template <typename Enum>
Enum enumArg(const UiArgs& args, const char* name) {
    const std::optional<Enum> value = enumFromScript<Enum>(args.text(0));
    if (!value) {
        args.fail("needs a " + std::string(name) + ", got '" + args.text(0).substr(0, 100) + "'");
    }
    return *value;
}

// The entry of a list with that ID.
template <typename Choice>
std::size_t choiceArg(const UiArgs& args, std::size_t number, const std::vector<Choice>& choices, const char* what) {
    const std::string wanted = args.text(number);
    const auto found = std::ranges::find_if(choices, [&wanted](const Choice& choice) { return choice.id.text() == wanted; });
    if (found == choices.end()) {
        args.fail("there is no " + std::string(what) + " '" + wanted.substr(0, 100) + "'");
    }
    return static_cast<std::size_t>(found - choices.begin());
}

// How many for each kilometre, or nil for as many as the original has.
std::optional<float> perKmArg(const UiArgs& args, std::size_t which = 0) {
    constexpr double MOST = 1000;
    if (args.isNil(which)) {
        return std::nullopt;
    }
    const double number = args.number(which);
    if (!(number >= 0 && number <= MOST)) {
        args.fail("needs a number from 0 to 1000");
    }
    return static_cast<float>(number);
}

// Beside the settings.
std::filesystem::path saveFolder(const std::string& settings_path) { return std::filesystem::path(std::u8string(settings_path.begin(), settings_path.end())).parent_path() / "saves"; }

// "2026-12-28 05.40 Milk Run", which every file system can have and which sorts by time.
std::string replayName(const std::string& track) {
    SDL_Time now = 0;
    SDL_DateTime date = {};
    SDL_GetCurrentTime(&now);
    SDL_TimeToDateTime(now, &date, true);
    std::string name = std::format("{:04}-{:02}-{:02} {:02}.{:02} ", date.year, date.month, date.day, date.hour, date.minute);
    std::ranges::replace_copy_if(track, std::back_inserter(name), [](char letter) { return std::string_view("<>:\"/\\|?*").find(letter) != std::string_view::npos || static_cast<unsigned char>(letter) < ' '; }, '_');
    return name;
}

std::optional<Assets> readAssets(const std::string& rom_path) {
    std::size_t size = 0;
    auto* const bytes = static_cast<std::uint8_t*>(SDL_LoadFile(rom_path.c_str(), &size));
    if (bytes == nullptr) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> rom(bytes, bytes + size);
    SDL_free(bytes);
    std::optional<Assets> assets = loadAssets(std::move(rom));
    if (assets) {
        useObjectFiles(*assets, objectFolder());
    }
    return assets;
}

}  // namespace

RacePage::RacePage(MenuPlace& place, GameUi& ui, MenuArt& art, Settings& settings, std::string settings_path, RaceChoices& choices)
    : m_ui(ui), m_art(art), m_settings(settings), m_settings_path(std::move(settings_path)), m_choices(choices), m_menu(ui, place, {}, &art),
      m_big_game(ui, choices, saveFolder(m_settings_path), [this] { m_wants_start = true; }) {
    m_choices.sun_height.reset();
    m_choices.weather.reset();
    addSetupFunctions();
    addPlayerFunctions();
    addOnlineFunctions();
    addSettingFunctions();
    addTitleFunctions();
    addReplayFunctions();
}

bool RacePage::readLists(const std::string& rom_path) {
    std::optional<Assets> assets = readAssets(rom_path);
    if (!assets) {
        return false;
    }
    m_ui.load();
    replaceForMenus(m_ui.ownMods(), *assets);
    readMaps(*assets);
    addWorlds(assets->world, assets->tracks, worldsOf(m_ui.ownMods()));
    Content content = raceContent(*assets);
    m_ui.noteProblem(addModContent(m_ui.ownMods(), content));
    takeTracks(content);
    m_bikes.clear();
    for (const auto& [id, kind] : content.bikes) {
        const BikeStats* const stats = assets->bike_stats.find(id);
        m_bikes.push_back({id, kind.name_key, kind.tuning.is_cruiser, stats != nullptr ? *stats : BikeStats{}});
    }
    if (m_tracks.empty() || m_bikes.empty()) {
        LOG_ERROR("race", "the ROM has {} tracks and {} bikes", m_tracks.size(), m_bikes.size());
        m_tracks.clear();
        return false;
    }
    m_rom_path = rom_path;
    m_credits = assets->credits;
    m_big_game.take(content);
    m_art.takePictures(std::move(*assets), content);
    for (int i = 0; i < MAX_SCREEN_PLAYERS; i++) {
        m_choices.players[i] = {m_bikes[0].id, i, m_choices.players[i].device, m_settings.player_names[static_cast<std::size_t>(i)]};
    }
    m_choices.mode = GameMode::THRASH;
    m_before_own_race.reset();
    chooseTrack(0);
    return true;
}

bool RacePage::open(const std::string& rom_path) {
    if ((m_tracks.empty() || rom_path != m_rom_path) && !readLists(rom_path)) {
        return false;
    }
    m_big_game.open();
    m_replay_folder = saveFolder(m_settings_path).parent_path() / "replays";
    m_replays = listReplays(m_replay_folder);
    m_ui.load();
    m_ui.scripts().closeMenus();
    m_ui.scripts().open(PAGE);
    m_menu.rows();  // what is there to say from here on is for this page
    return true;
}

void RacePage::takeTracks(const Content& content) {
    const std::vector<CustomRace> own_races = racesOf(worldsOf(m_ui.ownMods()));
    m_big_game.takeOwnRaces(own_races);
    m_tracks.clear();
    for (const auto& [id, kind] : content.tracks) {
        const bool is_circuit = kind.path->start != 0;
        m_tracks.push_back({id, kind.name_key, is_circuit, is_circuit ? kind.path->lap_length : kind.path->path_length, {}});
        if (const auto own = std::ranges::find(own_races, id, &CustomRace::id); own != own_races.end()) {
            m_tracks.back().own_race = own->race;
        }
    }
    m_tracks.insert(m_tracks.end(), m_map_tracks.begin(), m_map_tracks.end());
}

void RacePage::readMaps(Assets& assets) {
    m_maps.clear();
    m_map_tracks.clear();
    const std::vector<Mod>& mods = m_ui.ownMods();
    // A large map takes half a second, so several are made at the same time. Not all: each needs some 100 MB meanwhile.
    struct Made {
        std::optional<MapGround> ground;
        ContentList<Track> tracks;
    };
    const std::vector<ModMap> maps = mapsOf(mods);
    std::vector<Made> made(maps.size());
    std::atomic<std::size_t> next = 0;
    const auto make = [&] {
        for (std::size_t i = next++; i < maps.size(); i = next++) {
            Made& here = made[i];
            here.ground = groundOf(maps[i], nullptr, assets.world.object_kinds);
            if (here.ground) {
                addWorlds(here.ground->world, here.tracks, std::span(&maps[i].things, 1));
                addRaces(here.ground->world, here.tracks, maps[i]);
            }
        }
    };
    {
        constexpr std::size_t MOST_WORKERS = 4;
        std::vector<std::future<void>> workers;
        while (workers.size() + 1 < std::min(maps.size(), MOST_WORKERS)) {
            workers.push_back(std::async(std::launch::async, make));
        }
        make();
        for (std::future<void>& worker : workers) {
            worker.get();
        }
    }
    for (std::size_t i = 0; i < maps.size(); i++) {
        const ModMap& map = maps[i];
        std::optional<MapGround>& ground = made[i].ground;
        const ContentList<Track>& tracks = made[i].tracks;
        if (!ground) {
            continue;
        }
        Content content;
        content.ride_tuning = assets.ride_tuning;
        takeWorld(content, ground->world, tracks);
        for (const auto& [id, kind] : content.tracks) {
            const bool is_circuit = kind.path->start != 0;
            m_map_tracks.push_back({id, kind.name_key, is_circuit, is_circuit ? kind.path->lap_length : kind.path->path_length, map.id});
        }
        if (content.tracks.size() == 0) {
            LOG_ERROR("race", "{}: there is no race that one can ride", map.id.text());
            continue;
        }
        MapChoice& choice = m_maps.emplace_back(MapChoice{map.id, map.file.name, false});
        if (!map.file.picture.empty()) {
            const std::string& file = std::ranges::find(mods, map.things.mod, [](const Mod& mod) { return mod.info.id; })->files.at(map.file.picture);
            const std::span png(reinterpret_cast<const std::uint8_t*>(file.data()), file.size());
            std::string problem;
            std::optional<GlbPixels> pixels = isSafePng(png, map.file.picture, problem) ? readModPng(png) : std::nullopt;
            if (pixels) {
                Texture picture;
                picture.width = pixels->width;
                picture.height = pixels->height;
                picture.pixels = std::move(pixels->rgba);
                assets.sprites.add(map.id, std::move(picture));
                choice.has_picture = true;
            } else {
                LOG_ERROR("race", "{}: its picture can't be used. {}", map.id.text(), problem);
            }
        }
    }
}

void RacePage::worldHasChanged(const Content& content) {
    if (m_tracks.empty()) {
        return;  // nothing was read yet
    }
    takeTracks(content);
    m_big_game.take(content);
    const auto found = std::ranges::find(m_tracks, m_choices.track, &TrackChoice::id);
    chooseTrack(found != m_tracks.end() ? static_cast<std::size_t>(found - m_tracks.begin()) : 0);
}

// The lists are read again: at once if they are shown.
void RacePage::modsHaveChanged() {
    const std::string rom_path = std::exchange(m_rom_path, {});
    if (!rom_path.empty() && isOpen() && !readLists(rom_path)) {
        showMessage(langText("rom.cant_open"));
    }
}

void RacePage::showIntro() {
    m_ui.scripts().open(TITLE);
    if (!m_settings.skip_intro) {
        m_ui.scripts().open(INTRO);
    }
    m_menu.setTime(SDL_GetTicksNS());  // loading has taken a while
    m_menu.rows();
}

void RacePage::handleEvent(const SDL_Event& event) {
    m_menu.handleEvent(event);
    if (std::exchange(m_is_unsaved, false)) {
        showMessage(langText("settings.not_saved"));
    }
}

void RacePage::chooseTrack(std::size_t number) {
    m_track = number;
    m_choices.track = track().id;
    if (const std::optional<RaceChoices> before = std::exchange(m_before_own_race, std::nullopt)) {
        m_choices.computer_riders = before->computer_riders;
        m_choices.vehicles_per_km = before->vehicles_per_km;
        m_choices.people_per_km = before->people_per_km;
        m_choices.police = before->police;
        m_choices.sun_height = before->sun_height;
        m_choices.weather = before->weather;
        m_choices.level = before->level;
        for (std::size_t i = 0; i < m_choices.players.size(); i++) {
            m_choices.players[i].bike = before->players[i].bike;
        }
    }
    if (!fitsTrack(m_choices.mode, track().is_circuit)) {
        chooseMode(track().is_circuit ? GameMode::THREE_LAPS : GameMode::THRASH);
    }
    if (track().own_race) {
        m_before_own_race = m_choices;
        useOwnRace(*track().own_race);
    }
}

// What the race doesn't say stays as the player has it.
void RacePage::useOwnRace(const WorldRace& race) {
    const auto use = [](auto& choice, const auto& wanted) {
        if (wanted) {
            choice = *wanted;
        }
    };
    use(m_choices.computer_riders.count, race.riders);
    use(m_choices.computer_riders.skill, race.skill);
    use(m_choices.computer_riders.aggression, race.aggression);
    use(m_choices.vehicles_per_km, race.vehicles_per_km);
    use(m_choices.people_per_km, race.people_per_km);
    if (race.police) {
        m_choices.police = usualPolice(*race.police);
    }
    use(m_choices.sun_height, race.sun_height);
    use(m_choices.weather, race.weather);
    if (!modeRules(m_choices.mode).player_is_cop) {
        m_choices.level = static_cast<RaceLevel>(race.ridersLevel() - 1);
        giveBikes(*m_choices.level);
    }
}

bool RacePage::isOffered(const BikeChoice& bike) const { return isPoliceBike(bike.id) == modeRules(m_choices.mode).player_is_cop; }

void RacePage::chooseMode(GameMode mode) {
    const bool was_police = modeRules(m_choices.mode).player_is_cop;
    const bool is_police = modeRules(mode).player_is_cop;
    m_choices.mode = mode;
    if (was_police == is_police) {
        return;
    }
    const auto sports_bike = std::ranges::find_if(m_bikes, [](const BikeChoice& bike) { return shopLevel(bike.id) == RaceLevel::COP; });
    for (std::size_t i = 0; i < m_usual_bikes.size(); i++) {
        TextId& bike = m_choices.players[i].bike;
        if (is_police && sports_bike != m_bikes.end()) {
            m_usual_bikes[i] = std::exchange(bike, sports_bike->id);
        } else if (!is_police && isPoliceBike(bike)) {
            bike = m_usual_bikes[i].empty() ? m_bikes[0].id : m_usual_bikes[i];
        }
    }
    if (!is_police && m_choices.level == RaceLevel::COP) {
        m_choices.level.reset();
    }
}

// Everybody rides what that level's shop has: the same bike if it is there, or else the first one of its kind.
void RacePage::giveBikes(RaceLevel level) {
    for (PlayerChoice& player : m_choices.players) {
        const auto now = std::ranges::find(m_bikes, player.bike, &BikeChoice::id);
        if (shopLevel(player.bike) == level || now == m_bikes.end()) {
            continue;
        }
        const BikeChoice* found = nullptr;
        for (const BikeChoice& bike : m_bikes) {
            const bool fits_better = found == nullptr || (found->is_cruiser != now->is_cruiser && bike.is_cruiser == now->is_cruiser);
            if (isOffered(bike) && shopLevel(bike.id) == level && fits_better) {
                found = &bike;
            }
        }
        player.bike = found != nullptr ? found->id : player.bike;
    }
}

// --- What the page's script can do ---

void RacePage::add(const char* module, const char* name, UiUse use, std::function<UiValue(const UiArgs&)> run) {
    m_ui.scripts().addFunction({module, name, use, [this, run = std::move(run)](const UiArgs& args) {
        if (m_tracks.empty()) {
            args.fail("the race's page hasn't been open yet");
        }
        return run(args);
    }});
}

void RacePage::addSetupFunctions() {
    const auto ask = [this](const char* name, auto run) { add("setup", name, UiUse::QUESTION, std::move(run)); };
    const auto command = [this](const char* name, auto run) {
        add("setup", name, UiUse::COMMAND, [run = std::move(run)](const UiArgs& args) {
            run(args);
            return UiValue();
        });
    };
    ask("tracks", [this](const UiArgs&) {
        // Races that somebody has made say in which level's list they are.
        const auto listOf = [](const TrackChoice& track) {
            return !track.own_race ? std::string() : track.own_race->isCustomLevel() ? "custom" : std::string(scriptText(static_cast<RaceLevel>(track.own_race->level - 1)));
        };
        UiValue::List list;
        for (const TrackChoice& track : m_tracks) {
            if (track.map.empty() || m_online == nullptr) {
                list.push_back(UiValue::Fields{{"id", track.id.text()}, {"name_key", track.name_key}, {"is_circuit", track.is_circuit}, {"metres", track.length}, {"map", track.map.text()}, {"list_level", listOf(track)}});
            }
        }
        return UiValue(std::move(list));
    });
    // Those of mods. Online there are none yet.
    ask("maps", [this](const UiArgs&) {
        UiValue::List list;
        for (const MapChoice& map : m_maps) {
            if (m_online == nullptr) {
                list.push_back(UiValue::Fields{{"id", map.id.text()}, {"name", map.name}, {"has_picture", map.has_picture}});
            }
        }
        return UiValue(std::move(list));
    });
    ask("tracksOf", [this](const UiArgs& args) {
        const RaceLevel level = enumArg<RaceLevel>(args, "RaceLevel");
        std::vector<TextId> roads;
        for (const TrackChoice& track : m_tracks) {
            const bool is_elsewhere = track.own_race && (track.own_race->isCustomLevel() || static_cast<RaceLevel>(track.own_race->level - 1) != level);
            if (!track.is_circuit && track.map.empty() && !is_elsewhere) {
                roads.push_back(track.id);
            }
        }
        UiValue::List list;
        for (const TextId& id : levelTracks(level, roads)) {
            list.push_back(id.text());
        }
        return UiValue(std::move(list));
    });
    ask("physicsChoices", [](const UiArgs&) {
        UiValue::List list;
        for (const PhysicsChoice& choice : PHYSICS_CHOICES) {
            list.push_back(UiValue::Fields{{"steps_per_second", choice.steps_per_second}, {"has_n64_jumps", choice.has_n64_jumps}});
        }
        return UiValue(std::move(list));
    });
    // The usual kinds, in their order; the first one is clear.
    ask("weatherKinds", [](const UiArgs&) {
        UiValue::List list;
        for (const WeatherKind& kind : weatherKinds()) {
            UiValue::Fields parts;
            for (const auto& [name, part] : WEATHER_PARTS) {
                parts[name] = kind.weather.*part;
            }
            list.push_back(UiValue::Fields{{"key", kind.name_key}, {"parts", std::move(parts)}});
        }
        return UiValue(std::move(list));
    });
    ask("dayTimes", [](const UiArgs&) {
        UiValue::List list;
        for (const DayTime& time : dayTimes()) {
            list.push_back(UiValue::Fields{{"key", time.name_key}, {"sun_height", time.sun_height}});
        }
        return UiValue(std::move(list));
    });
    ask("aggressions", [](const UiArgs&) {
        UiValue::List list;
        for (const Aggression& aggression : AGGRESSIONS) {
            list.push_back(UiValue::Fields{{"key", aggression.name_key}, {"factor", aggression.factor}});
        }
        return UiValue(std::move(list));
    });
    ask("race", [this](const UiArgs&) {
        UiValue::Fields fields = raceFields(m_choices.track, rulesOf(m_choices));
        fields["is_level_automatic"] = !m_choices.level;
        fields["is_traffic_automatic"] = !m_choices.vehicles_per_km;
        fields["is_people_automatic"] = !m_choices.people_per_km;
        fields["is_police_automatic"] = !m_choices.police;
        fields["is_time_random"] = !m_choices.sun_height;
        fields["is_weather_random"] = !m_choices.weather;
        return UiValue(std::move(fields));
    });

    command("setTrack", [this](const UiArgs& args) { chooseTrack(choiceArg(args, 0, m_tracks, "track")); });
    command("setMode", [this](const UiArgs& args) {
        const GameMode mode = enumArg<GameMode>(args, "GameMode");
        if (!fitsTrack(mode, track().is_circuit)) {
            args.fail(track().is_circuit ? "this doesn't work on a circuit" : "this only works on a circuit");
        }
        chooseMode(mode);
    });
    command("setLevel", [this](const UiArgs& args) {
        const std::optional<RaceLevel> level = args.isNil() ? std::nullopt : std::optional(enumArg<RaceLevel>(args, "RaceLevel"));
        if (level == RaceLevel::COP && m_choices.mode != GameMode::COP) {
            args.fail("that level is only for the police: use setup.setMode(GameMode.COP) first");
        }
        m_choices.level = level;
    });
    command("setPhysics", [this](const UiArgs& args) {
        const PhysicsChoice wanted = {args.whole(0, 1, 1000), !args.isNil(1) && args.boolean(1)};
        if (std::ranges::find(PHYSICS_CHOICES, wanted) == std::end(PHYSICS_CHOICES)) {
            args.fail("needs one of setup.physicsChoices()");
        }
        m_choices.physics = wanted;
    });
    command("setHandling", [this](const UiArgs& args) { m_choices.handling = enumArg<Handling>(args, "Handling"); });
    command("setComputerRiders", [this](const UiArgs& args) { m_choices.computer_riders.count = args.whole(0, 0, MOST_COMPUTER_RIDERS); });
    command("setComputerSkill", [this](const UiArgs& args) { m_choices.computer_riders.skill = static_cast<float>(args.whole(0, 0, 100)) / 100; });
    command("setComputerAggression", [this](const UiArgs& args) {
        const double factor = args.number();
        if (!(factor >= 0 && factor <= static_cast<double>(FIERCEST))) {
            args.fail("needs a number from 0 to 10");
        }
        m_choices.computer_riders.aggression = static_cast<float>(factor);
    });
    command("setVehicles", [this](const UiArgs& args) { m_choices.vehicles_per_km = perKmArg(args); });
    command("setPeople", [this](const UiArgs& args) { m_choices.people_per_km = perKmArg(args); });
    command("setPolice", [this](const UiArgs& args) {
        if (args.isNil()) {
            m_choices.police.reset();
            return;
        }
        const std::optional<float> per_km = perKmArg(args, 1);
        m_choices.police = usualPolice(args.whole(0, 0, MOST_POLICE_RIDERS));
        m_choices.police->per_km = per_km.value_or(m_choices.police->per_km);
    });
    command("setSunHeight", [this](const UiArgs& args) {  // nil: another time in every race
        if (args.isNil()) {
            m_choices.sun_height.reset();
            return;
        }
        const double degrees = args.number();
        if (!(degrees >= -90 && degrees <= 90)) {
            args.fail("needs a number of degrees from -90 to 90");
        }
        m_choices.sun_height = static_cast<float>(degrees);
    });
    command("setDayLength", [this](const UiArgs& args) {
        const double minutes = args.number();
        if (!(minutes >= 0 && minutes <= static_cast<double>(LONGEST_DAY))) {
            args.fail("needs a number of minutes from 0 to 1440");
        }
        m_choices.day_minutes = static_cast<float>(minutes);
    });
    command("setWeatherLength", [this](const UiArgs& args) {
        const double minutes = args.number();
        if (!(minutes >= 0 && minutes <= static_cast<double>(LONGEST_DAY))) {
            args.fail("needs a number of minutes from 0 to 1440");
        }
        m_choices.weather_minutes = static_cast<float>(minutes);
    });
    command("setWeather", [this](const UiArgs& args) {  // what isn't named is 0; nil: another weather in every race
        if (args.isNil()) {
            m_choices.weather.reset();
            return;
        }
        std::vector<std::string> names;
        std::ranges::transform(WEATHER_PARTS, std::back_inserter(names), &std::pair<const char*, float Weather::*>::first);
        const UiArgs parts = args.fields(0, names);
        Weather weather;
        for (const auto& [name, member] : WEATHER_PARTS) {
            if (const UiArgs part = parts.field(name); !part.isNil()) {
                weather.*member = static_cast<float>(part.number());
            }
        }
        if (!isWhole(weather)) {
            args.fail("needs numbers from 0 to 1");
        }
        m_choices.weather = weather;
    });
    command("start", [this](const UiArgs& args) {
        if (!m_online) {
            m_wants_start = true;
        } else if (m_online->isHost() && m_online->isConnected()) {
            m_online->startRace(m_choices, m_settings.bugs);
        } else {
            args.fail("online only the host starts the race");
        }
    });
}

PlayerChoice& RacePage::playerOf(const UiArgs& args) {
    return m_choices.players[static_cast<std::size_t>(args.whole(0, 1, MAX_SCREEN_PLAYERS) - 1)];
}

void RacePage::savePlayers() {
    putPlayersInto(m_settings, m_choices);
    m_is_unsaved = !saveSettings(m_settings_path, m_settings);
}

void RacePage::addPlayerFunctions() {
    const auto ask = [this](const char* name, auto run) { add("setup", name, UiUse::QUESTION, std::move(run)); };
    const auto command = [this](const char* name, auto run) {
        add("setup", name, UiUse::COMMAND, [run = std::move(run)](const UiArgs& args) {
            run(args);
            return UiValue();
        });
    };
    ask("bikes", [this](const UiArgs&) {
        UiValue::List list;
        for (const BikeChoice& bike : m_bikes) {
            if (!isOffered(bike)) {
                continue;
            }
            list.push_back(UiValue::Fields{{"id", bike.id.text()}, {"name_key", bike.name_key}, {"is_cruiser", bike.is_cruiser}, {"level", scriptText(shopLevel(bike.id))},
                                             {"acceleration", bike.stats.acceleration}, {"handling", bike.stats.handling}, {"durability", bike.stats.durability}});
        }
        return UiValue(std::move(list));
    });
    ask("playerCount", [this](const UiArgs&) { return UiValue(m_choices.player_count); });
    ask("mostPlayers", [](const UiArgs&) { return UiValue(MAX_SCREEN_PLAYERS); });
    ask("riderCount", [](const UiArgs&) { return UiValue(RIDER_CHOICES); });
    ask("hasOwnWindows", [this](const UiArgs&) { return UiValue(m_choices.has_own_windows); });
    ask("player", [this](const UiArgs& args) {
        const PlayerChoice& player = playerOf(args);
        const std::vector<SDL_JoystickID> gamepads = connectedGamepads();
        const std::vector<PlayerDevices> devices = assignDevices(m_choices, m_settings.controls, gamepads);
        const auto number = static_cast<std::size_t>(&player - m_choices.players.data());
        const bool has_any = number < devices.size() && !devices[number].hasNone();
        return UiValue(UiValue::Fields{{"name", player.name},
                                       {"bike", player.bike.text()},
                                       {"rider", player.rider + 1},
                                       {"weapon", player.weapon == Weapon::NONE ? "" : std::string(weaponName(player.weapon))},
                                       {"device", deviceLabel(player.device)},
                                       {"rides_with", has_any ? devicesText(devices[number], gamepads) : ""}});
    });

    command("setPlayerCount", [this](const UiArgs& args) {
        if (m_online) {
            args.fail("the host has been told already how many you are");
        }
        m_choices.player_count = args.whole(0, 1, MAX_SCREEN_PLAYERS);
        savePlayers();
    });
    command("setOwnWindows", [this](const UiArgs& args) { m_choices.has_own_windows = args.boolean(); });
    command("setName", [this](const UiArgs& args) {
        PlayerChoice& player = playerOf(args);
        player.name = shortText(args, 1);
        m_settings.player_names[static_cast<std::size_t>(&player - m_choices.players.data())] = player.name;
    });
    command("setBike", [this](const UiArgs& args) {
        const BikeChoice& bike = m_bikes[choiceArg(args, 1, m_bikes, "bike")];
        if (!isOffered(bike)) {
            args.fail("the police's bikes are for the police, and only they ride them");
        }
        playerOf(args).bike = bike.id;
    });
    command("giveBikes", [this](const UiArgs& args) { giveBikes(enumArg<RaceLevel>(args, "RaceLevel")); });
    // The first one is what the level and the mode give everybody.
    ask("weapons", [](const UiArgs&) {
        UiValue::List list = {UiValue::Fields{{"id", ""}, {"name_key", "race.weapon.usual"}}, UiValue::Fields{{"id", std::string(weaponName(Weapon::HANDS))}, {"name_key", "race.weapon.hands"}}};
        for (const NamedWeapon& named : NAMED_WEAPONS) {
            list.push_back(UiValue::Fields{{"id", std::string(weaponName(named.weapon))}, {"name_key", named.name_key}});
        }
        return UiValue(std::move(list));
    });
    command("setWeapon", [this](const UiArgs& args) {
        const std::string name = args.text(1);
        const Weapon weapon = weaponNamed(name);
        if (weapon == Weapon::NONE && !name.empty()) {
            args.fail("there is no weapon '" + name.substr(0, 100) + "'");
        }
        playerOf(args).weapon = weapon;
    });
    command("setRider", [this](const UiArgs& args) { playerOf(args).rider = args.whole(1, 1, RIDER_CHOICES) - 1; });
    command("changeDevice", [this](const UiArgs& args) {
        PlayerChoice& player = playerOf(args);
        player.device = (player.device + args.whole(1, -1, 1) + DEVICE_COUNT) % DEVICE_COUNT;
        savePlayers();
    });
}

void RacePage::addOnlineFunctions() {
    m_ui.setOnlineGame([this] { return m_online.get(); });
    const auto ask = [this](const char* name, auto run) { add("online", name, UiUse::QUESTION, std::move(run)); };
    const auto command = [this](const char* name, auto run) { add("online", name, UiUse::COMMAND, std::move(run)); };
    // Text or nil: what went wrong.
    const auto connect = [this](const UiArgs& args, bool as_host) {
        if (m_online || m_ui.isInRace()) {
            args.fail(m_online ? "leave the online game first" : "this doesn't work during a race");
        }
        const std::string problem = goOnline(as_host, args.isNil() ? m_settings.join_address : args.text(0));
        return problem.empty() ? UiValue() : UiValue(problem);
    };
    ask("address", [this](const UiArgs&) { return UiValue(m_settings.join_address); });
    ask("port", [this](const UiArgs&) { return UiValue(m_settings.host_port); });
    ask("isOpenToNetwork", [this](const UiArgs&) { return UiValue(m_settings.host_for_network); });
    command("host", [connect](const UiArgs& args) { return connect(args, true); });
    command("join", [connect](const UiArgs& args) { return connect(args, false); });
    command("leave", [this](const UiArgs& args) {
        if (m_ui.isInRace()) {
            args.fail("use game.leave() during a race");
        }
        m_online.reset();  // the next update() closes its pages
        return UiValue();
    });
    ask("games", [this](const UiArgs&) {
        UiValue::List games;
        for (const FoundGame& game : m_search ? m_search->games() : std::vector<FoundGame>()) {
            games.push_back(UiValue::Fields{{"address", addressText(game.address)}, {"name", game.name}, {"players", game.players}, {"track", game.track.text()},
                                            {"is_race_on", game.is_race_on}, {"is_other_version", game.is_other_version}});
        }
        return UiValue(std::move(games));
    });
    command("searchAgain", [this](const UiArgs&) {
        m_search.reset();
        m_is_searching = false;  // the next update() begins anew
        return UiValue();
    });
    const auto asHost = [this](const UiArgs& args) -> OnlineGame& {
        if (!m_online || !m_online->isHost() || !m_online->isConnected()) {
            args.fail("only the host can do this");
        }
        return *m_online;
    };
    command("letPick", [this, asHost](const UiArgs& args) {
        m_choices.level = raceLevel(m_choices);  // from now on it doesn't follow the bikes
        asHost(args).letPick(m_choices, m_settings.bugs);
        return UiValue();
    });
    command("stopPicking", [asHost](const UiArgs& args) {
        asHost(args).stopPicking();
        return UiValue();
    });
    command("setAddress", [this](const UiArgs& args) {
        m_settings.join_address = shortText(args, 0);
        return UiValue();
    });
    command("setPort", [this](const UiArgs& args) {
        m_settings.host_port = args.whole(0, 1, 65535);
        return UiValue();
    });
    command("setOpenToNetwork", [this](const UiArgs& args) {
        m_settings.host_for_network = args.boolean();
        return UiValue();
    });
}

// --- Online ---

std::string RacePage::goOnline(bool as_host, const std::string& address) {
    if (!track().map.empty()) {
        chooseTrack(0);
    }
    std::string problem;
    if (!saveSettings(m_settings_path, m_settings)) {
        problem = langText("settings.not_saved");
    }
    const std::optional<Assets> assets = readAssets(m_rom_path);
    if (!assets) {
        return langText("rom.cant_open");
    }
    const char* const folder = SDL_GetBasePath();
    const std::string folder_text = folder != nullptr ? folder : "";
    GameData data = {assets->world, assets->tracks, raceContent(*assets), std::u8string(folder_text.begin(), folder_text.end()), m_settings.mods, lightsOfWorlds};
    m_online = as_host ? OnlineGame::host(std::move(data), m_choices, m_settings.bugs, {m_settings.host_port, m_settings.host_for_network, m_settings.allow_mod_downloads}, problem)
                       : OnlineGame::join(std::move(data), m_choices, address, problem);
    return problem;
}

void RacePage::leaveOnline() {
    m_online.reset();
    openPagesOfGame();
}

// Only in the player's own networks, or on this PC alone if he wants no others.
void RacePage::searchGames(Uint64 now_ns) {
    const bool is_searching = !m_online && m_menu.openId() == JOIN;
    if (is_searching && !m_is_searching) {
        std::vector<Address> where = m_settings.host_for_network ? broadcastAddresses() : std::vector<Address>();
        where.push_back(*parseAddress("127.0.0.1", 0));
        std::vector<Address> places;
        for (const int port : std::set{DEFAULT_PORT, m_settings.host_port}) {
            for (const Address& address : where) {
                places.push_back({address.ip, static_cast<std::uint16_t>(port)});
            }
        }
        if (auto transport = openUdp(0, m_settings.host_for_network)) {
            m_search = std::make_unique<GameSearch>(std::move(transport), std::move(places));
        }
    } else if (!is_searching) {
        m_search.reset();
    }
    m_is_searching = is_searching;
    if (m_search) {
        m_search->update(static_cast<double>(now_ns) / 1e9);
    }
}

// So that these players choose among the bikes and riders of that race.
void RacePage::takeHostsRace() {
    const World& world = m_online->client().world();
    const auto found = std::ranges::find(m_tracks, world.track, &TrackChoice::id);
    if (found != m_tracks.end()) {
        chooseTrack(static_cast<std::size_t>(found - m_tracks.begin()));
        chooseMode(world.rules.mode);
        m_choices.level = world.rules.level;
        giveBikes(world.rules.level);
    }
}

void RacePage::openPagesOfGame() {
    std::vector<UiScripts::OpenMenu>& open = m_ui.scripts().openMenus();
    if (!m_online) {
        open.erase(std::ranges::find_first_of(open, PAGES_OF_GAME, {}, &UiScripts::OpenMenu::id), open.end());
        return;
    }
    const auto pick = std::ranges::find(open, PICK, &UiScripts::OpenMenu::id);
    const bool is_picking = m_online->isConnected() && m_online->lobby().is_picking;
    if (is_picking && pick == open.end()) {
        if (!m_online->isHost()) {
            takeHostsRace();
        }
        m_ui.scripts().open(PICK);
    } else if (!is_picking) {
        open.erase(pick, open.end());
    }
}

void RacePage::addSettingFunctions() {
    m_ui.scripts().addFunction({"settings", "fillsWindow", UiUse::QUESTION, [this](const UiArgs&) { return UiValue(m_settings.aspect_ratio != ASPECT_ORIGINAL); }});
    const auto command = [this](const char* name, int Settings::*setting) {
        m_ui.scripts().addFunction({"settings", name, UiUse::COMMAND, [this, setting](const UiArgs& args) {
            m_settings.*setting = args.boolean() ? 1 : 0;
            m_is_unsaved = !saveSettings(m_settings_path, m_settings);
            return UiValue();
        }});
    };
    command("setFillsWindow", &Settings::aspect_ratio);
    command("setNewGraphics", &Settings::graphics_style);
    const auto volume = [this](const char* name, const char* command_name, int Settings::*setting) {
        m_ui.scripts().addFunction({"settings", name, UiUse::QUESTION, [this, setting](const UiArgs&) { return UiValue(m_settings.*setting); }});
        m_ui.scripts().addFunction({"settings", command_name, UiUse::COMMAND, [this, setting](const UiArgs& args) {
            m_settings.*setting = args.whole(0, 0, VOLUME_MAX);
            m_is_unsaved = !saveSettings(m_settings_path, m_settings);
            return UiValue();
        }});
    };
    volume("raceMusicVolume", "setRaceMusicVolume", &Settings::music_volume_race);
    volume("menuMusicVolume", "setMenuMusicVolume", &Settings::music_volume_menu);
}

// --- The title, and what comes with it ---

void RacePage::addTitleFunctions() {
    add("game", "credits", UiUse::QUESTION, [this](const UiArgs&) {
        UiValue::List list;
        for (const CreditLine& line : m_credits) {
            list.push_back(UiValue::Fields{{"left", line.left}, {"right", line.right}, {"is_large", line.is_large}, {"is_heading", line.is_heading}, {"gap", line.gap}});
        }
        return UiValue(std::move(list));
    });
    add("setup", "isLoading", UiUse::QUESTION, [this](const UiArgs&) { return UiValue(m_is_loading); });
    add("setup", "isBigGame", UiUse::QUESTION, [this](const UiArgs&) { return UiValue(m_choices.big_game.has_value()); });
    add("setup", "startDemo", UiUse::COMMAND, [this](const UiArgs& args) {
        if (m_online || m_ui.isInRace() || m_choices.big_game || m_usual_choices) {
            args.fail("somebody is playing");
        }
        startDemo();
        return UiValue();
    });
}

void RacePage::beginLoading() {
    m_is_loading = true;
    m_ui.scripts().open(LOADING);
}

bool RacePage::isLoadingShown() const {
    const std::vector<UiScripts::OpenMenu>& open = m_ui.scripts().openMenus();
    return std::ranges::find(open, LOADING, &UiScripts::OpenMenu::id) != open.end();
}

void RacePage::closeLoading() {
    std::erase_if(m_ui.scripts().openMenus(), [](const UiScripts::OpenMenu& open) { return open.id == LOADING; });
}

// --- Replays ---

void RacePage::keepReplay(std::shared_ptr<const Replay> replay) {
    m_last_race = std::move(replay);
    m_last_race_name.clear();
}

std::string RacePage::watchReplay(const UiArgs& args, bool is_only_crashes) {
    if (m_ui.isInRace()) {
        args.fail("this doesn't work during a race");
    }
    std::shared_ptr<const Replay> replay = m_last_race;
    if (!args.isNil()) {
        const std::string name = args.text(0);
        if (std::ranges::find(m_replays, name, &ReplayInfo::name) == m_replays.end()) {
            args.fail("there is no such replay");
        }
        std::optional<Replay> loaded = loadReplay(m_replay_folder, name);
        replay = loaded ? std::make_shared<const Replay>(std::move(*loaded)) : nullptr;
    }
    if (replay == nullptr) {
        return langText("replay.cant_show");
    }
    m_wanted_replay = {std::move(replay), is_only_crashes};
    return {};
}

void RacePage::addReplayFunctions() {
    const auto problem = [](const std::string& text) { return text.empty() ? UiValue() : UiValue(text); };
    add("replay", "last", UiUse::QUESTION, [this](const UiArgs&) {
        if (m_last_race == nullptr) {
            return UiValue();
        }
        return UiValue(UiValue::Fields{{"track", m_last_race->track.text()}, {"mode", scriptText(m_last_race->mode)}, {"seconds", m_last_race->seconds()},
                                       {"has_crashes", !m_last_race->crashes.empty()}, {"is_saved", !m_last_race_name.empty()}});
    });
    add("replay", "saved", UiUse::QUESTION, [this](const UiArgs&) {
        UiValue::List list;
        for (const ReplayInfo& replay : m_replays) {
            UiValue::Fields fields = {{"name", replay.name}, {"is_readable", replay.is_readable}};
            if (replay.is_readable) {
                fields["track"] = replay.track.text();
                fields["mode"] = scriptText(replay.mode);
                fields["seconds"] = replay.seconds;
                fields["riders"] = replay.riders;
                fields["has_crashes"] = replay.has_crashes;
            }
            list.push_back(std::move(fields));
        }
        return UiValue(std::move(list));
    });
    add("replay", "watch", UiUse::COMMAND, [this, problem](const UiArgs& args) { return problem(watchReplay(args, false)); });
    add("replay", "watchCrashes", UiUse::COMMAND, [this, problem](const UiArgs& args) { return problem(watchReplay(args, true)); });
    add("replay", "save", UiUse::COMMAND, [this, problem](const UiArgs& args) {
        if (m_last_race == nullptr) {
            args.fail("there has been no race");
        }
        if (!m_last_race_name.empty()) {
            return UiValue();
        }
        const auto found = std::ranges::find(m_tracks, m_last_race->track, &TrackChoice::id);
        const std::string track = found != m_tracks.end() ? langText(found->name_key) : m_last_race->track.text();
        const std::optional<std::string> name = saveReplay(m_replay_folder, replayName(track), *m_last_race);
        m_last_race_name = name.value_or("");
        m_replays = listReplays(m_replay_folder);
        return problem(name ? "" : langText("replay.not_saved"));
    });
    add("replay", "remove", UiUse::COMMAND, [this, problem](const UiArgs& args) {
        const std::string name = args.text(0);
        if (std::ranges::find(m_replays, name, &ReplayInfo::name) == m_replays.end()) {
            args.fail("there is no such replay");
        }
        const bool is_removed = removeReplay(m_replay_folder, name);
        if (is_removed && name == m_last_race_name) {
            m_last_race_name.clear();
        }
        m_replays = listReplays(m_replay_folder);
        return problem(is_removed ? "" : langText("replay.not_removed"));
    });
}

// One after the other all roads, with the riders of the first four levels in turn. The numbers are the original's.
void RacePage::startDemo() {
    constexpr RaceLevel LEVELS[] = {RaceLevel::LEVEL_1, RaceLevel::LEVEL_2, RaceLevel::LEVEL_3, RaceLevel::LEVEL_4};
    std::vector<TextId> roads;
    for (const TrackChoice& track : m_tracks) {
        if (!track.is_circuit && track.map.empty()) {
            roads.push_back(track.id);
        }
    }
    if (roads.empty()) {
        return;
    }
    const std::size_t road = static_cast<std::size_t>(m_demos) % roads.size();
    m_usual_choices = m_choices;
    m_choices = {};
    m_choices.demo = m_demos++;
    m_choices.track = roads[road];
    m_choices.level = LEVELS[road % std::size(LEVELS)];
    m_choices.computer_riders.count = 11;
    m_choices.vehicles_per_km = 3.0f;
    m_choices.people_per_km = 2.0f;
    m_choices.police = PoliceChoice{1, 0.175f};
    m_choices.player_count = m_usual_choices->player_count;
    m_choices.players = m_usual_choices->players;
    m_choices.persons = m_usual_choices->persons;
    m_choices.next_person = m_usual_choices->next_person;
    m_wants_start = true;
}

// The players may have changed their devices in the settings meanwhile.
void RacePage::demoLeft(bool has_ended) {
    RaceChoices usual = *std::exchange(m_usual_choices, std::nullopt);
    usual.player_count = m_choices.player_count;
    usual.players = m_choices.players;
    usual.persons = m_choices.persons;
    usual.next_person = m_choices.next_person;
    m_choices = std::move(usual);
    std::vector<UiScripts::OpenMenu>& open = m_ui.scripts().openMenus();
    open.erase(std::ranges::find(open, TITLE, &UiScripts::OpenMenu::id), open.end());
    if (has_ended) {
        m_ui.scripts().open(TITLE);
    }
    m_menu.setTime(SDL_GetTicksNS());
}

void RacePage::close() {
    m_ui.scripts().closeMenus();
    m_online.reset();
}

void RacePage::update(Uint64 now_ns, bool is_seen) {
    m_menu.setTime(now_ns);
    m_menu.endIfOver(is_seen);
    m_choices.is_count_fixed = m_online != nullptr;
    if (m_online) {
        m_online->update(now_ns);
        if (m_online->isOver()) {
            const bool did_he = m_online->client().endReason().key == END_LEFT;
            const std::string reason = m_online->endText();
            leaveOnline();
            if (!did_he) {
                showMessage(reason);
            }
        }
    }
    const bool wants_hosts_mods = m_online && !m_online->isHost() && m_online->isConnected();
    if (wants_hosts_mods != m_has_hosts_mods) {
        m_has_hosts_mods = wants_hosts_mods;
        wants_hosts_mods ? m_ui.useHostMods(m_online->client().mods()) : m_ui.useOwnMods();
    }
    openPagesOfGame();
    searchGames(now_ns);
    if (m_online) {
        m_online->setPlayers(m_choices);
        m_online->showNextRace(m_choices, m_settings.bugs);
        m_wants_start = m_online->wantsRace();
    }
}

// The same after every kind of race: the results, the rap sheet, and for a player alone what became of him. That is all he gets if he
// is out. Each page lies over the next one. The Big Game and cop mode have said the last thing in their own way.
void RacePage::openPagesAfterRace(const Rider* player, bool has_ended, bool has_given_up) {
    std::erase_if(m_ui.scripts().openMenus(), [](const UiScripts::OpenMenu& open) {  // online the next race may have come before he had read them
        return std::ranges::find(PAGES_AFTER_RACE, open.id) != std::end(PAGES_AFTER_RACE);
    });
    const bool is_alone = !m_online && m_choices.player_count == 1 && player != nullptr;
    const bool is_out = is_alone && (player->info.busted || player->info.wrecked);
    if (m_choices.big_game) {
        m_big_game.raceLeft(player, has_given_up);
        savePlayers();  // the settings menu may have saved the race's only player as all there are
    } else if (is_out) {
        m_ui.scripts().open(player->info.busted ? "base:busted" : "base:wrecked");
    } else if (has_ended && is_alone && m_choices.mode != GameMode::COP) {
        m_ui.scripts().open("base:race_finished");
    }
    if (has_ended && !is_out) {
        m_ui.scripts().open("base:statistics");
    }
}

void RacePage::raceLeft(const Rider* player, bool has_ended, bool has_given_up) {
    if (m_usual_choices) {
        demoLeft(has_ended);
        return;
    }
    openPagesAfterRace(player, has_ended, has_given_up);
    if (m_online && !m_online->isOver()) {
        m_online->leaveRace();
    }
}
