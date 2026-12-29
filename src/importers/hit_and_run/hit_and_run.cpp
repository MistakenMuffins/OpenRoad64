#include "hit_and_run.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "cars.hpp"
#include "characters.hpp"
#include "core/json.hpp"
#include "debug/log.hpp"
#include "game_disc.hpp"
#include "level.hpp"
#include "race_script.hpp"
#include "races.hpp"
#include "sound_library.hpp"
#include "speech.hpp"

namespace fs = std::filesystem;

namespace {

constexpr const char* GAME = "GHQ";  // how the number of its discs begins; the letter behind it is the country's
constexpr const char* MAPS_MOD = "hit_and_run";
constexpr const char* CARS_MOD = "hit_and_run_cars";
constexpr std::array<const char*, 7> LEVEL_NAMES = {"Level 1: Suburbs", "Level 2: Downtown", "Level 3: Seaside", "Level 4: Suburbs", "Level 5: Downtown", "Level 6: Seaside", "Level 7: Halloween"};
// What its street races have, by turns. The files in our mod, and in the game's list.
constexpr std::array<std::pair<const char*, const char*>, 2> RACE_SONGS = {{{"song_burning_rubber", "sound\\music\\burning_rubber.rsd"}, {"song_streetracer_anthem", "sound\\music\\streetracer_anthem.rsd"}}};
// The files of those that can ride, and their names. The first ones are for the player to choose.
constexpr std::array<std::pair<const char*, const char*>, 33> CHARACTERS = {{
    {"homer", "Homer"}, {"bart", "Bart"}, {"lisa", "Lisa"}, {"marge", "Marge"}, {"apu", "Apu"},
    {"barney", "Barney"}, {"moe", "Moe"}, {"krusty", "Krusty"}, {"ned", "Ned Flanders"}, {"skinne", "Principal Skinner"},
    {"snake", "Snake"}, {"otto", "Otto"}, {"burns", "Mr. Burns"}, {"smithe", "Smithers"}, {"willie", "Groundskeeper Willie"},
    {"cbg", "Comic Book Guy"}, {"nelson", "Nelson"}, {"milhou", "Milhouse"}, {"ralph", "Ralph"}, {"lenny", "Lenny"},
    {"carl", "Carl"}, {"frink", "Professor Frink"}, {"cletus", "Cletus"}, {"grandp", "Grampa"}, {"patty", "Patty"},
    {"selma", "Selma"}, {"kearne", "Kearney"}, {"jimbo", "Jimbo"}, {"dolph", "Dolph"}, {"louie", "Louie"},
    {"gil", "Gil"}, {"hibber", "Dr. Hibbert"}, {"wiggum", "Chief Wiggum"},
}};
constexpr const char* POLICE = "wiggum";
constexpr float CARS_PART = 0.2f, CHARACTERS_PART = 0.2f;  // of all the work

// Which of its cars goes where in our traffic: what is similar, or drives as often.
constexpr std::array<std::pair<const char*, const char*>, 43> TRAFFIC = {{
    {"model_ambulance", "ambul"},
    {"model_car_accent", "compacta"},
    {"model_car_accent_gold", "fone_v"},
    {"model_car_accent_purple", "marge_v"},
    {"model_car_accent_red", "lisa_v"},
    {"model_car_aerostar", "minivana"},
    {"model_car_beetle", "krust_v"},
    {"model_car_blazer", "suva"},
    {"model_car_blazer_brown", "cletu_v"},
    {"model_car_blazer_red", "elect_v"},
    {"model_car_bmw", "ccurator"},
    {"model_car_bmw_blue", "csedan"},
    {"model_car_bmw_dark_blue", "smith_v"},
    {"model_car_bmw_red", "burns_v"},
    {"model_car_corvette", "sportsb"},
    {"model_car_crx", "cnerd"},
    {"model_car_crx_green", "comic_v"},
    {"model_car_crx_red", "apu_v"},
    {"model_car_eagle", "sedanb"},
    {"model_car_eclipse", "sportsa"},
    {"model_car_eclipse_green", "bart_v"},
    {"model_car_eclipse_purple", "frink_v"},
    {"model_car_golf", "tt"},
    {"model_car_golf_blue", "moe_v"},
    {"model_car_golf_teal", "skinn_v"},
    {"model_car_mustang", "homer_v"},
    {"model_car_mustang_blue", "snake_v"},
    {"model_car_mustang_purple", "honor_v"},
    {"model_car_police", "cpolice"},
    {"model_car_ram", "fishtruc"},
    {"model_car_ram_dark_red", "cvan"},
    {"model_car_ram_red", "pizza"},
    {"model_car_ranger", "pickupa"},
    {"model_car_ranger_blue", "nuctruck"},
    {"model_car_ranger_red", "willi_v"},
    {"model_car_taxi", "taxia"},
    {"model_car_wagon", "wagona"},
    {"model_car_wagon_2", "sedana"},
    {"model_car_wagon_green", "famil_v"},
    {"model_car_wagon_turquoise", "gramp_v"},
    {"model_dump_truck_2", "garbage"},
    {"model_truck_hot_dog", "icecream"},
    {"model_truck_container_light", "ccola"},
}};

Json text(std::string value) { return Json{std::move(value)}; }
Json number(double value) { return Json{value}; }
Json inCentimetres(float metres) { return number(std::round(static_cast<double>(metres) * 100) / 100); }

// The game's axes to those of our worlds: x is ahead there, y to the left and z up.
Json placeOf(const Vec3f& place) { return Json{Json::List{inCentimetres(place.z), inCentimetres(-place.x), inCentimetres(place.y)}}; }

// It must not be sent to others: it is made from a game that they may not have.
Json::Object description(const char* id, const char* name, const char* kind) {
    return {{"id", text(id)}, {"version", number(1)}, {"name", text(name)}, {"kind", text(kind)}, {"needs", Json{Json::List{text("base")}}}, {"shared", Json{false}}};
}

Json raceEntry(const StreetRace& race) {
    Json::List points;
    for (const Vec3f& place : race.way) {
        points.push_back(placeOf(place));
    }
    return Json{Json::Object{{"name", text(race.name)}, {"loop", Json{race.is_loop}}, {"width", inCentimetres(race.width)}, {"points", Json{std::move(points)}}}};
}

void writeLevel(GameDisc& disc, int number, const fs::path& mod) {
    const Level level(disc, number);
    if (level.files().empty()) {
        throw ImportProblem(IMPORT_DAMAGED, "level " + std::to_string(number) + " isn't on the disc");
    }
    const std::string name = "level_" + std::to_string(number);
    const std::vector<StreetRace> races = streetRacesOf(disc, level, number);
    if (races.empty()) {
        throw ImportProblem(IMPORT_DAMAGED, name + " has no races");
    }
    Json::List entries;
    std::vector<std::vector<Vec3f>> ways;
    for (const StreetRace& race : races) {
        entries.push_back(raceEntry(race));
        ways.push_back(race.way);
        if (race.is_loop) {
            ways.back().push_back(race.way.front());
        }
    }
    const GlbWriter seen = level.seenGround();
    writeImported(mod / "models" / (name + "_ground.glb"), seen.write("ground"));
    writeImported(mod / "models" / (name + "_solid.glb"), level.solidGround(seen).write("solid"));
    writeImported(mod / "images" / (name + ".png"), writePng(level.overview(ways)));
    Json::Object surfaces;
    for (const char* const surface : {"road", "grass", "dirt", "water", "rock", "building", "wall"}) {
        surfaces.emplace_back(surface, text(surface));
    }
    const Json map{Json::Object{{"name", text(LEVEL_NAMES[static_cast<std::size_t>(number - 1)])},
                                {"picture", text("images/" + name + ".png")},
                                {"ground", Json{Json::List{text("models/" + name + "_ground.glb")}}},
                                {"solid", Json{Json::List{text("models/" + name + "_solid.glb")}}},
                                {"surfaces", Json{std::move(surfaces)}},
                                {"races", Json{std::move(entries)}}}};
    writeImported(mod / "maps" / ("map_" + name + ".json"), writeJson(map));
}

void writeCars(GameDisc& disc, const fs::path& output, ImportProgress& progress, float from) {
    std::map<std::string, std::string> cars;
    const std::vector<std::string> names = carNames(disc);
    for (std::size_t i = 0; i < names.size(); i++) {
        progress.reach(from + (1 - from) * static_cast<float>(i) / static_cast<float>(names.size()));
        if (std::optional<std::string> car = readCar(disc, names[i])) {
            writeImported(output / MAPS_MOD / "models" / ("model_car_" + names[i] + ".glb"), *car);
            cars[names[i]] = std::move(*car);
        } else {
            LOG_WARNING("import", "the car {} is left out", names[i]);
        }
    }
    Json::Object replaced;
    for (const auto& [ours, theirs] : TRAFFIC) {
        if (const auto car = cars.find(theirs); car != cars.end()) {
            replaced.emplace_back(std::string("base:") + ours, text(std::string(CARS_MOD) + ":" + ours));
            writeImported(output / CARS_MOD / "models" / (std::string(ours) + ".glb"), car->second);
        }
    }
    Json::Object mod = description(CARS_MOD, "The Simpsons: Hit & Run, cars", "visual");
    mod.emplace_back("replaces", Json{std::move(replaced)});
    writeImported(output / CARS_MOD / "mod.json", writeJson(Json{std::move(mod)}));
}

// The sounds of all that somebody says, and which of them go with what: as the script wants to know it, and the groups of them for his cries.
std::string writeSpeech(const SoundLibrary& library, const fs::path& mod, const std::string& character, Json::Object& groups) {
    std::set<std::string> written;
    std::string list;
    for (const auto& [event, lines] : speechOf(library, character)) {
        Json::List sounds;
        list += "    " + event + " = {";
        for (const SpokenLine& line : lines) {
            if (written.insert(line.sound).second) {
                writeImported(mod / "sounds" / (line.sound + ".wav"), library.read(line.name));
            }
            sounds.push_back(text(std::string(MAPS_MOD) + ":" + line.sound));
            list += std::format(" {{ \"{}\", {:.1f} }},", line.sound, line.seconds);
        }
        list += " },\n";
        if (event == "light" || event == "hard" || event == "knocked_out") {
            groups.emplace_back(std::string(MAPS_MOD) + ":" + character + "_" + event, Json{std::move(sounds)});
        }
    }
    return list.empty() ? "" : "SPEECH." + character + " = {\n" + list + "}\n";
}

// Their models and voices, the script that lets them ride, and what the player can choose.
void writeCharacters(GameDisc& disc, const fs::path& mod, ImportProgress& progress, float from, Json::Object& mod_description) {
    const CharacterReader reader(disc);
    const SoundLibrary dialog(disc, "dialog.rcf");
    Json::Object words = {{"hit_and_run.player", text("You ride as")},
                          {"hit_and_run.player.help", text("Who you are in the street races.")},
                          {"hit_and_run.player.usual", text("Your usual rider")},
                          {"hit_and_run.player.random", text("Somebody else each time")},
                          {"hit_and_run.others", text("The others are from Springfield")},
                          {"hit_and_run.voices", text("They speak with their own voices")},
                          {"hit_and_run.everywhere", text("On the game's own tracks too")}};
    const auto choice = [](const std::string& value) {
        return Json{Json::Object{{"value", text(value)}, {"label_key", text("hit_and_run.player." + value)}}};
    };
    Json::List choices = {choice("usual"), choice("random")};
    std::string names, speech;
    Json::Object groups;
    for (std::size_t i = 0; i < CHARACTERS.size(); i++) {
        progress.reach(from + CHARACTERS_PART * static_cast<float>(i) / static_cast<float>(CHARACTERS.size()));
        const std::string name = CHARACTERS[i].first;
        const std::optional<std::string> sport = reader.read(name, Seat::SPORT), cruiser = reader.read(name, Seat::CRUISER);
        if (!sport || !cruiser) {
            LOG_WARNING("import", "the character {} is left out", name);
            continue;
        }
        writeImported(mod / "models" / ("model_rider_" + name + "_sport.glb"), *sport);
        writeImported(mod / "models" / ("model_rider_" + name + "_cruiser.glb"), *cruiser);
        names += (names.empty() ? "\"" : ", \"") + name + "\"";
        choices.push_back(choice(name));
        speech += writeSpeech(dialog, mod, name, groups);
        words.emplace_back("hit_and_run.player." + name, text(CHARACTERS[i].second));
    }
    const auto option = [](const char* id, const char* kind, Json usual) {
        return Json::Object{{"id", text(id)}, {"kind", text(kind)}, {"label_key", text(std::string("hit_and_run.") + id)}, {"default", std::move(usual)}};
    };
    Json::Object player = option("player", "choice", text(CHARACTERS.front().first));
    player.emplace_back("help_key", text("hit_and_run.player.help"));
    player.emplace_back("choices", Json{std::move(choices)});
    mod_description.emplace_back("options", Json{Json::List{Json{std::move(player)}, Json{option("others", "switch", Json{true})}, Json{option("voices", "switch", Json{true})},
                                                              Json{option("everywhere", "switch", Json{false})}}});
    mod_description.emplace_back("sound_groups", Json{std::move(groups)});
    writeImported(mod / "lang" / "en.json", writeJson(Json{std::move(words)}));
    writeImported(mod / "main.lua", "local CHARACTERS = { " + names + " }\nlocal POLICE = \"" + POLICE + "\"\nlocal SPEECH = {}\n" + speech + "\n" + RACE_SCRIPT);
}

void run(const fs::path& file, const fs::path& output, ImportProgress& progress) {
    GameDisc disc(file, GAME);
    const auto count = static_cast<int>(LEVEL_NAMES.size());
    for (int i = 0; i < count; i++) {
        progress.reach((1 - CARS_PART - CHARACTERS_PART) * static_cast<float>(i) / static_cast<float>(count));
        writeLevel(disc, i + 1, output / MAPS_MOD);
    }
    writeCars(disc, output, progress, 1 - CARS_PART);
    const SoundLibrary music(disc, "music.rcf");
    for (const auto& [ours, theirs] : RACE_SONGS) {
        writeImported(output / MAPS_MOD / "songs" / (std::string(ours) + ".wav"), music.read(theirs));
    }
    Json::Object mod = description(MAPS_MOD, "The Simpsons: Hit & Run", "gameplay");
    writeCharacters(disc, output / MAPS_MOD, progress, 1 - CARS_PART - CHARACTERS_PART, mod);
    writeImported(output / MAPS_MOD / "mod.json", writeJson(Json{std::move(mod)}));
}

}  // namespace

Importer hitAndRunImporter() { return {"The Simpsons: Hit & Run", "import.hit_and_run.help", "import.hit_and_run.file", "iso;gcm", {MAPS_MOD, CARS_MOD}, run}; }
