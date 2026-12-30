#include "added_world.hpp"

#include <algorithm>
#include <numeric>
#include <set>
#include <string_view>

#include "added_props.hpp"
#include "assets/mod_assets.hpp"
#include "debug/log.hpp"
#include "road_ground.hpp"
#include "road_lamps.hpp"

namespace {

std::uint32_t mixed(std::uint32_t sum, std::span<const char> bytes) {
    for (const char byte : bytes) {
        sum = (sum ^ static_cast<std::uint8_t>(byte)) * 16777619u;
    }
    return sum;
}

std::vector<ModWorld> readWorlds(std::span<const Mod> mods, bool all_models) {
    constexpr std::uint32_t FIRST = 2166136261u;
    std::vector<ModWorld> worlds;
    for (const Mod& mod : mods) {
        const auto file = mod.files.find(WORLD_FILE);
        if (mod.info.kind != ModKind::GAMEPLAY) {
            if (file != mod.files.end()) {
                LOG_ERROR("worlds", "{}: only a gameplay mod can have a {}", mod.info.id, WORLD_FILE);
            }
            continue;
        }
        ModWorld from = {.mod = mod.info.id, .world = {}, .checksum = mixed(FIRST, mod.info.id), .models = {}};
        if (file != mod.files.end()) {
            std::vector<std::string> problems;
            std::optional<WorldFile> world = readWorld(file->second, problems);
            for (const std::string& problem : problems) {
                LOG_ERROR("worlds", "{}/{}: {}; left out", mod.info.id, WORLD_FILE, problem);
            }
            from.world = std::move(world).value_or(WorldFile());
            from.checksum = mixed(from.checksum, file->second);
        }
        if (!from.world.isEmpty() || (all_models && !modelsIn(mod).empty())) {
            worlds.push_back(std::move(from));
        }
    }
    return worlds;
}

// As in the file, but a road that is hooked onto another one comes behind it.
std::vector<std::size_t> layingOrder(const std::vector<WorldRoad>& roads) {
    std::vector<std::size_t> order, waiting(roads.size());
    std::iota(waiting.begin(), waiting.end(), std::size_t(0));
    while (!waiting.empty()) {
        const auto isWaiting = [&](const std::optional<RoadHook>& hook) { return hook && !hook->road.empty() && std::ranges::find(waiting, hook->road, [&](std::size_t i) { return roads[i].name; }) != waiting.end(); };
        auto next = std::ranges::find_if(waiting, [&](std::size_t i) { return !isWaiting(roads[i].start_hook) && !isWaiting(roads[i].end_hook); });
        next = next != waiting.end() ? next : waiting.begin();  // they go round in a ring
        order.push_back(*next);
        waiting.erase(next);
    }
    return order;
}

const Mod* findMod(std::span<const Mod> mods, std::string_view id) {
    const auto found = std::ranges::find(mods, id, [](const Mod& mod) -> std::string_view { return mod.info.id; });
    return found != mods.end() ? &*found : nullptr;
}

std::optional<OwnModel> loadModel(const TextId& id, std::span<const Mod> mods, std::span<const ModWorld> worlds) {
    const ModAsset asset = findModAsset(mods, id);
    if (asset.mod == nullptr) {
        LOG_ERROR("worlds", "no mod has the model {}: whatever looks like that is left out", id.text());
        return std::nullopt;
    }
    OwnModel model;
    model.id = id;
    model.mod = asset.mod->info.id;
    model.path = asset.path;
    // Only the mod itself says what its models are like.
    const auto owner = std::ranges::find(worlds, model.mod, &ModWorld::mod);
    if (owner != worlds.end()) {
        const auto object = std::ranges::find(owner->world.objects, id, &WorldModel::model);
        model.object = object != owner->world.objects.end() ? std::optional(*object) : std::nullopt;
    }
    std::string problem;
    const std::optional<ObjectKind> kind = kindOf(id, asset.mod->files.at(asset.path), model.object ? &*model.object : nullptr, problem);
    if (!kind) {
        LOG_ERROR("worlds", "{}/{}: {}; whatever looks like that is left out", model.mod, asset.path, problem);
        return std::nullopt;
    }
    model.kind = *kind;
    model.glb = std::make_shared<const std::string>(asset.mod->files.at(asset.path));
    return model;
}

// Finds the models of all these worlds.
std::vector<ModWorld> completed(std::vector<ModWorld> worlds, std::span<const Mod> mods, bool all_models) {
    std::set<TextId> seen;
    for (ModWorld& from : worlds) {
        const auto add = [&](const TextId& id) {
            if (id.mod() != "base" && seen.insert(id).second) {
                if (std::optional<OwnModel> model = loadModel(id, mods, worlds)) {
                    from.checksum = mixed(mixed(from.checksum, id.text()), *model->glb);
                    from.models.push_back(std::move(*model));
                }
            }
        };
        std::ranges::for_each(from.world.objects, add, &WorldModel::model);
        std::ranges::for_each(from.world.props, add, &WorldProp::model);
        if (const Mod* const mod = all_models ? findMod(mods, from.mod) : nullptr) {
            std::ranges::for_each(modelsIn(*mod), add);
        }
    }
    return worlds;
}

}  // namespace

