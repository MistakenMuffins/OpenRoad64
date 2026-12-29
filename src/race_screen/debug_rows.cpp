#include "debug_rows.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "core/lang.hpp"
#include "game/physics/weapons.hpp"
#include "game/race/live_changes.hpp"
#include "game/race/put_back.hpp"
#include "game/race/rules.hpp"
#include "game/riders/pick.hpp"

namespace {

constexpr float ALL_NEAR = 0.001f;

struct TimeOfDay {
    const char* name_key;
    float sun_height;
    bool sun_rises;
};
constexpr TimeOfDay TIMES[] = {{"debug.time.morning", 10, true}, {"race.time.day", 45, false}, {"race.time.evening", 10, false}, {"race.time.night", -24, false}};
constexpr float DAYS[] = {0, 24, 12, 6, 3, 1};  // minutes

// In the order of WEATHER_PARTS.
constexpr const char* WEATHER_KEYS[] = {"race.weather.part.rain",     "race.weather.part.snow", "race.weather.part.fog",  "race.weather.part.fog_clouds",
                                        "race.weather.part.clouds",   "race.weather.part.darkness", "race.weather.part.wind", "race.weather.part.lightning", "race.weather.part.wet_road"};
static_assert(std::size(WEATHER_KEYS) == std::size(WEATHER_PARTS));

constexpr std::pair<Weapon, const char*> WEAPONS[] = {
    {Weapon::SPIKED_CLUB, "race.weapon.spiked_club"}, {Weapon::LEAD_PIPE, "race.weapon.lead_pipe"},     {Weapon::BASEBALL_BAT, "race.weapon.baseball_bat"},
    {Weapon::BATON, "race.weapon.baton"},             {Weapon::HAMMER, "race.weapon.hammer"},           {Weapon::POOL_CUE, "race.weapon.pool_cue"},
    {Weapon::PIPE_WRENCH, "race.weapon.pipe_wrench"}, {Weapon::BANANA, "race.weapon.banana"},           {Weapon::CATTLE_PROD, "race.weapon.cattle_prod"},
    {Weapon::TAZER, "race.weapon.tazer"},             {Weapon::MACE_SPRAY, "race.weapon.mace_spray"},   {Weapon::NUNCHAKU, "race.weapon.nunchaku"},
    {Weapon::CHAIN, "race.weapon.chain"}};

// In the order of GameMode.
constexpr const char* MODE_KEYS[] = {"race.mode.thrash",   "race.mode.one_lap",    "race.mode.three_laps", "race.mode.seven_laps",
                                     "race.mode.ped_hunt", "race.mode.deathmatch", "race.mode.tag",        "race.mode.cop",
                                     "race.mode.free_roam"};
static_assert(std::size(MODE_KEYS) == GAME_MODE_COUNT);

constexpr float VEHICLE_AHEAD = 200, PERSON_AHEAD = 100, POLICE_AHEAD = 100;  // metres

std::string percent(float part) { return std::format("{:.0f}", part * 100); }  // the race's letters have no sign for it
std::string plain(float number) { return std::format("{:g}", std::round(number * 100) / 100); }

MenuRow heading(const char* label_key) { return {RowKind::HEADING, langText(label_key), "", "", {}}; }

bool isCircuitTrack(const World& world, const TextId& track) {
    const TrackKind* const kind = world.content.tracks.find(track);
    return kind != nullptr && kind->path && kind->path->start != 0;
}

}  // namespace

DebugRows::DebugRows(RaceDriver& driver, const Settings& settings, const RaceChoices& choices, int player)
    : m_driver(driver), m_settings(settings), m_player(player), m_next(choices) {
    // Online the race may be another one than this PC's page has.
    const RaceRules& rules = world().rules;
    m_next.track = world().track;
    m_next.mode = rules.mode;
    m_next.level = rules.level;
    m_next.physics = {rules.steps_per_second, rules.has_n64_jumps};
    m_next.computer_riders = rules.computer_riders;
}

// --- Kinds of rows ---

