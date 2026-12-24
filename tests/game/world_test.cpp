#include "game/world.hpp"

#include "../check_test.hpp"

int main() {
    const TextId bike = *TextId::parse("base:starter");
    const TextId track = *TextId::parse("base:track_1");
    World world;
    expect(!startRace(world, track), "no race on an unknown track");
    world.content.bikes.add(bike, {});
    world.content.tracks.add(track, {});
    expect(startRace(world, track) && world.is_running, "startRace");
    expect(!addRider(world, "Nobody", *TextId::parse("base:unknown"), RiderControl::PLAYER), "nobody on an unknown bike");
    const RiderId axle = addRider(world, "Axle", bike, RiderControl::PLAYER);
    for (int i = 0; i < 499; i++) {
        addRider(world, "Rider", bike, RiderControl::COMPUTER);
    }
    expect(world.riders.size() == 500, "500 riders");

    Rider& rider = *world.riders.find(axle);
    addDamage(rider, 30);
    expect(rider.health == 70, "addDamage");
    addDamage(rider, 1000);
    expect(rider.health == 0, "health stops at 0");
    setHealth(rider, 1000);
    expect(rider.health == 100, "and at 100");

    World copy = world;
    copy.riders.find(axle)->health = 5;
    RR_randNext(copy.random);
    expect(rider.health == 100 && world.random.seed == 1, "two races don't touch each other");

    world.request = RaceRequest{track};
    expect(world.riders.find(axle) != nullptr, "a request waits for the end of the step");
    expect(applyRaceRequest(world) && world.riders.empty() && world.is_running, "then the race changes");
    expect(world.riders.find(axle) == nullptr, "and riders of the old race are gone");
    const RiderId next = addRider(world, "Next", bike, RiderControl::PLAYER);
    expect(!(next == axle), "a rider of the new race isn't mistaken for one of the old");
    world.request = RaceRequest{};
    expect(applyRaceRequest(world) && !world.is_running && !applyRaceRequest(world), "leaving the race");
    return finishTest("world_test");
}
