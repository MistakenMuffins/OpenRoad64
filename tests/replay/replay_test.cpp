// A replay has to show the very race that was ridden, also after it has been a file, and from any moment on. The race here is an online
// one: with a host whose script changes it in the middle, and a network that loses packets.
#include "replay/replay.hpp"

#include <filesystem>
#include <format>
#include <fstream>

#include "../net/session.hpp"
#include "game/race/race_step.hpp"
#include "replay/highlights.hpp"
#include "replay/replay_file.hpp"

namespace {

// Notes what a client's confirmed race was like before each step.
class CheckedRecorder : public ReplayRecorder {
public:
    void raceBegins() override {
        ReplayRecorder::raceBegins();
        checksums.clear();
    }
    void beginStep(const World& before, std::span<const RiderInput> inputs, std::span<const PartKey> changed, bool is_other) override {
        ReplayRecorder::beginStep(before, inputs, changed, is_other);
        checksums.push_back(checksumOf(partsOf(before)));
    }
    std::vector<std::uint32_t> checksums;
};

// How many steps from `first` on are other ones than they were.
int wrongSteps(const Replay& replay, std::span<const std::uint32_t> checksums, std::size_t first) {
    World world;
    world.content = madeUpContent();
    int wrong = 0;
    for (std::size_t i = first; i < replay.steps.size(); i++) {
        ReplayStep step = replay.steps[i];
        if (i != first && step.is_whole) {
            step.is_whole = false;  // it has to be right without that, too
            step.changes.clear();
        }
        if (!beginReplayStep(world, madeUpMap(), step)) {
            return -1;
        }
        wrong += checksumOf(partsOf(world)) != checksums[i];
        std::vector<RideEvent> events;
        stepRace(world, madeUpMap(), replay.steps[i].inputs, events);
    }
    return wrong;
}

void testRace() {
    std::printf("A race that a script changes, on a bad network\n");
    CheckedRecorder recorder;
    Session session(raceSettings(8), FAR_NETWORK);
    session.joinAll({"Ann", "Bob"});
    session.client(0).setWatcher(&recorder);
    session.race(12);
    session.host().world().time_speed = 0.5f;
    session.host().world().rules.has_own_randoms = !session.host().world().rules.has_own_randoms;
    session.race(8);
    session.host().world().time_speed = 1;
    session.race(12);
    session.client(0).setWatcher(nullptr);
    const std::vector<std::uint32_t> checksums = recorder.checksums;
    Replay replay = recorder.take();
    replay.own_riders = session.client(0).localRiders();
    replay.content = 77;
    replay.mods = {baseMod()};
    check(replay.steps.size() > 600 && replay.steps.size() == checksums.size(), std::format("{} steps, {} crashes", replay.steps.size(), replay.crashes.size()));
    check(wrongSteps(replay, checksums, 0) == 0, "each step is the one that was ridden, to the last bit");
    std::size_t last_whole = 0;
    int wholes = 0;
    for (std::size_t i = 0; i < replay.steps.size(); i++) {
        if (replay.steps[i].is_whole) {
            last_whole = i;
            wholes++;
        }
    }
    check(wholes >= 3 && wrongSteps(replay, checksums, last_whole) == 0, std::format("the same from step {} on, one of {} with the whole World", last_whole, wholes));

    const Bytes packed = packReplay(replay);
    const std::optional<Replay> unpacked = unpackReplay(packed);
    check(unpacked && wrongSteps(*unpacked, checksums, 0) == 0, std::format("as a file it has {} KB, and is the same race", packed.size() / 1024));
    check(unpacked && unpacked->own_riders == replay.own_riders && unpacked->crashes == replay.crashes && unpacked->content == 77 && unpacked->mods.size() == 1, "with all that belongs to it");

    // A mod that stays on its PC is in the file only by its name.
    Replay with_own = replay;
    Mod& own = with_own.mods.emplace_back();
    own.info.id = "my_own";
    own.name = "My own";
    own.is_shared = false;
    own.info.hash.fill(7);
    own.options.push_back({.id = "size", .kind = OptionKind::TEXT, .usual = std::string("1")});
    own.chosen["size"] = "3";
    std::optional<Replay> without = unpackReplay(packReplay(with_own));
    check(without && without->mods.size() == 2 && without->mods[1].info.id == "my_own" && !without->mods[1].is_shared && without->mods[1].files.empty(), "a mod that isn't shared is there without its files");
    if (without) {
        check(without->takeOwnMods({}) == "my_own", "whoever doesn't have it gets to know that");
        Mod other = own;
        other.files["world.json"] = "{}";
        other.chosen.clear();
        other.info.hash.fill(8);
        check(without->takeOwnMods(std::span(&other, 1)) == "my_own", "nor is another version of it enough");
        other.info.hash = own.info.hash;
        check(without->takeOwnMods(std::span(&other, 1)).empty() && without->mods[1].files.contains("world.json") && without->mods[1].chosen["size"] == "3", "else it is taken, as it was set in the race");
    }

    int read = 0;
    Random random;
    random.seed = 5;
    for (int i = 0; i < 100; i++) {
        Bytes damaged = packed;
        damaged[static_cast<std::size_t>(RR_rand01(random) * static_cast<float>(damaged.size() - 1))] ^= 0x10;
        read += unpackReplay(damaged).has_value();
        damaged.resize(damaged.size() * static_cast<std::size_t>(i) / 100);
        read += unpackReplay(damaged).has_value();
    }
    check(read == 0, "a damaged one is refused");

    const std::filesystem::path folder = "replay_test_folder";
    std::filesystem::remove_all(folder);
    const std::optional<std::string> first = saveReplay(folder, "Milk Run", replay);
    const std::optional<std::string> second = saveReplay(folder, "Milk Run", replay);
    std::ofstream(folder / "broken.or64replay") << "nothing";
    const std::vector<ReplayInfo> list = listReplays(folder);
    check(first == "Milk Run" && second == "Milk Run (2)" && list.size() == 3, "two with the same name both stay");
    const auto info = std::ranges::find(list, *second, &ReplayInfo::name);
    check(info != list.end() && info->is_readable && info->track == replay.track && info->riders == 10 && info->seconds == replay.seconds(), "the list knows what is in them");
    check(std::ranges::count(list, false, &ReplayInfo::is_readable) == 1 && !loadReplay(folder, "broken"), "and which one can't be read");
    check(loadReplay(folder, *second).has_value() && removeReplay(folder, *second) && !loadReplay(folder, *second), "one is read, and then removed");
    std::filesystem::remove_all(folder);
}

// Of a ride that goes on and on only the end is kept.
void testLongRide() {
    std::printf("A free roam of 40 minutes\n");
    CheckedRecorder recorder;
    World world;
    world.content = madeUpContent();
    world.rules.mode = GameMode::FREE_ROAM;
    startRace(world, LONG_TRACK);
    addRider(world, "Ann", SPORT_BIKE, RiderControl::PLAYER);
    std::vector<RideEvent> events;
    recorder.raceBegins();
    for (int i = 0; i < 40 * 60 * world.rules.steps_per_second; i++) {
        const RiderInput input = {.throttle = static_cast<std::uint8_t>(i % 100 < 40 ? 255 : 0)};
        recorder.beginStep(world, {&input, 1}, {}, false);
        events.clear();
        stepRace(world, madeUpMap(), {&input, 1}, events);
        recorder.endStep(events);
        tidyWorld(world);
    }
    const std::vector<std::uint32_t> checksums = recorder.checksums;
    const Replay replay = recorder.take();
    const std::size_t minutes = replay.steps.size() / 60 / static_cast<std::size_t>(replay.steps_per_second);
    check(minutes >= 29 && minutes <= 31, std::format("{} of them are kept", minutes));
    check(wrongSteps(replay, std::span(checksums).last(replay.steps.size()), 0) == 0, "each step of those is the one that was ridden");
}

void testHighlights() {
    std::printf("The best crashes\n");
    Replay replay;
    replay.steps_per_second = 25;
    replay.steps.resize(2500);
    const RiderId own = {1, 1}, other = {2, 1}, third = {3, 1}, fourth = {4, 1};
    replay.own_riders = {own};
    replay.crashes = {{10, other, 500}, {20, own, 400}, {1000, other, 900}, {1500, other, 850}, {2000, third, 700}, {2495, fourth, 300}};
    const std::vector<Highlight> found = highlightsOf(replay);
    check(found.size() == 3 && found[0].rider == own && found[0].first == 0 && found[1].first == 950 && found[2].first == 1950, "the hardest three in their order, the player's before others'");
    check(found[1].last == 1075, "with what comes before and after");
    const std::vector<Highlight> all = highlightsOf(replay, 100);
    check(all.size() == 4 && all[1].first == 950 && all[2].rider == third && all.back().last == 2499, "none shows the same moment or the same rider as another, or what comes after the end");
    check(highlightsOf(Replay{}).empty(), "a race without any has none");
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    testRace();
    testLongRide();
    testHighlights();
    return finishTest("replay_test");
}
