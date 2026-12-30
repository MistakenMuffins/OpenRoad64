#include "game/race/race_content.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <string_view>

#include "game/core/float_mode.hpp"
#include "game/physics/ground.hpp"
#include "game/race/road_map.hpp"
#include "game/race/track_path.hpp"

namespace {

// The keys are written out whole, so that a search for one finds it.
struct Name {
    std::string_view id;
    std::string_view key;
};
constexpr Name NAMES[] = {
    {"base:bike_dumoto_500", "bike.dumoto_500"},
    {"base:bike_firecracker_400", "bike.firecracker_400"},
    {"base:bike_firecracker_650", "bike.firecracker_650"},
    {"base:bike_dumoto_600", "bike.dumoto_600"},
    {"base:bike_firecracker_700", "bike.firecracker_700"},
    {"base:bike_dumoto_750", "bike.dumoto_750"},
    {"base:bike_firecracker_900", "bike.firecracker_900"},
    {"base:bike_dumoto_959", "bike.dumoto_959"},
    {"base:bike_firecracker_1300", "bike.firecracker_1300"},
    {"base:bike_dumoto_1100", "bike.dumoto_1100"},
    {"base:bike_rattler_600", "bike.rattler_600"},
    {"base:bike_razorback_650", "bike.razorback_650"},
    {"base:bike_rattler_800", "bike.rattler_800"},
    {"base:bike_razorback_750", "bike.razorback_750"},
    {"base:bike_rattler_950", "bike.rattler_950"},
    {"base:bike_razorback_900", "bike.razorback_900"},
    {"base:bike_rattler_1100", "bike.rattler_1100"},
    {"base:bike_razorback_1200", "bike.razorback_1200"},
    {"base:bike_rattler_1500", "bike.rattler_1500"},
    {"base:bike_razorback_1600", "bike.razorback_1600"},
    {"base:bike_scootster_125", "bike.scootster_125"},
    {"base:bike_dmg_750", "bike.dmg_750"},
    {"base:bike_executioner", "bike.executioner"},
    {"base:bike_hammerhead", "bike.hammerhead"},
    {"base:bike_police_scooter", "bike.police_scooter"},
    {"base:bike_police_city", "bike.police_city"},
    {"base:bike_police", "bike.police"},
    {"base:bike_police_cruiser", "bike.police_cruiser"},
    {"base:bike_police_sport", "bike.police_sport"},
    {"base:track_milk_run", "track.milk_run"},
    {"base:track_bumps_n_jumps", "track.bumps_n_jumps"},
    {"base:track_merry_go_round", "track.merry_go_round"},
    {"base:track_hard_way", "track.hard_way"},
    {"base:track_cakewalk", "track.cakewalk"},
    {"base:track_bayside", "track.bayside"},
    {"base:track_rush_hour", "track.rush_hour"},
    {"base:track_bridge_toll", "track.bridge_toll"},
    {"base:track_dangerous_detour", "track.dangerous_detour"},
    {"base:track_tunnel_of_love", "track.tunnel_of_love"},
    {"base:track_the_scenic_route", "track.the_scenic_route"},
    {"base:track_that_dam_race", "track.that_dam_race"},
    {"base:track_easy_rider", "track.easy_rider"},
    {"base:track_swift_impact", "track.swift_impact"},
    {"base:track_twistyland", "track.twistyland"},
    {"base:track_smack_and_run", "track.smack_and_run"},
    {"base:track_wrong_way", "track.wrong_way"},
    {"base:track_the_edge", "track.the_edge"},
    {"base:track_lethal_ascent", "track.lethal_ascent"},
    {"base:track_whacked_out", "track.whacked_out"},
    {"base:track_wilderness_retreat", "track.wilderness_retreat"},
    {"base:track_smooth_ride", "track.smooth_ride"},
    {"base:track_ricochet_run", "track.ricochet_run"},
    {"base:track_widow_maker", "track.widow_maker"},
    {"base:track_beat_down", "track.beat_down"},
    {"base:track_weekend_getaway", "track.weekend_getaway"},
    {"base:track_roadkill", "track.roadkill"},
    {"base:track_the_gauntlet", "track.the_gauntlet"},
    {"base:track_whine_country", "track.whine_country"},
    {"base:track_long_walk_home", "track.long_walk_home"},
    {"base:track_cliffs_of_insanity", "track.cliffs_of_insanity"},
    {"base:track_wrecking_machine", "track.wrecking_machine"},
    {"base:track_carnage", "track.carnage"},
    {"base:track_free_fall", "track.free_fall"},
    {"base:track_bike_mangler", "track.bike_mangler"},
    {"base:track_devious_highway", "track.devious_highway"},
    {"base:track_crash_and_burn", "track.crash_and_burn"},
    {"base:track_marathon", "track.marathon"},
    {"base:track_double_eight", "track.double_eight"},
    {"base:track_pit_of_despair", "track.pit_of_despair"},
    {"base:track_sewers", "track.sewers"},
    {"base:track_figure_eight", "track.figure_eight"},
    {"base:track_gravel_pit", "track.gravel_pit"},
    {"base:track_pretty_blue", "track.pretty_blue"},
    {"base:track_rocket_race", "track.rocket_race"},
    {"base:track_impossible_dream", "track.impossible_dream"},
    {"base:track_the_wall", "track.the_wall"},
    {"base:track_crashmaster_3000", "track.crashmaster_3000"},
    {"base:track_low_earth_orbit", "track.low_earth_orbit"},
    {"base:track_rock_and_roll", "track.rock_and_roll"},
    {"base:track_slow_and_steady", "track.slow_and_steady"},
    {"base:track_grocery_run", "track.grocery_run"},
    {"base:track_i_think_i_can", "track.i_think_i_can"},
    {"base:track_carnage_2", "track.carnage_2"},
    {"base:track_downtown", "track.downtown"},
    {"base:track_country_express", "track.country_express"},
    {"base:track_coastal_tour", "track.coastal_tour"},
    {"base:track_terminal_ride", "track.terminal_ride"},
};

// `other`: for one of a mod's.
std::string nameKey(const TextId& id, const std::string& other = "") {
    for (const Name& name : NAMES) {
        if (name.id == id.text()) {
            return std::string(name.key);
        }
    }
    return other.empty() ? id.text() : other;
}

}  // namespace