std::vector<ModWorld> worldsOf(std::span<const Mod> mods) { return completed(readWorlds(mods, false), mods, false); }
std::vector<ModWorld> worldsWithAllModels(std::span<const Mod> mods) { return completed(readWorlds(mods, true), mods, true); }

ModWorld withModels(ModWorld world, std::span<const Mod> mods) {
    std::vector<ModWorld> worlds;
    worlds.push_back(std::move(world));
    return std::move(completed(std::move(worlds), mods, false).front());
}

std::uint32_t checksumOf(std::string_view bytes) { return mixed(2166136261u, bytes); }

std::vector<Mod> onlyWorlds(std::span<const Mod> mods) {
    std::map<std::string, std::set<std::string>> files;  // by mod
    for (const ModWorld& world : worldsOf(mods)) {
        files[world.mod].insert(WORLD_FILE);
        for (const OwnModel& model : world.models) {
            files[model.mod].insert(model.path);
        }
    }
    std::vector<Mod> only;
    for (const Mod& mod : mods) {
        const auto needed = files.find(mod.info.id);
        if (needed != files.end()) {
            Mod& copy = only.emplace_back();
            copy.info = {mod.info.id, mod.info.version, mod.info.kind, 0, {}};
            copy.name = mod.name;
            for (const std::string& path : needed->second) {
                if (const auto file = mod.files.find(path); file != mod.files.end()) {
                    copy.files.insert(*file);
                }
            }
        }
    }
    return only;
}

TextId trackIdOf(const std::string& mod, std::size_t road) { return TextId::parse(mod + ":road_" + std::to_string(road + 1)).value_or(TextId()); }

TextId raceIdOf(const std::string& mod, std::size_t race) { return TextId::parse(mod + ":race_" + std::to_string(race + 1)).value_or(TextId()); }

std::vector<CustomRace> racesOf(std::span<const ModWorld> worlds) {
    std::vector<CustomRace> races;
    for (const ModWorld& from : worlds) {
        for (std::size_t i = 0; i < from.world.races.size(); i++) {
            races.push_back({raceIdOf(from.mod, i), from.world.races[i]});
        }
    }
    return races;
}

namespace {

// The lamps of all of a mod's roads. A road may cross another one, so they come when all roads are there.
std::vector<WorldProp> lampsOf(const WorldMap& map, const ModWorld& from, std::span<const LaidRoad> laid) {
    std::vector<WorldProp> lamps;
    for (const LaidRoad& road : laid) {
        if (const std::optional<RoadLamps>& wanted = from.world.roads[road.number].lamps) {
            const std::vector<WorldProp> along = lampsAlong(map, *wanted, *road.shape);
            lamps.insert(lamps.end(), along.begin(), along.end());
        }
    }
    if (lamps.size() > WorldFile::MOST_PROPS) {
        LOG_WARNING("worlds", "{}: more than {} lamps along its roads", from.mod, WorldFile::MOST_PROPS);
        lamps.resize(WorldFile::MOST_PROPS);
    }
    return lamps;
}

std::string_view textOf(RouteProblem problem) {
    switch (problem) {
        case RouteProblem::NONE: break;
        case RouteProblem::TOO_FEW_POINTS: return "needs at least two points";
        case RouteProblem::NO_WAY: return "no road leads to one of its points";
        case RouteProblem::TOO_SHORT: return "is too short";
        case RouteProblem::CROSSES_ITSELF: return "comes by its start or finish twice, or ends where the road does";
    }
    return "";
}

void addRacesOf(const WorldMap& map, ContentList<Track>& tracks, const ModWorld& from, AddedWorlds& added) {
    for (std::size_t i = 0; i < from.world.races.size(); i++) {
        const WorldRace& race = from.world.races[i];
        RaceRoute route = findRoute(map.roads, added.joined, race);
        if (!route.track) {
            LOG_WARNING("worlds", "{}: the race {} {}; left out", from.mod, race.name, textOf(route.problem));
            continue;
        }
        if (!added.tracks_before) {
            added.tracks_before = tracks;
        }
        tracks.add(raceIdOf(from.mod, i), *route.track);
    }
}

}  // namespace