MenuRow DebugRows::slider(const char* label_key, const char* help_key, float value, float least, float most, float step, std::string text, std::function<void(float)> set) const {
    MenuRow row = {RowKind::SLIDER, langText(label_key), std::move(text), langText(help_key), {}};
    row.part = std::clamp((value - least) / (most - least), 0.0f, 1.0f);
    const auto setTo = [=](float wanted) {
        const float whole = std::clamp(least + std::round((wanted - least) / step) * step, least, most);
        if (std::abs(whole - value) > ALL_NEAR) {
            set(whole);
        }
    };
    row.change = [=](int direction) { setTo(value + static_cast<float>(direction) * step); };
    row.slide = [=](float part) { setTo(least + part * (most - least)); };
    return row;
}

// `chosen` is -1 if it is none of them.
MenuRow DebugRows::choice(const char* label_key, const char* help_key, std::vector<std::string> names, int chosen, std::function<void(int)> set) const {
    const int count = static_cast<int>(names.size());
    MenuRow row = {RowKind::CHOICE, langText(label_key), chosen >= 0 && chosen < count ? names[static_cast<std::size_t>(chosen)] : "", langText(help_key), {}};
    row.choices = std::move(names);
    row.chosen = chosen;
    row.change = [=](int direction) { set(((chosen + direction) % count + count) % count); };
    return row;
}

MenuRow DebugRows::onOff(const char* label_key, const char* help_key, bool is_on, std::function<void(bool)> set) const {
    return choice(label_key, help_key, {langText("settings.off"), langText("settings.on")}, is_on ? 1 : 0, [set = std::move(set)](int chosen) { set(chosen == 1); });
}

MenuRow DebugRows::action(const char* label_key, const char* help_key, std::function<void()> run) const {
    return {RowKind::ACTION, langText(label_key), "", langText(help_key), [run = std::move(run)](int) { run(); }};
}

std::vector<MenuRow> DebugRows::usable(std::vector<MenuRow> rows) const {
    if (!m_driver.canEdit()) {
        for (MenuRow& row : rows) {
            if (canBeSelected(row)) {
                row = {RowKind::UNUSABLE, row.label, row.value, langText("debug.only_host"), {}};
            }
        }
    }
    return rows;
}

void DebugRows::changeRide(std::function<void(Ride& ride)> edit) {
    m_driver.edit([edit = std::move(edit)](World& world, const WorldMap& map) {
        std::vector<RideEvent> unheard;
        Ride ride(world, map, makeStepLength(world.rules.stepSeconds()), unheard);
        edit(ride);
    });
}

void DebugRows::changeRider(std::function<void(Rider& rider)> edit) {
    change([edit = std::move(edit), id = shownRider()](World& world) {
        if (Rider* const rider = world.riders.find(id)) {
            edit(*rider);
        }
    });
}

// --- The sky ---