// The numbers are those of WorldMap::object_kinds.
std::vector<VehicleModel> vehicleModels(const WorldMap& map) {
    constexpr int FIRST = 216;
    constexpr int TRUCK_END = 258;
    constexpr int LAST_TWO = 293;
    constexpr int AMBULANCE = 247, HOT_DOG_TRUCK = 248;
    constexpr float CM = 0.01f;
    const auto kind_of = [](int object) {
        const auto is_from_to = [&](int first, int last) { return first <= object && object <= last; };
        // The original has no kind for the hot dog truck, as it never drives there.
        if (is_from_to(226, 227) || is_from_to(235, 237) || is_from_to(246, 246) || is_from_to(HOT_DOG_TRUCK, 250)) {
            return VehicleKind::PICKUP_TRUCK;
        }
        if (object == 245) {
            return VehicleKind::POLICE_CAR;
        }
        if (object == AMBULANCE) {
            return VehicleKind::AMBULANCE;
        }
        return is_from_to(255, 257) ? VehicleKind::TRUCK : VehicleKind::CAR;
    };
    std::vector<VehicleModel> models;
    const auto add = [&](int object) {
        const VehicleKind kind = kind_of(object);
        if (object < static_cast<int>(map.object_kinds.size())) {
            const ObjectKind& size = map.object_kinds[static_cast<std::size_t>(object)];
            models.push_back({.object_kind = object,
                              .kind = kind,
                              .height = static_cast<float>(size.height_cm) * CM,
                              .width = static_cast<float>(size.depth_cm) * CM,
                              .length = static_cast<float>(size.width_cm) * CM,
                              .speed_scale = size.speed_scale});
        }
    };
    for (int object = FIRST; object < TRUCK_END; object++) {
        add(object);
    }
    add(LAST_TWO);
    add(LAST_TWO + 1);
    return models;
}

namespace {

RoadThings roadThings(const WorldMap& map) {
    RoadThings things;
    for (std::size_t cell = 0; cell < map.cells.size(); cell++) {
        for (const SceneryItem& item : map.cells[cell].scenery) {
            if (item.is_here && !item.faces_camera) {
                things.standing.push_back({item.model, static_cast<std::uint32_t>(cell), item.position, item.rotation, item.scale, item.kind});
            }
        }
    }
    for (const ObjectKind& kind : map.object_kinds) {
        things.placed_models.push_back(kind.model);
        things.placed_sizes.push_back({static_cast<float>(kind.width_cm) * 0.01f, static_cast<float>(kind.depth_cm) * 0.01f, static_cast<float>(kind.height_cm) * 0.01f});
        things.placed_floors.push_back(kind.floor());
    }
    return things;
}

// A race's own road belongs to the world for all of them. Some races may share one. By their names, as the roads' numbers go to other
// PCs and mustn't depend on the order in which the mods were loaded.
std::shared_ptr<const RoadMap> roadMap(const WorldMap& world, const ContentList<Track>& tracks) {
    std::map<std::string_view, const RoadNetwork*> own_roads;
    for (const auto& [id, track] : tracks) {
        if (track.own_roads) {
            own_roads.emplace(id.text(), track.own_roads.get());
        }
    }
    std::vector<const RoadNetwork*> networks = {&world.roads};
    for (const auto& [name, roads] : own_roads) {
        if (std::ranges::find(networks, roads) == networks.end()) {
            networks.push_back(roads);
        }
    }
    return std::make_shared<const RoadMap>(networks, &world);
}

}  // namespace

void takeWorld(Content& content, const WorldMap& world, const ContentList<Track>& tracks) {
    const ConsoleFloats float_mode;
    content.things = std::make_shared<const RoadThings>(roadThings(world));
    content.added_world = world.added;
    content.map = &world;
    content.tracks = {};
    content.road_map = roadMap(world, tracks);
    const Ground ground = {world, content.ride_tuning.surfaces};
    for (const auto& [id, track] : tracks) {
        TrackKind kind;
        kind.name_key = nameKey(id, id.mod() == "base" ? "" : track.title);
        kind.path = buildTrackPath(track, ground);
        if (kind.path) {
            content.tracks.add(id, kind);
        }
    }
}

Content raceContent(const Assets& assets) {
    Content content;
    content.ride_tuning = assets.ride_tuning;
    content.riders = assets.riders;
    content.vehicles = vehicleModels(assets.world);
    content.model_boxes = std::make_shared<const std::map<TextId, ModelBox>>(assets.model_boxes);
    content.model_pieces = std::make_shared<const std::map<TextId, std::vector<ThingPiece>>>(assets.model_pieces);
    content.model_lights = std::make_shared<const ObjectLights>(assets.object_lights);
    content.vehicle_fronts = std::make_shared<const std::map<TextId, float>>(assets.vehicle_fronts);
    for (const auto& [id, tuning] : assets.bike_tunings) {
        BikeKind kind;
        kind.name_key = nameKey(id);
        kind.tuning = tuning;
        content.bikes.add(id, kind);
    }
    takeWorld(content, assets.world, assets.tracks);
    return content;
}