std::uint32_t checksumOf(std::span<const ModWorld> worlds) {
    std::uint32_t sum = 0;
    for (const ModWorld& from : worlds) {
        sum = (sum ^ from.checksum) * 16777619u | 1;
    }
    return sum;
}

AddedWorlds addWorlds(WorldMap& map, ContentList<Track>& tracks, std::span<const ModWorld> worlds) {
    AddedWorlds added;
    added.checksum = map.added = checksumOf(worlds);
    const CellToChange change = [&](std::size_t number) -> WorldCell& {
        added.cells_before.try_emplace(number, map.cells[number]);
        return map.cells[number];
    };
    // First all models, as a mod can place those of another one.
    for (const ModWorld& from : worlds) {
        for (const OwnModel& model : from.models) {
            added.kinds_before = added.kinds_before.value_or(map.object_kinds.size());
            map.object_kinds.push_back(model.kind);
        }
    }
    for (const ModWorld& from : worlds) {
        const std::size_t first_laid = added.laid.size();
        for (const std::size_t i : layingOrder(from.world.roads)) {
            const WorldRoad& road = from.world.roads[i];
            const RoadShape shape = shapeRoad(map, road, std::span(added.laid).subspan(first_laid));
            if (shape.sections.empty()) {
                continue;
            }
            if ((road.start_hook && !shape.start_mouth) || (road.end_hook && !shape.end_mouth)) {
                LOG_WARNING("worlds", "{}: where the road {} is hooked there is no road any more, or no room for it", from.mod, road.name);
            }
            added.roads.push_back(meshOfRoad(map, road, shape));
            added.roads.back().mod = from.mod;
            added.roads.back().number = i;
            layRoad(map, shape, static_cast<int>(added.roads.size()), change);
            added.laid.push_back({from.mod, i, road.name, lookOf(road), road.color, std::make_shared<const RoadShape>(shape)});
            if (const std::optional<Track> track = road.is_race ? trackOf(road, shape) : std::nullopt) {
                if (!added.tracks_before) {
                    added.tracks_before = tracks;
                }
                tracks.add(trackIdOf(from.mod, i), *track);
            }
        }
        for (const WorldZone& zone : from.world.zones) {
            map.zones.push_back({zone.id, zone.position, zone.radius, zone.height});
        }
        std::map<std::string, std::size_t> left_out;  // how many, by why
        std::size_t placed = 0;
        const auto place = [&](const WorldProp& prop) {
            if (addProp(map, prop, change)) {
                added.props.push_back({from.mod, prop.model, prop.position});
                placed++;
            } else {
                left_out[solidKindOf(map, prop.model) ? "outside of the world" : prop.model.text() + " isn't there, or nothing beside the roads looks so"]++;
            }
        };
        std::ranges::for_each(from.world.props, place);
        std::ranges::for_each(lampsOf(map, from, std::span(added.laid).subspan(first_laid)), place);
        LOG_INFO("worlds", "{}: {} props, {} roads, {} zones and {} models of its own", from.mod, placed, from.world.roads.size(), from.world.zones.size(), from.models.size());
        for (const auto& [why, count] : left_out) {
            LOG_WARNING("worlds", "{}: {} props left out: {}", from.mod, count, why);
        }
    }
    if (std::ranges::any_of(worlds, [](const ModWorld& from) { return !from.world.races.empty(); })) {
        if (!added.laid.empty()) {
            added.joined = joinRoads(map.roads, added.laid);
        }
        for (const ModWorld& from : worlds) {
            addRacesOf(map, tracks, from, added);
        }
    }
    return added;
}

void removeWorlds(WorldMap& map, ContentList<Track>& tracks, AddedWorlds& added) {
    for (auto& [number, cell] : added.cells_before) {
        map.cells[number] = std::move(cell);
    }
    if (added.kinds_before) {
        map.object_kinds.resize(*added.kinds_before);
    }
    if (added.tracks_before) {
        tracks = std::move(*added.tracks_before);
    }
    added = {};
    map.zones.clear();
    map.added = 0;
}
