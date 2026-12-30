// When the sounds of a race come and go, without a ROM: a made-up player writes down what is asked for. That the sounds are the
// original's is for tests/original/race_sounds_test.cpp.
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <vector>

#include "../check_test.hpp"
#include "assets/ride_tuning.hpp"
#include "race_sound/cue_sounds.hpp"
#include "race_sound/race_sounds.hpp"

namespace {

struct Heard {
    SoundNumber sound;
    PlayOptions options;
    std::optional<Vec3f> place;
    bool is_playing = true;
};

class NotedPlayer : public SoundPlayer {
public:
    SoundId play(SoundNumber sound, const PlayOptions& options) override {
        heard.push_back({sound, options, options.place});
        return SoundId(heard.size());
    }
    SoundId playNamed(const TextId& sound, const PlayOptions& options, std::uint32_t, bool) override {
        named.push_back(sound.text());
        return play(SoundNumber{}, options);
    }
    bool isPlaying(SoundId id) const override { return id != NO_SOUND && heard[index(id)].is_playing; }
    void stop(SoundId id) override { heard[index(id)].is_playing = false; }
    void stopEffects(double) override {
        std::ranges::for_each(heard, [](Heard& one) { one.is_playing = false; });
        stops++;
    }
    void setVolume(SoundId id, float volume) override { heard[index(id)].options.volume = volume; }
    void setPitch(SoundId id, float semitones) override { heard[index(id)].options.pitch = semitones; }
    void setPlace(SoundId id, const std::optional<Vec3f>& place) override { heard[index(id)].place = place; }

    // The last one of it, null if there was none.
    const Heard* last(SoundNumber sound) const {
        const auto found = std::ranges::find(heard.rbegin(), heard.rend(), sound, &Heard::sound);
        return found != heard.rend() ? &*found : nullptr;
    }
    int count(SoundNumber sound) const { return static_cast<int>(std::ranges::count(heard, sound, &Heard::sound)); }
    bool isHeard(SoundNumber sound) const {
        return std::ranges::any_of(heard, [&](const Heard& one) { return one.sound == sound && one.is_playing; });
    }
    int playing() const { return static_cast<int>(std::ranges::count(heard, true, &Heard::is_playing)); }

    const AddedSounds* added() const override { return added_sounds; }

    std::vector<Heard> heard;
    std::vector<std::string> named;  // by mods
    const AddedSounds* added_sounds = nullptr;
    int stops = 0;

private:
    static std::size_t index(SoundId id) { return static_cast<std::size_t>(id) - 1; }
};

class Race {
public:
    Race() : sounds(player, 5) {
        world.race.phase = RacePhase::RACING;
        world.phase_seconds = 20;
        sounds.begin();
        player.stops = 0;
    }

    RiderId addRider(float x, RiderControl control = RiderControl::COMPUTER) {
        const RiderId id = world.riders.add({});
        Rider& rider = *world.riders.find(id);
        rider.control = control;
        rider.is_active = true;
        rider.machine.racer = rider.body.racer = id;
        rider.machine.state = BikeState::RIDING;
        rider.machine.rider_on = true;
        rider.machine.params.max_rpm = 11000;
        rider.machine.rpm = rider.machine.avg_rpm = 4000;
        rider.machine.desired_rpm = 6000;
        rider.machine.body.pos = rider.body.body.pos = {x, 0, 0};
        rider.body.health = rider.body.max_health = 100;
        return id;
    }
    VehicleId addCar(float x) {
        const VehicleId id = world.vehicles.add({});
        world.vehicles.find(id)->body.pos = {x, 0, 0};
        world.vehicles.find(id)->body.speed = 30;
        return id;
    }
    Rider& rider(RiderId id) { return *world.riders.find(id); }

    void step(const std::vector<RideEvent>& events = {}) {
        world.step++;
        tell(events);
    }
    void tell(const std::vector<RideEvent>& events = {}) { sounds.tell(world, events, {listeners, bugs, false, has_other_engines}); }