std::vector<MenuRow> DebugRows::skyRows() {
    const Sky& sky = world().sky;
    const char* const time_help = m_settings.has_sunlight ? "debug.time.help" : "debug.time.no_sunlight";
    int time = -1;
    std::vector<std::string> times;
    for (const TimeOfDay& other : TIMES) {
        if (std::abs(sky.sun_height - other.sun_height) < ALL_NEAR && sky.sun_rises == other.sun_rises) {
            time = static_cast<int>(times.size());
        }
        times.push_back(langText(other.name_key));
    }
    const auto setSun = [this](float height, bool rises) {
        change([=](World& world) {
            world.sky.sun_height = height;
            world.sky.sun_rises = rises;
        });
    };
    std::vector<std::string> days;
    int day = -1;
    for (const float minutes : DAYS) {
        if (minutes == sky.day_minutes) {
            day = static_cast<int>(days.size());
        }
        days.push_back(minutes == 0 ? langText("race.day_length.still") : langText("race.day_length.minutes", {{"n", plain(minutes)}}));
    }
    std::vector<MenuRow> rows = {
        heading("race.time"),
        choice("race.time", time_help, std::move(times), time, [=](int chosen) { setSun(TIMES[chosen].sun_height, TIMES[chosen].sun_rises); }),
        slider("debug.sun_height", m_settings.has_sunlight ? "debug.sun_height.help" : time_help, sky.sun_height, -90, 90, 1, std::format("{:.0f}", sky.sun_height), [=, rises = sky.sun_rises](float height) { setSun(height, rises); }),
        onOff("debug.sun_rises", "debug.sun_rises.help", sky.sun_rises, [=, height = sky.sun_height](bool rises) { setSun(height, rises); }),
        choice("race.day_length", "race.day_length.help", std::move(days), day, [this](int chosen) { change([=](World& world) { world.sky.day_minutes = DAYS[chosen]; }); }),
        heading("debug.time_speed.heading"),
        slider("debug.time_speed", "debug.time_speed.help", world().time_speed, SLOWEST_TIME, FASTEST_TIME, 0.05f, percent(world().time_speed), [this](float speed) { change([=](World& world) { world.time_speed = speed; }); }),
        heading("race.weather"),
    };
    for (std::size_t i = 0; i < std::size(WEATHER_PARTS); i++) {
        float Weather::* const part = WEATHER_PARTS[i].second;
        rows.push_back(slider(WEATHER_KEYS[i], "race.weather.part.help", sky.weather.*part, 0, 1, 0.05f, percent(sky.weather.*part),
                              [=, this](float amount) { change([=](World& world) { world.sky.weather.*part = amount; }); }));
    }
    rows.push_back(action("debug.weather.clear", "debug.weather.clear.help", [this] { change([](World& world) { world.sky.weather = {}; }); }));
    return usable(std::move(rows));
}

// --- The road ---

std::vector<MenuRow> DebugRows::roadRows() {
    static constexpr std::pair<const char*, LightKind> SIGNALS[] = {
        {"editor.red", LightKind::RED}, {"editor.amber", LightKind::AMBER}, {"editor.green", LightKind::GREEN}, {"editor.crossing_left", LightKind::CROSSING_LEFT},
        {"editor.crossing_right", LightKind::CROSSING_RIGHT}, {"editor.warning", LightKind::WARNING}, {"editor.arrow", LightKind::ARROW}};
    constexpr float MOST = 50;  // for each kilometre
    const RaceRules& rules = world().rules;
    const PoliceRules& police = rules.police;
    // A whole number of the police's rules.
    const auto setPoliceRule = [this](auto PoliceRules::* rule) {
        return [this, rule](float amount) { change([=](World& world) { world.rules.police.*rule = static_cast<std::remove_reference_t<decltype(world.rules.police.*rule)>>(amount); }); };
    };
    std::vector<MenuRow> rows = {
        heading("race.traffic"),
        slider("race.traffic", "debug.road.help", rules.vehicles_per_km, 0, MOST, 0.5f, plain(rules.vehicles_per_km), [this](float amount) { change([=](World& world) { setTraffic(world, amount); }); }),
        action("debug.traffic.send", "debug.traffic.send.help", [this] { changeRide([](Ride& ride) { sendVehicle(ride, VEHICLE_AHEAD); }); }),
        action("debug.traffic.clear", "debug.traffic.clear.help", [this] { change(clearVehicles); }),
        heading("race.people"),
        slider("race.people", "debug.road.help", rules.people_per_km, 0, MOST, 0.5f, plain(rules.people_per_km), [this](float amount) { change([=](World& world) { setPeople(world, amount); }); }),
        action("debug.people.send", "debug.people.send.help", [this] { changeRide([](Ride& ride) { sendPerson(ride, PERSON_AHEAD); }); }),
        action("debug.people.clear", "debug.people.clear.help", [this] { change(clearPeople); }),
        heading("race.police"),
        slider("race.police", "debug.road.help", police.per_km, 0, 10, 0.1f, plain(police.per_km), [this](float amount) { change([=](World& world) { setPolice(world, amount); }); }),
        action("debug.police.send", "debug.police.send.help", [this] { changeRide([](Ride& ride) { sendPolice(ride, POLICE_AHEAD); }); }),
        slider("debug.police.chase", "debug.police.chase.help", police.chase_seconds, 0, 180, 5,
               police.chase_seconds == 0 ? langText("debug.police.chase.always") : langText("debug.seconds", {{"n", plain(police.chase_seconds)}}), setPoliceRule(&PoliceRules::chase_seconds)),
        slider("debug.police.cars", "debug.police.cars.help", static_cast<float>(police.most_cars), 0, 20, 1, std::to_string(police.most_cars), setPoliceRule(&PoliceRules::most_cars)),
        heading("debug.pickups"),
        onOff("debug.bananas", "debug.bananas.help", rules.has_bananas, [this](bool is_on) { change([=](World& world) { world.rules.has_bananas = is_on; }); }),
        heading("debug.signals"),
    };
    // Nothing here blinks by itself: that is for mods.
    for (const auto& [label_key, kind] : SIGNALS) {
        rows.push_back(onOff(label_key, "debug.signals.help", (world().signals.on & signalBit(kind)) != 0, [this, kind](bool is_on) { change([=](World& world) { world.signals.setAll(kind, is_on); }); }));
    }
    return usable(std::move(rows));
}

