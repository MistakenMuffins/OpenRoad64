#include "map_set.hpp"

#include <algorithm>
#include <format>
#include <string_view>

#include "debug/log.hpp"

namespace {

constexpr std::string_view FOLDER = "maps/", START = "map_", END = ".json", RACE = "_race_";

std::optional<ModMap> readModMap(const Mod& mod, const std::string& path, const std::string& text, std::span<const Mod> mods) {
    const std::string where = mod.info.id + "/" + path;
    const std::string name = path.substr(FOLDER.size(), path.size() - FOLDER.size() - END.size());
    const std::optional<TextId> id = TextId::parse(mod.info.id + ":" + name);
    if (!id || !name.starts_with(START) || name.find(RACE) != std::string::npos) {
        LOG_ERROR("worlds", "{}: a map's file has to be called {}{}something{}", where, FOLDER, START, END);
        return std::nullopt;
    }
    std::vector<std::string> problems;
    std::optional<MapFile> file = readMap(text, problems);
    for (const std::string& problem : problems) {
        LOG_ERROR("worlds", "{}: {}", where, problem);
    }
    if (!file) {
        return std::nullopt;
    }
    ModMap map;
    map.id = *id;
    std::uint32_t checksum = checksumOf(id->text()) * 16777619u ^ checksumOf(text);
    std::vector<std::string> grounds = file->grounds;
    grounds.insert(grounds.end(), file->solids.begin(), file->solids.end());
    for (const std::string& ground : grounds) {
        const auto found = mod.files.find(ground);
        if (found == mod.files.end() || !ground.ends_with(".glb")) {
            LOG_ERROR("worlds", "{}: the mod has no ground {}", where, ground);
            return std::nullopt;
        }
        map.grounds.push_back(std::make_shared<const std::string>(found->second));
        checksum = checksum * 16777619u ^ checksumOf(found->second);
    }
    if (!file->picture.empty() && (!mod.files.contains(file->picture) || !file->picture.ends_with(".png"))) {
        LOG_ERROR("worlds", "{}: the mod has no picture {}, which has to be a .png", where, file->picture);
        file->picture.clear();
    }
    map.things = withModels({.mod = mod.info.id, .world = file->world, .checksum = checksum, .models = {}}, mods);
    map.file = std::move(*file);
    return map;
}

}  // namespace

namespace {

// `track`: null for all.
std::vector<ModMap> readMaps(std::span<const Mod> mods, const TextId* track) {
    std::vector<ModMap> maps;
    for (const Mod& mod : mods) {
        for (auto file = mod.files.lower_bound(std::string(FOLDER)); file != mod.files.end() && file->first.starts_with(FOLDER); ++file) {
            if (!file->first.ends_with(END)) {
                continue;
            }
            const std::string_view name = std::string_view(file->first).substr(FOLDER.size(), file->first.size() - FOLDER.size() - END.size());
            if (track != nullptr && !track->text().starts_with(std::format("{}:{}{}", mod.info.id, name, RACE))) {
                continue;
            }
            if (mod.info.kind != ModKind::GAMEPLAY) {
                LOG_ERROR("worlds", "{}: only a gameplay mod can have maps", mod.info.id);
                break;
            }
            if (std::optional<ModMap> map = readModMap(mod, file->first, file->second, mods)) {
                maps.push_back(std::move(*map));
            }
        }
    }
    return maps;
}

}  // namespace

std::vector<ModMap> mapsOf(std::span<const Mod> mods) { return readMaps(mods, nullptr); }
std::vector<ModMap> mapsWith(std::span<const Mod> mods, const TextId& track) { return readMaps(mods, &track); }

std::vector<Mod> onlyWorldsAndMap(std::span<const Mod> mods, const TextId& track) {
    std::vector<Mod> only = onlyWorlds(mods);
    const auto add = [&](const std::string& id, const std::string& path) {
        const auto from = std::ranges::find(mods, id, [](const Mod& mod) { return mod.info.id; });
        const auto file = from->files.find(path);
        if (file == from->files.end()) {
            return;
        }
        auto to = std::ranges::find(only, id, [](const Mod& mod) { return mod.info.id; });
        if (to == only.end()) {
            Mod copy;
            copy.info = {id, from->info.version, from->info.kind, 0, {}};
            copy.name = from->name;
            to = only.insert(only.end(), std::move(copy));
        }
        to->files.insert(*file);
    };
    for (const ModMap& map : mapsWith(mods, track)) {
        const std::string& mod = map.things.mod;
        add(mod, std::string(FOLDER) + map.id.text().substr(mod.size() + 1) + std::string(END));
        std::ranges::for_each(map.file.grounds, [&](const std::string& ground) { add(mod, ground); });
        std::ranges::for_each(map.file.solids, [&](const std::string& solid) { add(mod, solid); });
        add(mod, map.file.picture);
        for (const OwnModel& model : map.things.models) {
            add(model.mod, model.path);
        }
    }
    return only;
}

TextId mapTrackId(const TextId& map, std::size_t race) { return TextId::parse(std::format("{}{}{}", map.text(), RACE, race + 1)).value_or(TextId()); }

const ModMap* mapOfTrack(std::span<const ModMap> maps, const TextId& track) {
    const auto found = std::ranges::find_if(maps, [&](const ModMap& map) { return track.text().starts_with(map.id.text() + std::string(RACE)); });
    return found != maps.end() ? &*found : nullptr;
}

std::optional<MapGround> groundOf(const ModMap& map, const PngReader* read_png, const std::vector<ObjectKind>& kinds) {
    std::vector<GlbModel> grounds;
    std::string problem;
    for (std::size_t i = 0; i < map.grounds.size(); i++) {
        std::optional<GlbModel> ground = read_png != nullptr ? readGlb(*map.grounds[i], *read_png, problem, {}, GROUND_LIMITS) : checkGlb(*map.grounds[i], problem, {}, GROUND_LIMITS);
        if (!ground) {
            LOG_ERROR("worlds", "{}, {}: {}", map.id.text(), i < map.file.grounds.size() ? map.file.grounds[i] : map.file.solids[i - map.file.grounds.size()], problem);
            return std::nullopt;
        }
        grounds.push_back(std::move(*ground));
    }
    std::optional<WorldMap> world = buildGround(map.id, map.file, grounds, kinds, problem);
    if (!world) {
        LOG_ERROR("worlds", "{}: {}", map.id.text(), problem);
        return std::nullopt;
    }
    MapGround result = {std::move(*world), {}};
    for (std::size_t i = 0; i < map.file.grounds.size() && read_png != nullptr; i++) {
        for (std::size_t texture = 0; texture < grounds[i].textures.size(); texture++) {
            result.textures.add(groundTexture(map.id, i, texture), std::move(grounds[i].textures[texture]));
        }
    }
    return result;
}

void addRaces(const WorldMap& world, ContentList<Track>& tracks, const ModMap& map) {
    for (std::size_t i = 0; i < map.file.races.size(); i++) {
        const WorldRoad& race = map.file.races[i];
        if (const std::optional<Track> track = trackOf(race, shapeRoad(world, race))) {
            tracks.add(mapTrackId(map.id, i), *track);
        } else {
            LOG_ERROR("worlds", "{}: the race '{}' is shorter than {} metres", map.id.text(), race.name, SHORTEST_RACE);
        }
    }
}
