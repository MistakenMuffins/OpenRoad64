#include "added_world.hpp"

#include "added_props.hpp"
#include "debug/log.hpp"
#include "road_ground.hpp"

namespace {

std::uint32_t mixed(std::uint32_t sum, std::span<const char> bytes) {
    for (const char byte : bytes) {
        sum = (sum ^ static_cast<std::uint8_t>(byte)) * 16777619u;
    }
    return sum;
}

}  // namespace

std::vector<ModWorld> worldsOf(std::span<const Mod> mods) {
    std::vector<ModWorld> worlds;
    for (const Mod& mod : mods) {
        const auto file = mod.files.find(WORLD_FILE);
        if (file == mod.files.end()) {
            continue;
        }
        if (mod.info.kind != ModKind::GAMEPLAY) {
            LOG_ERROR("worlds", "{}: only a gameplay mod can have a {}", mod.info.id, WORLD_FILE);
            continue;
        }
        std::string error;
        std::optional<WorldFile> world = readWorld(file->second, error);
        if (!world) {
            LOG_ERROR("worlds", "{}/{}: {}", mod.info.id, WORLD_FILE, error);
        } else if (!world->isEmpty()) {
            constexpr std::uint32_t FIRST = 2166136261u;
            worlds.push_back({mod.info.id, std::move(*world), mixed(mixed(FIRST, mod.info.id), file->second)});
        }
    }
    return worlds;
}

TextId trackIdOf(const std::string& mod, std::size_t road) { return TextId::parse(mod + ":road_" + std::to_string(road + 1)).value_or(TextId()); }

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
    for (const ModWorld& from : worlds) {
        for (std::size_t i = 0; i < from.world.roads.size(); i++) {
            const WorldRoad& road = from.world.roads[i];
            const RoadShape shape = shapeRoad(map, road);
            if (shape.sections.empty()) {
                continue;
            }
            added.roads.push_back(meshOfRoad(map, road, shape));
            added.roads.back().number = i;
            layRoad(map, shape, static_cast<int>(added.roads.size()), change);
            if (const std::optional<Track> track = road.is_race ? trackOf(road, shape) : std::nullopt) {
                if (!added.tracks_before) {
                    added.tracks_before = tracks;
                }
                tracks.add(trackIdOf(from.mod, i), *track);
            }
        }
        std::size_t left_out = 0;
        for (const WorldProp& prop : from.world.props) {
            left_out += addProp(map, prop, change) ? 0 : 1;
        }
        LOG_INFO("worlds", "{}: {} props and {} roads", from.mod, from.world.props.size() - left_out, from.world.roads.size());
        if (left_out > 0) {
            LOG_WARNING("worlds", "{}: {} props left out: nothing solid looks like that, or there is no ground", from.mod, left_out);
        }
    }
    return added;
}

void removeWorlds(WorldMap& map, ContentList<Track>& tracks, AddedWorlds& added) {
    for (auto& [number, cell] : added.cells_before) {
        map.cells[number] = std::move(cell);
    }
    if (added.tracks_before) {
        tracks = std::move(*added.tracks_before);
    }
    added = {};
    map.added = 0;
}