// --- The riders ---

bool DebugRows::isOwn(RiderId id) const { return std::ranges::find(m_driver.ownRiders(), id) != m_driver.ownRiders().end(); }

RiderId DebugRows::shownRider() const {
    if (world().riders.find(m_rider) != nullptr) {
        return m_rider;
    }
    const auto own = m_driver.ownRiders();
    return static_cast<std::size_t>(m_player) < own.size() ? own[static_cast<std::size_t>(m_player)] : RiderId();
}

void DebugRows::chooseRider(int direction) {
    std::vector<RiderId> all;
    for (const auto [id, rider] : world().riders) {
        all.push_back(id);
    }
    if (!all.empty()) {
        const auto count = std::ssize(all);
        const auto now = std::ranges::find(all, shownRider()) - all.begin();
        m_rider = all[static_cast<std::size_t>(((now + direction) % count + count) % count)];
    }
}

std::vector<MenuRow> DebugRows::riderRows() {
    constexpr float POWER_SECONDS = 60;
    std::vector<MenuRow> rows = {heading("debug.rider")};
    const RiderId shown = shownRider();
    if (const Rider* const rider = world().riders.find(shown)) {
        MenuRow who = {RowKind::CHOICE, langText("debug.rider"), rider->name, langText("debug.rider.help"), [this](int direction) { chooseRider(direction); }};
        rows.push_back(std::move(who));
        const float health = healthOf(*rider);
        rows.push_back(slider("debug.rider.bike", "debug.rider.bike.help", health, 0, 100, 5, std::format("{:.0f}", health), [this](float amount) { changeRider([=](Rider& changed) { setHealth(changed, amount); }); }));
        const float body = rider->body.max_health > 0 ? rider->body.health / rider->body.max_health : 1;
        rows.push_back(slider("debug.rider.body", "debug.rider.body.help", body, 0, 1, 0.05f, percent(body), [this](float part) { changeRider([=](Rider& changed) { changed.body.health = part * changed.body.max_health; }); }));
        if (isOwn(shown)) {
            rows.push_back(onOff("debug.rider.computer", "debug.rider.computer.help", rider->control == RiderControl::COMPUTER,
                                 [this](bool is_on) { changeRider([=](Rider& changed) { changed.control = is_on ? RiderControl::COMPUTER : RiderControl::PLAYER; }); }));
        }
        rows.push_back(choice("debug.power", "debug.power.help", {langText("debug.power.none"), "x2", "x4"}, static_cast<int>(rider->body.attack.power_up), [=, this](int chosen) {
            changeRider([=](Rider& changed) {
                changed.body.attack.power_up = static_cast<PowerUp>(chosen);
                changed.body.attack.power_up_time = chosen == 0 ? 0 : POWER_SECONDS;
            });
        }));
        std::vector<std::string> names;
        int weapon = 0;
        for (const auto& [kind, name_key] : WEAPONS) {
            weapon = kind == m_weapon ? static_cast<int>(names.size()) : weapon;
            names.push_back(langText(name_key));
        }
        rows.push_back(choice("debug.weapon", "debug.weapon.help", std::move(names), weapon, [this](int chosen) { m_weapon = WEAPONS[chosen].first; }));
        rows.push_back(action("debug.weapon.give", "debug.weapon.give.help", [this] { changeRider([kind = m_weapon](Rider& changed) { RR_riderAddWeapon(changed, kind); }); }));
        rows.push_back(action("debug.weapon.all", "debug.weapon.all.help", [this] {
            changeRider([](Rider& changed) {
                for (const auto& [kind, name_key] : WEAPONS) {
                    RR_riderAddWeapon(changed, kind);
                }
            });
        }));
        rows.push_back(action("debug.rider.put_back", "debug.rider.put_back.help", [this, shown] {
            changeRide([shown](Ride& ride) {
                if (Rider* const changed = ride.world.riders.find(shown)) {
                    ride.world.race.can_put_back = true;
                    RR_racerPutBack(ride, *changed, 0, 0, true);
                }
            });
        }));
    }
    const auto add = [this](int count) {
        change([count](World& world) {
            for (int i = 0; i < count && world.riders.size() < MOST_COMPUTER_RIDERS; i++) {
                addComputerRacer(world);
            }
        });
    };
    rows.push_back(heading("race.computer_riders"));
    rows.push_back(action("debug.riders.add", "debug.riders.add.help", [add] { add(1); }));
    rows.push_back(action("debug.riders.add_ten", "debug.riders.add.help", [add] { add(10); }));
    const Rider* const rider = world().riders.find(shown);
    if (rider != nullptr && !isSomebodys(*rider)) {
        rows.push_back(action("debug.riders.remove", "debug.riders.remove.help", [this, shown] { change([shown](World& world) { world.riders.remove(shown); }); }));
    }
    return usable(std::move(rows));
}

