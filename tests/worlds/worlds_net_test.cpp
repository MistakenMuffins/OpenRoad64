// The world of a mod in an online game: who joins gets it from the host, and has the same race.
#include "../attachments_mod.hpp"
#include "../net/session.hpp"
#include "game/race/race_content.hpp"
#include "worlds/added_props.hpp"
#include "worlds/added_world.hpp"

namespace {

Mod modWithRoad() {
    WorldFile world;
    WorldRoad road;
    road.name = "New road";
    road.is_race = true;
    for (const Vec2f& place : {Vec2f{180, -900}, Vec2f{200, -600}, Vec2f{150, -300}, Vec2f{0, -100}, Vec2f{-60, 200}, Vec2f{-40, 600}}) {
        road.points.push_back({{place.x, place.y, made_up::hillHeight(place.y)}, 0});
    }
    world.roads.push_back(road);
    world.props.push_back({*TextId::parse("my_world:model_statue"), {186, -780, made_up::hillHeight(-780)}, {}, {1, 1, 1}});  // in the way
    Mod mod = testMod("my_world", 1, "");
    mod.files[WORLD_FILE] = writeWorld(world);
    mod.files["models/model_statue.glb"] = attachments_mod::boxAsGlb(2, 3, 1, 0);
    return unpackMod(packMod(mod)).value();
}

// What each PC has: its own map, and what the mods have put into it.
struct Place {
    WorldMap map = madeUpMap();
    ContentList<Track> tracks;
    Content content = madeUpContent();
    AddedWorlds added;

    void take(std::span<const Mod> mods) {
        removeWorlds(map, tracks, added);
        added = addWorlds(map, tracks, worldsOf(mods));
        takeWorld(content, map, tracks);
    }
};

std::string folder(const std::string& name) {
    const std::string path = "worlds_net_test_mods/" + name;
    std::filesystem::remove_all(path);
    return path;
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    const std::vector<Mod> mods = {baseMod(), modWithRoad()};
    Place host;
    host.take(mods);
    HostSettings settings = raceSettings(4, trackIdOf("my_world", 0));
    settings.map = &host.map;
    settings.content = host.content;
    settings.mods = mods;
    Session session(settings, FAR_NETWORK);

    Place joiner;
    JoinSettings join;
    join.map = &joiner.map;
    join.content = joiner.content;
    join.sent_mods_folder = folder("ann");
    join.change_world = [&](std::span<const Mod> host_mods, Content& content) {
        joiner.take(host_mods);
        content.tracks = joiner.content.tracks;
        content.things = joiner.content.things;
        content.added_world = joiner.content.added_world;
    };
    Client& ann = *session.join(join).client;
    session.idle(2);
    check(ann.state() == ClientState::ASKING_FOR_MODS && joiner.map.added == 0, "she is asked first");
    ann.answerMods(true);
    session.idle(3);
    check(ann.state() == ClientState::PLAYING && joiner.map.added == host.map.added && host.map.added != 0, "then she has the host's world");
    check(solidKindOf(joiner.map, *TextId::parse("my_world:model_statue")).has_value(), "with the mod's own model");
    session.race(20);
    session.checkAgreement();

    // Somebody whose program doesn't put it into his world.
    Place other;
    join.names = {"Bob"};
    join.map = &other.map;
    join.content = other.content;
    join.sent_mods_folder = folder("bob");
    join.change_world = nullptr;
    Client& bob = *session.join(join).client;
    session.idle(2);
    bob.answerMods(true);
    session.idle(3);
    check(bob.state() == ClientState::ENDED, "with another world nobody gets in");
    return finishTest("worlds_net_test");
}
