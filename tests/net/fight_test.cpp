// Fights: does everybody see the same ones, does a World go on in the middle of a blow, and do two blows in the same step
// both count? Needs the ROM, as the moves come from there.
#include "session.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <format>

#include "../assets/read_file.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/race/race.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"

namespace {

int countEvents(std::span<const RideEvent> events, RideEventKind kind) { return static_cast<int>(std::ranges::count(events, kind, &RideEvent::kind)); }

// Another weapon for everybody, one kind after the other, and enough health to go on.
void armEverybody(World& world) {
    constexpr int SECONDS = 2;
    if (world.step % static_cast<std::uint32_t>(SECONDS * world.rules.steps_per_second) != 0) {
        return;
    }
    for (auto [id, rider] : world.riders) {
        const auto weapon = static_cast<Weapon>(1 + (world.step / static_cast<std::uint32_t>(SECONDS * world.rules.steps_per_second) + id.index) % (WEAPON_COUNT - 1));
        rider.machine.health = rider.machine.max_health;
        rider.body.health = rider.body.max_health;
        if (isCarried(weapon)) {
            rider.machine.weapon_count[weapon] = 1;
        }
        rider.body.attack.selected = weapon;
    }
}

// Presses a button for some steps, then none, then another.
void strike(RiderInput& input, std::uint32_t step, std::uint32_t shift) {
    constexpr RideButton BLOWS[] = {RideButton::PUNCH, RideButton::KICK, RideButton::BACKHAND, RideButton::PUNCH};
    const std::uint32_t time = step + shift;
    input.buttons.set(BLOWS[time / 20 % std::size(BLOWS)], time % 20 < 14);
}

// --- Without a network ---

struct Pair {
    Pair(const Content& content, const TextId& track, int riders) {
        world.content = content;
        world.rules.has_own_randoms = true;
        world.random.seed = 5;
        expect(startRace(world, track), "a race");
        for (int i = 0; i < riders; i++) {
            addRider(world, "Rider " + std::to_string(i), content.bikes[0].id, RiderControl::PLAYER);
        }
    }

    // Every second one is held beside the one before.
    std::vector<RiderInput> ride() {
        std::vector<RiderInput> inputs(world.riders.slotCount());
        Rider* beside = nullptr;
        for (auto [id, rider] : world.riders) {
            const float lane = static_cast<float>(id.index / 2) * 3 - 3;
            inputs[id.index] = roadInput(world, rider, id.index % 2 == 0 ? lane : lane + 1.1f);
            if (id.index % 2 == 0) {
                beside = &rider;
            } else if (beside->body.on_bike && rider.body.on_bike && beside->machine.body.speed > 5) {
                const Body& body = beside->machine.body;
                const float ahead = RR_vec3Dot(RR_vec3Sub(body.pos, rider.machine.body.pos), body.axes.x);
                rider.machine.body.vel = RR_vec3Add(rider.machine.body.vel, RR_vec3Scale(body.axes.x, std::clamp(ahead, -10.0f, 10.0f) * 0.1f));
            }
        }
        return inputs;
    }