// --- The race's rules, and another start ---

void DebugRows::restart() {
    // Of what was changed while the race ran, only this stays.
    const RaceRules& rules = world().rules;
    m_next.handling = rules.handling;
    m_next.vehicles_per_km = rules.vehicles_per_km;
    m_next.people_per_km = rules.people_per_km;
    m_next.police = {rules.police.most_riders, rules.police.per_km};
    m_next.sun_height = world().sky.sun_height;
    m_next.day_minutes = world().sky.day_minutes;
    m_next.weather = world().sky.weather;
    m_driver.restartWith(m_next, m_settings.bugs);
}

std::vector<MenuRow> DebugRows::raceRows() {
    const RaceRules& rules = world().rules;
    std::vector<std::string> tracks, modes, levels, physics;
    std::vector<TextId> track_ids;
    std::vector<GameMode> mode_ids;
    int track = -1, mode = -1, rate = -1;
    for (const auto& [id, kind] : world().content.tracks) {
        if (kind.path) {
            track = id == m_next.track ? static_cast<int>(tracks.size()) : track;
            track_ids.push_back(id);
            tracks.push_back(langText(kind.name_key));
        }
    }
    const bool is_circuit = isCircuitTrack(world(), m_next.track);
    for (int i = 0; i < GAME_MODE_COUNT; i++) {
        if (fitsTrack(static_cast<GameMode>(i), is_circuit)) {
            mode = static_cast<GameMode>(i) == m_next.mode ? static_cast<int>(modes.size()) : mode;
            mode_ids.push_back(static_cast<GameMode>(i));
            modes.push_back(langText(MODE_KEYS[i]));
        }
    }
    for (std::size_t i = 0; i < RACE_LEVEL_COUNT; i++) {
        levels.push_back(levelLabel(static_cast<RaceLevel>(i)));
    }
    for (const PhysicsChoice& other : PHYSICS_CHOICES) {
        rate = other == m_next.physics ? static_cast<int>(physics.size()) : rate;
        physics.push_back(langText(other.has_n64_jumps ? "race.physics.n64_jumps" : "race.physics.rate", {{"n", std::to_string(other.steps_per_second)}}));
    }
    std::vector<MenuRow> rows = {
        heading("debug.now"),
        choice("race.handling", "race.handling.help", {langText("race.handling.original"), langText("race.handling.quick")}, static_cast<int>(rules.handling),
               [this](int chosen) { change([=](World& world) { world.rules.handling = static_cast<Handling>(chosen); }); }),
        onOff("debug.jumps", "debug.jumps.help", rules.has_n64_jumps, [this](bool is_on) { change([=](World& world) { world.rules.has_n64_jumps = is_on; }); }),
        onOff("debug.wheelies", "debug.wheelies.help", rules.wheelie_steps != 0, [this](bool is_on) { change([=](World& world) { world.rules.wheelie_steps = is_on ? RaceChoices{}.wheelie_steps : 0; }); }),
        onOff("debug.catch_up", "debug.catch_up.help", rules.catches_up, [this](bool is_on) { change([=](World& world) { world.rules.catches_up = is_on; }); }),
        choice("debug.everybody", "debug.everybody.help", {langText("debug.power.none"), "x2", "x4"}, static_cast<int>(world().race.everybodys_power),
               [this](int chosen) { change([=](World& world) { world.rules.everybodys_power = world.race.everybodys_power = static_cast<PowerUp>(chosen); }); }),
        heading("debug.next"),
    };
    // The Big Game chooses its races itself.
    if (!m_next.big_game) {
        rows.push_back(choice("race.track", "debug.next.help", std::move(tracks), track, [=, this](int chosen) {
            m_next.track = track_ids[static_cast<std::size_t>(chosen)];
            if (!fitsTrack(m_next.mode, isCircuitTrack(world(), m_next.track))) {
                m_next.mode = is_circuit ? GameMode::THRASH : GameMode::THREE_LAPS;
            }
        }));
        rows.push_back(choice("race.mode", "debug.next.help", std::move(modes), mode, [=, this](int chosen) { m_next.mode = mode_ids[static_cast<std::size_t>(chosen)]; }));
        rows.push_back(choice("race.level", "race.level.help", std::move(levels), static_cast<int>(raceLevel(m_next)), [this](int chosen) { m_next.level = static_cast<RaceLevel>(chosen); }));
        const ComputerRiders& riders = m_next.computer_riders;
        rows.push_back(slider("race.computer_riders", "debug.next.help", static_cast<float>(riders.count), 0, MOST_COMPUTER_RIDERS, 1, std::to_string(riders.count), [this](float count) { m_next.computer_riders.count = static_cast<int>(count); }));
        rows.push_back(slider("debug.skill", "debug.next.help", riders.skill, 0, 1, 0.05f, percent(riders.skill), [this](float skill) { m_next.computer_riders.skill = skill; }));
    }
    rows.push_back(choice("race.physics", "race.physics.help", std::move(physics), rate, [this](int chosen) { m_next.physics = PHYSICS_CHOICES[chosen]; }));
    rows.push_back(action("debug.restart", "debug.restart.help", [this] { restart(); }));
    return usable(std::move(rows));
}

// --- Numbers ---

std::vector<std::string> DebugRows::numbers(int frame_rate) const {
    constexpr float MPH = 2.23694f;  // for a metre a second
    const World& now = world();
    int free_cars = 0;
    for (const auto [id, vehicle] : now.vehicles) {
        free_cars += vehicle.is_free ? 1 : 0;
    }
    std::vector<std::string> lines = {
        langText("debug.numbers.speed", {{"pictures", std::to_string(frame_rate)}, {"steps", std::to_string(now.rules.steps_per_second)}, {"step", std::to_string(now.step)}}),
        langText("debug.numbers.count", {{"riders", std::to_string(now.riders.size())}, {"vehicles", std::to_string(now.vehicles.size())}, {"free", std::to_string(free_cars)}, {"people", std::to_string(now.people.size())}}),
    };
    if (const Rider* const rider = now.riders.find(shownRider())) {
        const auto& place = rider->machine.body.pos;
        lines.push_back(langText("debug.numbers.rider", {{"x", std::format("{:.0f}", place.x)}, {"y", std::format("{:.0f}", place.y)}, {"z", std::format("{:.0f}", place.z)}, {"mph", std::format("{:.0f}", rider->machine.body.speed * MPH)}}));
    }
    return lines;
}