    NotedPlayer player;
    World world;
    std::vector<RiderId> listeners;
    OriginalBugs bugs = OriginalBugs::defaults(BugScope::LOOK_ONLY);
    bool has_other_engines = false;
    RaceSounds sounds;
};

RideEvent crash(RiderId rider, float strength) { return {.kind = RideEventKind::HIT_WALL, .rider = rider, .strength = strength}; }

void testEngines() {
    Race race;
    const RiderId own = race.addRider(0, RiderControl::PLAYER);
    race.addRider(10);
    race.listeners = {own};
    race.step();
    expect(race.player.playing() == 1 && !race.player.heard[0].place, "one's own engine is heard, from the middle, and nobody else's");
    const float before = race.player.heard[0].options.pitch;
    race.rider(own).machine.avg_rpm = 9000;
    race.step();
    expect(race.player.heard.size() == 1 && race.player.heard[0].options.pitch > before, "it goes on, higher with more revolutions");

    race.tell();
    race.tell();
    race.tell();
    expect(race.player.playing() == 0, "it stops when the race doesn't go on, as while the host is silent");
    race.step();
    expect(race.player.playing() == 1, "and is there again with the next step");

    race.rider(own).is_active = false;
    race.step();
    race.step();
    race.step();
    expect(race.player.playing() == 0, "nobody hears the engine of somebody who is out of the race");
    race.rider(own).is_active = true;
    race.step();
    race.world.riders.remove(own);
    race.step();
    race.step();
    race.step();
    expect(race.player.playing() == 0, "nor of somebody who has left");
}

// The nearest are heard too, softer than one's own but for who comes past.
void testOtherEngines() {
    Race race;
    race.has_other_engines = true;
    const RiderId own = race.addRider(0, RiderControl::PLAYER), other = race.addRider(6);
    race.listeners = {own};
    const auto steps = [&](int count) {
        for (int i = 0; i < count; i++) {
            race.step();
        }
    };
    steps(25);
    const auto engines = [&] {
        std::vector<Heard> now;
        std::ranges::copy_if(race.player.heard, std::back_inserter(now), &Heard::is_playing);
        return now;
    };
    expect(engines().size() == 2, "somebody beside one is heard");
    const float own_volume = engines()[0].options.volume, beside = engines()[1].options.volume, pitch = engines()[1].options.pitch;
    expect(beside > VOLUME_LEAST && beside < own_volume * 0.6f, "much softer than one's own");

    Body& body = race.rider(other).machine.body;
    body.vel = {-25, 0, 0};
    steps(1);
    expect(engines()[1].options.volume > own_volume * 0.8f && engines()[1].options.pitch > pitch + 1, "loud and higher when they come past");
    expect(race.player.count(SOUND_CAR_PASS_1) + race.player.count(SOUND_CAR_PASS_2) == 1, "with the wind of it");
    body.pos.x = -6;
    steps(5);
    expect(engines()[1].options.pitch < pitch - 1 && race.player.count(SOUND_CAR_PASS_1) + race.player.count(SOUND_CAR_PASS_2) == 1, "then lower, and the wind only once");
    body.pos.x = -50;
    steps(1);
    expect(engines()[1].options.volume < beside * 0.6f, "and softly far behind");

    for (int i = 0; i < 20; i++) {
        race.addRider(8 + static_cast<float>(i));
    }
    steps(25);
    expect(std::ranges::count_if(engines(), [](const Heard& one) { return one.sound != SOUND_CAR_PASS_1 && one.sound != SOUND_CAR_PASS_2; }) == 5, "of a crowd only the nearest four");
    race.has_other_engines = false;
    steps(3);
    expect(std::ranges::count_if(engines(), [](const Heard& one) { return one.sound != SOUND_CAR_PASS_1 && one.sound != SOUND_CAR_PASS_2; }) == 1, "and with the switch off nobody but oneself");
}

void testWatching() {
    Race race;
    const RiderId first = race.addRider(0), second = race.addRider(50);
    race.listeners = {first};
    race.step();
    race.listeners = {second};
    for (int i = 0; i < 4; i++) {
        race.step();
    }
    expect(race.player.playing() == 1 && race.player.heard.size() == 2 && race.player.heard[1].is_playing, "whoever watches another rider hears that one's engine instead");
}

void testPlaces() {
    Race race;
    const RiderId own = race.addRider(0, RiderControl::PLAYER), near = race.addRider(20), far = race.addRider(200);
    race.listeners = {own};
    race.step({crash(own, 2000), crash(near, 2000), crash(far, 2000)});
    const auto crashes = [&] {
        std::vector<Heard> all;
        std::ranges::copy_if(race.player.heard, std::back_inserter(all), [](const Heard& one) { return one.sound == SOUND_CRASH_2; });
        return all;
    };
    expect(crashes().size() == 2, "a crash 200 metres away can't be heard");
    expect(!crashes()[0].place && crashes()[1].place && crashes()[1].place->x == 20, "one's own comes from the middle, others' from where they are");
    expect(crashes()[1].options.volume < crashes()[0].options.volume && crashes()[1].options.importance < crashes()[0].options.importance, "and is quieter, and less important");
    expect(crashes()[1].options.range == std::numeric_limits<float>::infinity(), "the mixer doesn't make it quieter once more");
    race.sounds.follow({[](RiderId) { return Vec3f{25, 1, 0}; }, [](VehicleId) { return std::nullopt; }});
    expect(crashes()[1].place->x == 25 && !crashes()[0].place, "it goes along with them in each picture");
    race.step({crash(own, 2000)});
    expect(crashes().size() == 2, "the next one comes some time later at the earliest");
    for (int i = 0; i < 30; i++) {
        race.step();
    }
    race.step({crash(own, 2000)});
    expect(crashes().size() == 3, "but it comes");
    RideEvent silent = crash(near, 2000);
    silent.is_silent = true;
    race.step({silent, crash({99, 1}, 2000)});
    expect(crashes().size() == 3, "nothing of what the original doesn't sound for, nor of riders who aren't there");
}

// Where the original only thinks of the first player.
void testSplitScreen() {
    for (const bool has_bug : {true, false}) {
        Race race;
        const RiderId first = race.addRider(0, RiderControl::PLAYER), second = race.addRider(500, RiderControl::PLAYER), beside_second = race.addRider(510);
        race.listeners = {first, second};
        race.bugs.set(OriginalBug::ONLY_FIRST_PLAYER_HEARS, has_bug);
        race.addCar(505);
        race.step({crash(beside_second, 2000)});
        expect((race.player.count(SOUND_CRASH_2) == 0) == has_bug && (race.player.count(SOUND_CAR_ENGINE_1) == 0) == has_bug,
               has_bug ? "as in the original only the first player hears what is near" : "without that bug the second does, too");
        race.step({crash(second, 2000)});
        expect(race.player.last(SOUND_CRASH_2) != nullptr && !race.player.last(SOUND_CRASH_2)->place, "the players' own are always heard");
    }
}

void testBugs() {
    const auto volume = [](bool has_bug, float strength) {
        Race race;
        race.listeners = {race.addRider(0, RiderControl::PLAYER)};
        race.bugs.set(OriginalBug::LIGHT_FALLS_EQUALLY_LOUD, has_bug);
        race.step({{.kind = RideEventKind::RIDER_IMPACT, .rider = race.listeners[0], .strength = strength}});
        return race.player.last(SOUND_BODY_HIT_LIGHT)->options.volume;
    };
    expect(volume(true, 60) == volume(true, 199) && volume(false, 60) < volume(false, 199), "light falls are equally loud only with the original's bug");
    for (const bool has_bug : {true, false}) {
        Race race;
        race.listeners = {race.addRider(0, RiderControl::PLAYER)};
        race.bugs.set(OriginalBug::SILENT_BLOWS_ON_THINGS, has_bug);
        race.step({{.kind = RideEventKind::BLOW_ON_THING, .rider = race.listeners[0], .strength = 1000, .body_strength = 0}});
        expect((race.player.count(SOUND_BODY_HIT_HARD) == 0) == has_bug, has_bug ? "a blow on a wall isn't heard" : "without that bug it is");
    }
}

void testVehicles() {
    Race race;
    const RiderId own = race.addRider(0, RiderControl::PLAYER);
    race.listeners = {own};
    const VehicleId car = race.addCar(20);
    race.step();
    expect(race.player.isHeard(SOUND_CAR_ENGINE_1), "a car near the player is heard");
    race.world.vehicles.remove(car);
    race.step();
    race.step();
    expect(!race.player.isHeard(SOUND_CAR_ENGINE_1), "and stops when it leaves the race");
    race.addCar(20);
    race.step();
    const bool is_late = !race.player.isHeard(SOUND_CAR_ENGINE_1);
    race.step();
    expect(is_late && race.player.isHeard(SOUND_CAR_ENGINE_1), "a new one is heard from its first step on");
    race.world.vehicles = {};
    race.addCar(1000);
    race.step();
    race.step();
    race.step();
    expect(!race.player.isHeard(SOUND_CAR_ENGINE_1), "far away it isn't");
}

void testEnd() {
    // How the race of one or two players ends for the first one: what is heard from then on.
    const auto end = [](RideEventKind kind, int players, bool has_winner) {
        Race race;
        const RiderId own = race.addRider(0, RiderControl::PLAYER), cop = race.addRider(5, players > 1 ? RiderControl::PLAYER : RiderControl::COMPUTER);
        race.listeners = {own};
        if (players > 1) {
            race.listeners.push_back(cop);
        }
        for (const RiderId id : race.listeners) {
            race.rider(id).info.wrecked = kind == RideEventKind::WRECKED;
            race.rider(id).info.busted = kind == RideEventKind::BUSTED;
            race.rider(id).info.finished = kind == RideEventKind::FINISH;
        }
        race.addCar(5);
        race.rider(race.addRider(200)).info.finished = has_winner;
        race.step({{.kind = kind, .rider = own, .other = cop}});
        race.world.race.phase = RacePhase::OVER;
        for (int i = 0; i < 3; i++) {
            race.step({crash(own, 2000)});
        }
        return race.player;
    };
    const auto isSilent = [](const NotedPlayer& player) { return player.stops == 1 && player.playing() == 0; };
    expect(isSilent(end(RideEventKind::WRECKED, 1, true)) && isSilent(end(RideEventKind::BUSTED, 1, false)),
           "whoever rode alone and is out hears nothing behind the results: what is said to him comes on the next page");
    const auto goesOn = [](const NotedPlayer& player) { return player.stops == 0 && player.count(SOUND_CRASH_2) > 0 && player.isHeard(SOUND_CAR_ENGINE_1); };
    expect(goesOn(end(RideEventKind::FINISH, 1, true)) && goesOn(end(RideEventKind::FINISH, 2, false)), "after a finish the race goes on behind the results, and is heard");
    expect(goesOn(end(RideEventKind::WRECKED, 2, true)), "also when several players are out and somebody has finished");
    expect(isSilent(end(RideEventKind::WRECKED, 2, false)), "but not when nobody has");
}

// People at the road, and the police's button.
void testPeopleAndPolice() {
    const auto heardOf = [](const RideEvent& event, bool is_police) {
        Race race;
        const RiderId own = race.addRider(0, RiderControl::PLAYER);
        race.listeners = {own};
        if (is_police) {
            race.rider(own).figure = originalFigure(40);
            race.rider(own).bike = bikeId(27);
        }
        race.rider(own).police.siren_time = event.kind == RideEventKind::COP_SHOUT ? 5.0f : 0.0f;
        RideEvent mine = event;
        mine.rider = own;
        race.step({mine});
        return race.player;
    };
    const auto countOf = [](const NotedPlayer& player, std::initializer_list<SoundList> lists) {
        return std::ranges::count_if(player.heard, [&](const Heard& one) {
            return std::ranges::any_of(lists, [&](SoundList list) { return std::ranges::find(soundsOf(list), one.sound) != soundsOf(list).end(); });
        });
    };
    const NotedPlayer run_into = heardOf({.kind = RideEventKind::HIT_PERSON, .strength = 2000}, false);
    const auto isCry = [](const Heard& one) { return std::fabs(one.options.delay - 0.12) < 0.001; };
    expect(run_into.count(SOUND_CRASH_2) == 1 && std::ranges::count_if(run_into.heard, isCry) == 1, "a bike runs into somebody: a crash and a cry");
    expect(countOf(heardOf({.kind = RideEventKind::PERSON_STRUCK, .strength = 10}, false), {SoundList::SMACK}) == 1, "a blow for somebody at the road is heard");
    const NotedPlayer shout = heardOf({.kind = RideEventKind::COP_SHOUT}, true);
    expect(countOf(shout, {SoundList::SHOUT_COP_MALE, SoundList::SHOUT_COP_FEMALE}) == 1 && shout.isHeard(SOUND_POLICE_BIKE_SIREN),
           "a player who is the police shouts, and the siren goes on");
    expect(!heardOf({.kind = RideEventKind::ROADKILL}, true).isHeard(SOUND_POLICE_BIKE_SIREN), "but not before");

    // Two of them, one far away.
    Race race;
    const RiderId own = race.addRider(0, RiderControl::PLAYER), far_away = race.addRider(5000, RiderControl::PLAYER);
    race.listeners = {own};
    for (const RiderId id : {own, far_away}) {
        race.rider(id).figure = originalFigure(40);
        race.rider(id).bike = bikeId(27);
    }
    const auto shouts = [&] { return countOf(race.player, {SoundList::SHOUT_COP_MALE}); };
    race.rider(far_away).police.siren_time = 5;
    race.step({{.kind = RideEventKind::COP_SHOUT, .rider = far_away}});
    expect(shouts() == 0 && !race.player.isHeard(SOUND_POLICE_BIKE_SIREN), "a shout far away starts nobody else's siren");
    race.rider(own).police.siren_time = 5;
    race.step({{.kind = RideEventKind::COP_SHOUT, .rider = own}});
    expect(shouts() == 1 && race.player.isHeard(SOUND_POLICE_BIKE_SIREN), "and keeps nobody else from shouting");
    race.rider(own).police.siren_time = 0;
    race.rider(own).control = RiderControl::COMPUTER;
    race.rider(own).player = 1;
    race.step();
    race.step();
    race.step();
    expect(!race.player.isHeard(SOUND_POLICE_BIKE_SIREN), "for whom the computer rides meanwhile, the siren is off, too");
}

void testOwnVoice() {
    Race race;
    AddedSounds added;
    added.add(*TextId::parse("test:cries"), *TextId::parse("test:sound_ouch"), 1);
    race.player.added_sounds = &added;
    RaceSounds sounds(race.player, 5);
    race.world.content.rider_voices.add(*TextId::parse("test:clown"), {.light = *TextId::parse("test:cries"), .hard = *TextId::parse("base:sport_woman_hard_cries"), .knocked_out = {}});
    const RiderId own = race.addRider(0, RiderControl::PLAYER), other = race.addRider(2);
    race.listeners = {own};
    race.rider(own).voice = *TextId::parse("test:clown");
    sounds.begin();
    const auto strike = [&](RiderId rider, RiderId by, AttackMove move, bool knocks_out) {
        race.player.heard.clear();
        race.world.step++;
        sounds.tell(race.world, std::vector<RideEvent>{{.kind = RideEventKind::BLOW, .rider = rider, .other = by, .move = move, .knocks_out = knocks_out}}, {race.listeners, race.bugs, false});
    };
    const auto isFrom = [&](SoundList list) {
        return std::ranges::any_of(race.player.heard, [&](const Heard& one) { return std::ranges::find(soundsOf(list), one.sound) != soundsOf(list).end(); });
    };
    const auto ouch = static_cast<SoundNumber>(FIRST_ADDED_SOUND);
    strike(own, other, AttackMove::PUNCH_TAP, false);
    expect(race.player.count(ouch) == 1 && !isFrom(SoundList::CRY_LIGHT), "a rider with a voice of his own cries with it, and only with it");
    strike(own, other, AttackMove::PUNCH, false);
    expect(isFrom(cryList(Voice::SPORT_FEMALE, Cry::HARD)) && !isFrom(cryList(Voice::SPORT_MALE, Cry::HARD)), "it can have a group of the game's");
    strike(own, other, AttackMove::PUNCH, true);
    expect(isFrom(cryList(Voice::SPORT_MALE, Cry::KO)), "what it leaves out is as usual");
    strike(other, own, AttackMove::PUNCH_TAP, false);
    expect(race.player.count(ouch) == 0 && isFrom(cryList(Voice::SPORT_MALE, Cry::LIGHT)), "and nobody else has it");
}

void testNewRace() {
    Race race;
    const RiderId own = race.addRider(0, RiderControl::PLAYER);
    race.listeners = {own};
    race.step({{.kind = RideEventKind::WRECKED, .rider = own}, crash(own, 2000)});
    race.sounds.begin();
    expect(race.player.playing() == 0, "a new race begins in silence");
    race.world.step = 0;
    race.world.phase_seconds = 0;
    race.world.race.phase = RacePhase::COUNTDOWN;
    race.step();
    expect(race.player.isHeard(SOUND_ENGINE_0_START), "then the engine is started");
    race.step({crash(own, 2000)});
    expect(race.player.count(SOUND_CRASH_2) == 2, "and how long ago the last crash was doesn't count");
    race.world.race.phase = RacePhase::OVER;
    race.player.stops = 0;
    race.step();
    expect(race.player.stops == 0 && race.player.isHeard(SOUND_ENGINE_0_START), "nor who was out of the last race");
}

// What a mod's ui.lua wants to be heard at a place in the race while that is paused.
void testCuesInPause() {
    NotedPlayer player;
    CueSounds sounds(player, false);
    Cues cues;
    addCue(cues, {.what = *TextId::parse("mod:sound_here"), .has_place = true, .place = {1, 2, 3}}, 0);
    addCue(cues, {.what = *TextId::parse("mod:sound_menu")}, 0);
    CueSounds::Hearing hearing;
    hearing.is_paused = true;
    sounds.tell(cues, hearing);
    expect(player.named == std::vector<std::string>{"mod:sound_menu"}, "a pause: only what has no place is heard");
    cues.all.clear();
    sounds.tell(cues, hearing);
    hearing.is_paused = false;
    sounds.tell(cues, hearing);
    sounds.tell(cues, hearing);
    expect(player.named == std::vector<std::string>{"mod:sound_menu", "mod:sound_here"} && player.heard.back().place, "the other one after it, once, and at its place");
    addCue(cues, {.what = *TextId::parse("mod:sound_here"), .has_place = true}, 0);
    hearing.is_paused = true;
    sounds.tell(cues, hearing);
    sounds.forgetWaiting();
    cues.all.clear();
    hearing.is_paused = false;
    sounds.tell(cues, hearing);
    expect(player.named.size() == 2, "and never if the race is left");
}

// They come from their car, wherever it is in the picture.
void testCuesOfVehicles() {
    NotedPlayer player;
    CueSounds sounds(player, true);
    Cues cues;
    const VehicleId taxi = {2, 1};
    addCue(cues, {.what = *TextId::parse("mod:sound_music"), .vehicle = taxi, .lasts = true}, 0);
    Vec3f place = {5, 0, 0};
    const CueSounds::Places places = {[](RiderId) { return std::nullopt; }, [&](VehicleId id) { return id == taxi ? std::optional(place) : std::nullopt; }};
    sounds.tell(cues, {.listeners = {}, .places = places});
    place.x = 9;
    sounds.follow({}, places);
    expect(player.heard.size() == 1 && player.heard[0].options.place && player.heard[0].options.place->x == 5 && player.heard[0].place->x == 9, "a mod's sound moves with a vehicle");
}

void testFreeCars() {
    Race race;
    race.world.rules.steps_per_second = 25;
    race.listeners = {race.addRider(0, RiderControl::PLAYER)};
    race.step();
    const VehicleId id = race.addCar(20);
    Vehicle& car = *race.world.vehicles.find(id);
    car.is_free = true;
    car.wheelbase = 3;
    car.body.speed = 0;
    race.step();
    race.step();
    race.step();
    const Heard* engine = race.player.last(SOUND_CAR_ENGINE_1);
    expect(engine != nullptr && engine->is_playing && engine->place, "a free car's engine is heard while it stands, from its place");
    const float idle_pitch = engine->options.pitch, idle_volume = engine->options.volume;
    const auto accelerate = [&](int steps) {
        for (int i = 0; i < steps; i++) {
            car.body.speed = car.body.vel.x += 0.4f;
            race.step();
        }
    };
    car.state.motion.controls.throttle = 1;
    accelerate(30);
    engine = race.player.last(SOUND_CAR_ENGINE_1);
    expect(engine->options.volume > idle_volume * 1.5f && engine->options.pitch > idle_pitch + 3 && race.player.count(SOUND_CAR_ENGINE_1) == 1, "on the throttle it is louder and higher");
    expect(!race.player.isHeard(SOUND_SKID) && race.player.count(SOUND_CRASH_1) + race.player.count(SOUND_CRASH_2) == 0, "without a crash or a slide");
    car.state.motion.slide = 8;
    race.step();
    expect(race.player.isHeard(SOUND_SKID), "its tires are heard when they slide");
    car.state.motion = {};
    race.step();
    expect(!race.player.isHeard(SOUND_SKID), "and only then");
    car.body.vel = {};
    race.step();
    car.body.vel.x = 12;
    race.step();
    expect(race.player.count(SOUND_CRASH_2) + race.player.count(SOUND_CRASH_3) == 0, "a jump in its speed, as when the host corrects it, is no crash");
    const VehicleId other = race.addCar(24);
    race.world.vehicles.find(other)->is_free = true;
    race.step();
    race.step();
    const auto crashOf = [](VehicleId a, VehicleId b) {
        RideEvent event;
        event.kind = RideEventKind::VEHICLES_CRASH;
        event.vehicle = a;
        event.other_vehicle = b;
        event.strength = 8;
        return event;
    };
    race.step({crashOf(id, other), crashOf(other, id)});
    race.step({crashOf(other, id)});
    expect(race.player.count(SOUND_CRASH_2) == 1 && race.player.last(SOUND_CRASH_2)->place, "two that crash are heard once, from there");
    race.world.vehicles.remove(other);
    race.step({crashOf(other, id)});
    expect(race.player.count(SOUND_CRASH_2) == 1, "and one that has left isn't");
    race.step();

    race.step();
    car.signals.honk_until = race.world.step + 2;
    race.step();
    expect(race.player.isHeard(SOUND_CAR_PASS_2) && race.player.last(SOUND_CAR_PASS_2)->place, "it honks");
    race.step();
    const int honked = race.player.count(SOUND_CAR_PASS_2);
    race.player.stopEffects(0);
    race.step();
    expect(race.player.count(SOUND_CAR_PASS_2) == honked, "until the time is over");

    car.kind = VehicleKind::POLICE_CAR;
    race.step();
    expect(!race.player.isHeard(SOUND_POLICE_CAR_SIREN), "a free police car has no siren on");
    car.orders.task = CarTask::CHASE;
    race.step();
    expect(race.player.isHeard(SOUND_POLICE_CAR_SIREN) && race.player.isHeard(SOUND_CAR_ENGINE_1), "but in a chase, beside its engine");
    car.signals.siren = SirenChoice::OFF;
    race.step();
    expect(!race.player.isHeard(SOUND_POLICE_CAR_SIREN), "unless a mod switches it off");
    car.signals.siren = SirenChoice::ON;
    car.is_free = false;
    car.body.speed = 0;
    race.step();
    expect(race.player.playing() == 2 && race.player.isHeard(SOUND_POLICE_CAR_SIREN), "in the traffic it is there again instead of the engine");
    race.world.vehicles.remove(id);
    race.step();
    race.step();
    race.step();
    expect(race.player.playing() == 1, "and all of it ends when it leaves");
}

}  // namespace

int main() {
    testEngines();
    testOtherEngines();
    testWatching();
    testPlaces();
    testSplitScreen();
    testBugs();
    testVehicles();
    testFreeCars();
    testCuesOfVehicles();
    testEnd();
    testPeopleAndPolice();
    testOwnVoice();
    testNewRace();
    testCuesInPause();
    return finishTest("race_sound_test");
}