    World world;
};

// The original tests one rider's blow and then the other's, and the first doesn't stop the second. So both count, even if both
// are knocked out.
void testSameStep(const Content& content, const WorldMap& map) {
    std::printf("Two who strike at once\n");
    for (const bool are_weak : {false, true}) {
        Pair pair(content, baseId(TRACK_BAYSIDE), 2);
        World& world = pair.world;
        int both = 0, both_felt = 0, both_out = 0, one = 0;
        std::vector<RideEvent> events;
        for (int i = 0; i < 25 * 240; i++) {
            std::vector<RiderInput> inputs = pair.ride();
            std::array<float, 2> before = {};
            for (auto [id, rider] : world.riders) {
                rider.machine.health = rider.machine.max_health;
                rider.body.health = are_weak ? 1 : rider.body.max_health;
                before[id.index] = rider.body.health;
                inputs[id.index].buttons.set(RideButton::PUNCH, world.step % 25 < 12);
            }
            events.clear();
            stepRace(world, map, inputs, events);
            const int blows = countEvents(events, RideEventKind::BLOW);
            one += blows == 1 ? 1 : 0;
            if (blows == 2) {
                both++;
                bool have_felt = true;
                for (const auto [id, rider] : world.riders) {
                    have_felt = have_felt && rider.body.health < before[id.index];
                }
                both_felt += have_felt ? 1 : 0;
                both_out += countEvents(events, RideEventKind::KNOCKED_OUT) == 2 ? 1 : 0;
            }
        }
        check(both > 0 && both_felt == both && both_out == (are_weak ? both : 0),
              std::format("{}: {} times both hit in the same step, {} times both felt it, {} times both were knocked out ({} single blows)", are_weak ? "weak" : "strong", both, both_felt, both_out, one));
    }
}

// A copy that is taken apart and put together again before every step, so also in the middle of each blow.
void testMidBlow(const Content& content, const WorldMap& map, int rate) {
    Pair pair(content, baseId(TRACK_BUMPS_N_JUMPS), 6);
    World& world = pair.world;
    world.rules.steps_per_second = rate;
    std::vector<RideEvent> all;
    int differences = 0, in_blow = 0;
    for (int i = 0; i < rate * 90; i++) {
        armEverybody(world);
        std::vector<RiderInput> inputs = pair.ride();
        bool is_striking = false;
        for (const auto [id, rider] : world.riders) {
            strike(inputs[id.index], world.step, id.index * 7);
            is_striking = is_striking || rider.body.attack.attacking;
        }
        in_blow += is_striking ? 1 : 0;
        World copy;
        copy.content = world.content;
        for (const auto& [key, part] : partsOf(world)) {
            differences += setPart(copy, key, part) ? 0 : 1;
        }
        differences += isWhole(copy, map) ? 0 : 1;
        std::vector<RideEvent> events, same_events;
        stepRace(world, map, inputs, events);
        stepRace(copy, map, inputs, same_events);
        differences += partsOf(world) != partsOf(copy) || events.size() != same_events.size() ? 1 : 0;
        all.insert(all.end(), events.begin(), events.end());
    }
    check(differences == 0 && in_blow > 100 && countEvents(all, RideEventKind::BLOW) > 10,
          std::format("saved before each step at {} a second, {} of them in the middle of a blow: {} differences, {} blows, {} knocked out", rate, in_blow, differences,
                      countEvents(all, RideEventKind::BLOW), countEvents(all, RideEventKind::KNOCKED_OUT)));
}

// --- Online ---

void testOnline(const Content& content, const WorldMap& map, const char* title, BadNetworkSettings network) {
    std::printf("%s\n", title);
    auto plan = std::make_shared<ScriptPlan>();
    plan->on_step = armEverybody;
    HostSettings settings = raceSettings(0, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.make_scripts = makeTestScripts(plan);
    for (int i = 0; i < 2; i++) {
        settings.computer_riders.push_back({"Computer " + std::to_string(i + 1), content.bikes[0].id});
    }
    Session session(std::move(settings), network);
    for (const auto& names : {std::vector<std::string>{"Ann", "Bob"}, {"Cy", "Dee"}}) {  // two at each PC
        JoinSettings join;
        join.names = names;
        join.bike = content.bikes[0].id;
        join.network = network;
        session.join(std::move(join));
    }
    session.idle(3);
    for (const auto& test_client : session.clients()) {
        test_client->events.clear();
    }
    const std::size_t first = session.events().size();
    // Towards the nearest one, and always striking.
    session.run(90, [&](TestClient& test_client, std::size_t player) {
        RiderInput input = botInput(test_client, player);
        const World& world = test_client.client->world();
        const Rider* const own = test_client.rider(player);
        if (own == nullptr || !own->is_active) {
            return input;
        }
        if (const Rider* const nearest = world.riders.find(own->body.nearest); nearest != nullptr) {
            const float side = own->machine.racer.index % 2 == 0 ? 0.8f : -0.8f;
            const std::uint8_t throttle = input.throttle;
            input = roadInput(world, *own, nearest->path.road_offset + side);
            input.throttle = std::min(input.throttle, throttle);
        }
        strike(input, world.step, own->machine.racer.index * 7);
        return input;
    });
    session.idle(1);
    const std::span<const RideEvent> happened = std::span(session.events()).subspan(first);
    const int blows = countEvents(happened, RideEventKind::BLOW) + countEvents(happened, RideEventKind::BIKE_KICKED) + countEvents(happened, RideEventKind::WHEEL_JAMMED);
    check(blows > 10 && plan->blows == blows,
          std::format("{} blows, {} knocked out, {} weapons taken; the host's scripts heard of {}", blows, countEvents(happened, RideEventKind::KNOCKED_OUT),
                      countEvents(happened, RideEventKind::WEAPON_STOLEN), plan->blows));
    for (const auto& test_client : session.clients()) {
        std::printf("      a client was told of %d blows; %.2f steps again for each\n", countEvents(test_client->events, RideEventKind::BLOW),
                    static_cast<double>(test_client->client->race().stats().steps_again) / static_cast<double>(test_client->client->race().stats().steps_confirmed));
    }
    session.checkAgreement();
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("fight_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testSameStep(content, assets->world);
        testMidBlow(content, assets->world, 25);
        testMidBlow(content, assets->world, 60);
        testOnline(content, assets->world, "Online, no lag", GOOD_NETWORK);
        testOnline(content, assets->world, "Online, 50 ms each way +-10 ms, 5% lost", FAR_NETWORK);
        testOnline(content, assets->world, "Online, 100 ms each way +-30 ms, 10% lost, 5% twice, 5% out of order", WORSE_NETWORK);
    }
    return finishTest("fight_test");
}
