#include "race_screen.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "debug/watchdog.hpp"
#include "game/physics/collisions.hpp"
#include "game/race/track_path.hpp"
#include "game/things/seats.hpp"
#include "menu/menu_style.hpp"
#include "race_activity.hpp"
#include "race_view/daylight.hpp"

namespace {

constexpr Uint64 LONGEST_WAIT_NS = SDL_NS_PER_SECOND / 4;  // after a longer one the race goes on where it was
constexpr const char* TYPING_MENU = "base:say";
constexpr const char* PAUSE_OPTIONS = "base:pause_options";
constexpr const char* CAMERA_MENU = "base:camera";
constexpr const char* END_MENU = "base:race_end";
constexpr const char* DEMO_MENU = "base:demo";  // only drawn, in place of the HUD
constexpr CameraMode REPLAY_CAMERAS[] = {CameraMode::FOLLOW, CameraMode::AUTO, CameraMode::ORBIT_SLOW, CameraMode::POINT};
constexpr Uint64 CURSOR_NS = 3 * SDL_NS_PER_SECOND;        // it and the pause button go away that long after the last click

// Side by side, and two rows from three on.
SDL_Rect placeOf(int number, int count, const Settings& settings, SDL_Window* existing) {
    SDL_Rect screen = {0, 0, settings.window_width, settings.window_height};
    SDL_GetDisplayUsableBounds(existing != nullptr ? SDL_GetDisplayForWindow(existing) : SDL_GetPrimaryDisplay(), &screen);
    if (count == 1) {
        const int width = std::min(settings.window_width, screen.w);
        const int height = std::min(settings.window_height, screen.h);
        return {screen.x + (screen.w - width) / 2, screen.y + (screen.h - height) / 2, width, height};
    }
    constexpr int TITLE_BAR = 32;
    const int rows = count > 2 ? 2 : 1;
    const int width = screen.w / 2;
    const int height = screen.h / rows;
    return {screen.x + number % 2 * width, screen.y + number / 2 * height + TITLE_BAR, width, std::min(height - TITLE_BAR, width)};
}

}  // namespace

RaceScreen::RaceScreen(Drawing& drawing, RaceDriver& driver, GameUi& ui, Settings& settings, std::string settings_path, RaceChoices& choices, SDL_Window* window, GameSound& sound,
                       RaceFinale* finale)
    : m_drawing(drawing),
      m_driver(driver),
      m_replay(driver.replay()),
      m_ui(ui),
      m_sound(sound),
      m_settings(settings),
      m_settings_path(std::move(settings_path)),
      m_next_choices(choices),
      m_choices(choices),
      m_controls(settings.controls),
      m_letters(*drawing.renderer),
      m_pictures(drawing, settings),
      m_input(m_controls),
      m_race_sounds(sound, static_cast<std::uint32_t>(SDL_GetPerformanceCounter())),
      m_race_cues(sound, true),
      m_vsync(settings.vsync),
      m_finale(finale != nullptr ? *finale : m_own_finale),
      m_demo_camera(choices.demo.value_or(0)) {
    if (m_replay != nullptr) {
        m_choices.demo.reset();
        m_choices.player_count = 1;  // one watches, whoever rode in it
        m_choices.has_own_windows = false;
        m_replay_bar.emplace(*m_replay);
    }
    m_input.setDevices(assignDevices(m_choices, m_controls, connectedGamepads()));
    drawing.renderer->setSettings(renderSettings(settings));
    updateSky(drawing, settings);
    ui.enterRace(m_pictures);  // loads the mods, if nobody has yet
    const std::vector<Mod> mods = withOwnVisuals(driver.mods(), ui.ownMods());
    sound.useMods(mods, GameSound::NOT_OF_UI);
    m_has_effects = haveEffects(mods);
    std::ranges::copy_if(mods, std::back_inserter(m_drawn_mods), [](const Mod& mod) { return mod.files.contains("ui.lua"); });
    setActions();
    openWindows(window);
    begin();
}

RaceScreen::~RaceScreen() {
    catchMouse(false);
    stopRumble(true);
    closeMenu();
    m_sound.stopEffects();
    m_sound.ownCues().forgetWaiting();
    m_sound.fadeInMusic();  // a pause has muted it, and so does the end of a replay
    m_ui.leaveRace();
}

void RaceScreen::placeAround() {
    const World& world = m_driver.world();
    if (m_track == world.track) {
        return;
    }
    m_track = world.track;
    const TrackKind* const track = world.content.tracks.find(world.track);
    ShownArea area;
    if (track != nullptr && track->path) {
        area = m_drawing.assets.world.areaAt(track->path->start_place.x, track->path->start_place.y);
    }
    std::vector<std::size_t> places;
    m_around.instances = worldInstances(m_drawing, area, &m_standing_parts, &places);
    m_taken.begin(std::move(places));
    m_standing_lights.clear();
    m_standing_emitters.clear();
    std::uint32_t number = 0;
    if (world.content.things) {
        for (const StandingThing& thing : world.content.things->standing) {
            if (isShown(m_drawing.assets.world.cells[thing.cell], area)) {
                addStandingLights(number, thing.model, thing.position, thing.rotation, thing.scale);
            }
            number++;
        }
    }
    for (const PlacedObject& object : world.placed_objects) {
        Instance sign;
        sign.model = m_drawing.uploaded.model(m_drawing.assets.world.object_kinds[static_cast<std::size_t>(object.kind)].model);
        sign.position = {object.position.x, object.position.y, object.position.z};
        sign.rotation = object.rotation;
        if (const Model* const model = m_drawing.assets.models.find(m_drawing.assets.world.object_kinds[static_cast<std::size_t>(object.kind)].model)) {
            m_standing_parts.add(m_around.instances.size(), *model, sign.position);
        }
        m_around.instances.push_back(sign);
        addStandingLights(number++, m_drawing.assets.world.object_kinds[static_cast<std::size_t>(object.kind)].model, object.position, object.rotation);
    }
    m_show->ignoreLight(m_around.instances, world.content);
    m_around.background.panorama = m_drawing.sky;
}

void RaceScreen::addStandingLights(std::uint32_t number, const TextId& model, const Vec3f& place, const Quat& rotation, const Vec3f& scale) {
    const Vec3d precise = {place.x, place.y, place.z};
    if (const Model* const shape = m_drawing.assets.models.find(model); shape != nullptr && !shape->emitters.empty()) {
        m_standing_emitters.push_back({{model, {precise, rotation, shape->lowest.z, scale, StandingParts::phaseAt(precise)}}, number});
    }
    if (const std::vector<ObjectLight>* const lights = findLights(model, m_driver.world().content.object_lights, m_drawing.assets.object_lights)) {
        const Model* const shape = m_drawing.assets.models.find(model);
        if (!lights->empty() && shape != nullptr) {
            m_standing_lights.push_back({RunningLights(*lights, *shape, m_drawing.assets.textures), {precise, rotation, shape->lowest.z, scale, StandingParts::phaseAt(precise)}, number});
        }
    }
}

void RaceScreen::openWindows(SDL_Window* existing) {
    const int count = m_choices.has_own_windows ? m_choices.player_count : 1;
    m_is_in_program_window = count == 1 && existing != nullptr;
    std::vector<RaceWindow::Options> options(static_cast<std::size_t>(count));
    for (int i = 0; i < count; i++) {
        RaceWindow::Options& window = options[static_cast<std::size_t>(i)];
        window.vsync = m_settings.vsync;
        window.title = count == 1 ? "Open Road 64" : langText("race.player", {{"n", std::to_string(i + 1)}});
        if (!m_is_in_program_window) {
            window.place = placeOf(i, count, m_settings, existing);
        }
    }
    for (const RaceWindow::Options& window : options) {
        m_windows.push_back(std::make_unique<RaceWindow>(*m_drawing.renderer, m_letters, m_pictures, window, m_windows.empty() ? existing : nullptr));
    }
    m_has_windows = std::ranges::all_of(m_windows, [](const auto& window) { return window->isOpen(); });
    if (!m_has_windows) {
        return;
    }
    if (m_is_in_program_window) {
        return;  // the player has it in front of him already, in the size he likes
    }
    if (count == 1 && m_settings.fullscreen) {
        SDL_SetWindowFullscreen(m_windows[0]->window(), true);
    }
    for (const auto& window : m_windows) {
        SDL_ShowWindow(window->window());
    }
    SDL_RaiseWindow(m_windows[0]->window());
}

void RaceScreen::takeModInputs() {
    const std::vector<TextId>& names = m_driver.world().content.mod_inputs;
    std::vector<ModInputOf> inputs(names.size());
    for (const Mod& mod : names.empty() ? std::vector<Mod>() : m_driver.mods()) {
        for (const ModInput& input : mod.inputs) {
            if (const auto found = std::ranges::find(names, mod.info.id + ":" + input.id, &TextId::text); found != names.end()) {
                inputs[static_cast<std::size_t>(found - names.begin())] = {mod.info.id, input};
            }
        }
    }
    m_input.setModInputs(m_settings.mods, std::move(inputs));
}

void RaceScreen::begin() {
    m_race_number = m_driver.raceNumber();
    m_race_sounds.begin();
    m_race_cues.begin();
    m_sound.ownCues().forgetWaiting();
    m_weather.begin(m_driver.world().sky);
    const Attachments& attachments = m_driver.world().content.attachments;
    const Gestures& gestures = m_driver.world().content.gestures;
    const ContentList<RiderModel>& rider_models = m_driver.world().content.rider_models;
    const ContentList<AddedVehicle>& vehicles = m_driver.world().content.added_vehicles;
    if (!m_mod_models && (attachments.kinds.size() > 0 || vehicles.size() > 0 || gestures.kinds.size() > 0 || rider_models.size() > 0 || m_has_effects || !m_drawn_mods.empty())) {
        const std::vector<Mod> mods = withOwnVisuals(m_driver.mods(), m_ui.ownMods());
        m_mod_models.emplace(*m_drawing.renderer, mods, attachments);
        for (const auto& [id, vehicle] : vehicles) {
            m_mod_models->addModel(mods, vehicle.model);
        }
        m_mod_models->addRiderModels(mods, rider_models, m_drawing.assets);
        m_mod_models->addGestures(mods, gestures, m_drawing.assets);
        m_mod_models->addEffects(mods);
        m_mod_models->drawsFrom(std::exchange(m_drawn_mods, {}));
        m_pictures.useModsOwn(&*m_mod_models);
    }
    m_show.emplace(m_drawing.assets, m_drawing.uploaded, m_mod_models ? &m_mod_models->models() : nullptr, m_mod_models ? &m_mod_models->effects() : nullptr);
    placeAround();
    const std::vector<RaceView> before = std::exchange(m_views, {});
    m_watches.assign(m_driver.ownRiders().size(), {});
    const std::span<const RiderId> riders = m_driver.ownRiders();
    const std::vector<ScreenPart> parts = splitScreen(static_cast<int>(riders.size()));
    for (std::size_t i = 0; i < riders.size(); i++) {
        ScreenPart part = parts[i];
        if (m_choices.has_own_windows) {
            part = {};
            part.window = static_cast<int>(i);
        }
        RaceView& view = m_views.emplace_back(riders[i], part);
        if (i < before.size()) {  // the player's camera stays as he set it
            view.camera.pitch = before[i].camera.pitch;
            view.camera.pitch_change = before[i].camera.pitch_change;
            view.camera.zoom = before[i].camera.zoom;
        }
    }
    if (isShow()) {
        chooseDemoCamera();
    }
    m_step_ns = stepNs();
    m_next_step_ns = 0;
    m_can_change = false;
    m_ui.scripts().setRace(&m_driver.world(), riders);
    if (m_shows_end) {  // online the host has begun another race meanwhile
        closeMenu(false);
        m_shows_end = m_has_ended = false;
    }
    if (m_replay == nullptr && !isRaceOver()) {
        m_finale.has_begun = false;
        m_ui.scripts().raceStarted();
    }
    takeModInputs();
    step();  // puts everybody on the grid
}

// --- Moving on ---

void RaceScreen::step() {
    const World& world = m_driver.world();
    const std::span<const RiderId> own = m_driver.ownRiders();
    for (std::size_t i = 0; i < own.size(); i++) {
        const Rider* const rider = world.riders.find(own[i]);
        m_had_lights[i] = rider != nullptr && rider->has_lights;
    }
    m_inputs = inputs();
    m_events.clear();
    m_driver.step(m_inputs, m_events);
    noticeOwnLights();

    m_show->shows_all_vehicles = m_settings.always_show_cars;
    m_show->step(world, m_driver.corrections());
    for (std::size_t i = 0; i < m_views.size(); i++) {
        RaceView& view = m_views[i];
        view.watch(riderFor(i));  // online somebody can get another during the race
        view.is_race_over = world.race.phase == RacePhase::OVER;
        view.step(*m_show, raceSeconds(), ground(), m_settings.bugs, world.rules.stepSeconds());
    }
}

// --- Watching the others ---

namespace {

bool canRide(const Rider* rider) { return rider != nullptr && !rider->info.wrecked && !rider->info.busted; }

// Players come before the computer's riders, each kind by place.
std::vector<RiderId> ridersToWatch(const World& world) {
    std::vector<RiderId> riders;
    for (const TrackPos& place : world.race.order) {
        const Rider* const rider = world.riders.find(place.rider);
        if (canRide(rider) && rider->is_active && (rider->player != 0 || !rider->info.is_cop)) {
            riders.push_back(place.rider);
        }
    }
    std::ranges::stable_partition(riders, [&](RiderId id) { return world.riders.find(id)->player != 0; });
    return riders;
}

}  // namespace

bool RaceScreen::canWatchOthers() const {
    return m_driver.hasOthers() || (m_replay == nullptr && !m_choices.demo && m_driver.world().rules.goes_on_without_players);
}

bool RaceScreen::isWatching(std::size_t player) const { return player < m_watches.size() && m_watches[player].rider.has_value(); }

void RaceScreen::watchNext(std::size_t player, int direction) {
    const std::vector<RiderId> riders = ridersToWatch(m_driver.world());
    if (riders.empty()) {
        return;  // the last one stays in sight
    }
    Watch& watch = m_watches[player];
    const auto count = std::ssize(riders);
    const auto now = watch.rider ? std::ranges::find(riders, *watch.rider) - riders.begin() : count;
    watch.rider = riders[static_cast<std::size_t>(now == count ? 0 : (now + direction + count) % count)];
    watch.seconds_out = 0;
}

// A wreck is seen to its end before the view goes on to somebody else. Left and right choose another one.
RiderId RaceScreen::riderFor(std::size_t player) {
    constexpr float SHOWN_BUSTED = 4, SHOWN_WRECKED = 1;  // seconds; a wreck has already lain there for some before it counts
    constexpr int STEERED = 64;     // of 127
    const World& world = m_driver.world();
    const std::span<const RiderId> own = m_driver.ownRiders();
    const RiderId rider = player < own.size() ? own[player] : RiderId();
    Watch& watch = m_watches[player];
    if (!canWatchOthers() || canRide(world.riders.find(rider))) {
        watch = {};
        return rider;
    }
    const int steer = m_inputs[player].steer >= STEERED ? 1 : m_inputs[player].steer <= -STEERED ? -1 : 0;
    const bool wants_other = watch.rider && steer != 0 && steer != watch.steer;
    watch.steer = steer;
    const Rider* const shown = world.riders.find(watch.rider.value_or(rider));
    watch.seconds_out = canRide(shown) ? 0 : watch.seconds_out + world.rules.stepSeconds();
    const float shown_out = shown != nullptr && shown->info.wrecked ? SHOWN_WRECKED : SHOWN_BUSTED;
    if (wants_other || shown == nullptr || (watch.seconds_out > shown_out && !isRaceOver())) {
        watchNext(player, wants_other ? steer : 1);
    }
    return watch.rider.value_or(rider);
}

void RaceScreen::redoIfChanged() {
    std::vector<RiderInput> wanted = inputs();
    if (wanted == m_inputs) {
        return;
    }
    m_inputs = std::move(wanted);
    m_events.clear();
    m_driver.redo(m_inputs, m_events);
    noticeOwnLights();

    const World& world = m_driver.world();
    m_show->redo(world, m_part_of_step, m_driver.corrections());
    for (RaceView& view : m_views) {
        view.is_race_over = world.race.phase == RacePhase::OVER;
        view.redo(*m_show, raceSeconds(), ground(), m_settings.bugs, world.rules.stepSeconds(), m_part_of_step);
    }
}

bool RaceScreen::isInMenu(std::size_t player) const {
    const int number = static_cast<int>(player);
    return (m_menu && m_menu_player == number && !isTyping()) || (isDebugWithKeys() && m_debug->player() == number);
}

std::vector<RiderInput> RaceScreen::inputs() const {
    std::vector<RiderInput> result(m_views.size());
    for (std::size_t i = 0; i < result.size(); i++) {
        // The one who types may have no keys of his own, and then he uses somebody else's.
        result[i] = isInMenu(i) ? RiderInput{} : m_input.inputOf(static_cast<int>(i), !isTyping());
    }
    return result;
}

float RaceScreen::raceSeconds() const { return static_cast<float>(m_driver.world().step) * m_driver.world().rules.stepSeconds(); }

void RaceScreen::tellEvents() {
    feel(m_events);
    m_show->tell(m_events, m_views, m_settings.bugs);
    std::vector<RiderId> listeners;
    std::ranges::transform(m_views, std::back_inserter(listeners), &RaceView::rider);
    const World& world = m_driver.world();
    m_race_sounds.tell(world, m_events, {listeners, m_settings.bugs, m_settings.vary_sounds, m_settings.other_engines});
    m_show->tellEffects(world.cues, world.step, world.rules.steps_per_second);
    m_race_cues.tell(m_race_sounds.isSilent() ? Cues() : world.cues,  // then nothing of it is to be heard any more
                     {world.step, world.rules.steps_per_second, listeners, shownPlaces()});
    m_ui.scripts().setRace(&m_driver.world(), m_driver.ownRiders());
    if (m_replay == nullptr) {  // what the scripts have counted in the last race stays
        m_ui.scripts().sendRideEvents(m_events);
    }
}

// Not while the race stands still or is over, nor while another program has the keyboard, unless gamepads work there too.
bool RaceScreen::mayRumble() const {
    return !isStopped() && !isRaceOver() && m_replay == nullptr && (m_settings.background_input || SDL_GetKeyboardFocus() != nullptr);
}

void RaceScreen::stopRumble(bool all) {
    std::erase_if(m_shaken, [&](SDL_JoystickID gamepad) {
        const int player = m_input.whoHas(gamepad);
        if (!all && player >= 0 && m_input.deviceInUse(player) == gamepad) {
            return false;
        }
        SDL_RumbleGamepad(SDL_GetGamepadFromID(gamepad), 0, 0, 0);
        return true;
    });
}

// The original shakes the controller for every hard hit, and longer for a blow that takes no health.
void RaceScreen::feel(const std::vector<RideEvent>& events) {
    if (!mayRumble()) {
        return;
    }
    for (const RideEvent& event : events) {
        const bool is_hit = event.kind == RideEventKind::BIKES_TOUCH || event.kind == RideEventKind::HIT_WALL ||
                            event.kind == RideEventKind::HIT_OBJECT || event.kind == RideEventKind::HIT_VEHICLE ||
                            event.kind == RideEventKind::HIT_GROUND;
        const bool is_daze = event.kind == RideEventKind::STUNNED || event.kind == RideEventKind::BLINDED;
        const bool is_blow = is_daze || event.kind == RideEventKind::BLOW || event.kind == RideEventKind::BIKE_KICKED || event.kind == RideEventKind::WHEEL_JAMMED;
        const bool is_person = event.kind == RideEventKind::HIT_PERSON;
        const bool is_crash = (event.kind == RideEventKind::VEHICLE_HIT_THING || event.kind == RideEventKind::VEHICLES_CRASH) && event.strength * IMPULSE_PER_SPEED >= HARD_HIT;
        if (!is_crash && !(is_hit && event.strength >= HARD_HIT) && !is_blow && !is_person && event.kind != RideEventKind::CRASH) {
            continue;
        }
        for (std::size_t player = 0; player < m_views.size(); player++) {
            const RaceView& view = m_views[player];
            if (is_crash ? !sitsIn(view, event.vehicle, {}) && !sitsIn(view, event.other_vehicle, {}) : view.rider != event.rider) {
                continue;
            }
            const SDL_JoystickID device = m_input.deviceInUse(static_cast<int>(player));
            const Uint16 strength = rumbleStrength(m_controls.players[player].rumble);
            if (device == KEYS_AND_MOUSE || strength == 0) {
                continue;
            }
            const bool is_long = is_daze || (event.kind == RideEventKind::BLOW && event.strength == 0);
            SDL_RumbleGamepad(SDL_GetGamepadFromID(device), strength, strength, is_long ? RUMBLE_MS * 3 / 2 : RUMBLE_MS);
            if (std::ranges::find(m_shaken, device) == m_shaken.end()) {
                m_shaken.push_back(device);
            }
        }
    }
}

// The first step begins with the first picture.
void RaceScreen::startClock(Uint64 now_ns) {
    m_next_step_ns = now_ns + m_step_ns;
    m_last_ns = now_ns;
    m_part_of_step = 0;
    if (m_driver.canRedo()) {
        m_input.lookAt(now_ns);
        step();
        m_can_change = true;
    }
}

void RaceScreen::openMenuIfFocusLost() {
    if (!m_lost_focus) {
        return;
    }
    m_lost_focus = false;
    // Not if it only went from one of our windows to the next.
    if (SDL_GetKeyboardFocus() == nullptr && !m_settings.background_input) {
        openMenuIfItStops(0);
    }
}

// While the menu stops the race. Returns how many of the `seconds` go by in the pictures.
float RaceScreen::standStill(Uint64 now_ns, float seconds) {
    m_can_change = false;  // the pictures stop where this step ends
    m_input.advanceTo(now_ns);
    if (m_part_of_step < 1) {
        // The pictures get to the last step first.
        m_part_of_step = std::min(m_part_of_step + static_cast<float>(now_ns - m_last_ns) / static_cast<float>(m_step_ns), 1.0f);
    } else {
        if (m_moves_camera && seconds > 0) {
            // The camera glides to where the player wants it, while the race stands still.
            m_views[static_cast<std::size_t>(m_menu_player)].step(*m_show, raceSeconds(), ground(), m_settings.bugs, seconds);
        }
        seconds = 0;
    }
    // Go on from the same moment between two steps.
    m_next_step_ns = now_ns + static_cast<Uint64>((1 - m_part_of_step) * static_cast<float>(m_step_ns)) + 1;
    return seconds;
}

// In slow motion they take longer. A race can change that at any time.
Uint64 RaceScreen::stepNs() const { return static_cast<Uint64>(m_driver.stepSeconds() * 1e9); }

// How much of the race goes by in a second.
float RaceScreen::timeSpeed() const { return static_cast<float>(m_driver.world().rules.stepSeconds() / m_driver.stepSeconds()); }

// All steps that are due, and how far the picture is in the last one.
void RaceScreen::rideOn(Uint64 now_ns) {
    if (now_ns > m_next_step_ns + LONGEST_WAIT_NS) {
        m_next_step_ns = now_ns;
    }
    m_next_step_ns = m_driver.nextStep(m_next_step_ns, now_ns);
    if (m_driver.raceNumber() != m_race_number) {
        begin();
        m_next_step_ns = m_driver.nextStep(now_ns + m_step_ns, now_ns);
    }
    while (m_next_step_ns <= now_ns) {
        takeStep(now_ns);
        m_step_ns = stepNs();
        m_next_step_ns = m_driver.nextStep(m_next_step_ns + m_step_ns, now_ns);
    }
    if (m_can_change) {
        m_input.lookAt(now_ns);
        redoIfChanged();
    }
    m_part_of_step = std::clamp(1 - static_cast<float>(m_next_step_ns - now_ns) / static_cast<float>(m_step_ns), 0.0f, 1.0f);
    if (m_choices.demo) {
        endDemoInTime();
    } else if (isRaceOver() && !m_is_done && !m_shows_end && m_replay == nullptr) {
        showEnd();
    }
}

// The one that is due at m_next_step_ns. Its events count only once nothing can change it any more.
void RaceScreen::takeStep(Uint64 now_ns) {
    m_input.advanceTo(m_next_step_ns);
    if (!m_driver.canRedo()) {
        step();
        tellEvents();
        return;
    }
    // The time of the step before is over: now it is certain. The next one begins.
    if (m_can_change) {
        redoIfChanged();
    }
    tellEvents();
    m_input.lookAt(std::min(now_ns, m_next_step_ns + m_step_ns));
    step();
    m_can_change = true;
    m_part_of_step = 0;
}

// The original's race has its own volume, and once it is over that of the menus. Its pause menu is silent, but whoever chooses
// a volume there has to hear it.
std::optional<Vec3f> RaceScreen::shownPlace(RiderId id) const {
    const ShownRider* const rider = findRider(m_show->riders, id);
    return rider != nullptr ? std::optional(sightBetween(*rider, m_part_of_step).bike_middle) : std::nullopt;
}

std::optional<Vec3f> RaceScreen::shownPlace(VehicleId id) const {
    const auto vehicle = std::ranges::find(m_show->vehicles, id, &ShownVehicle::id);
    return vehicle != m_show->vehicles.end() ? std::optional(vehicle->placeAt(m_part_of_step).place) : std::nullopt;
}

std::optional<Vec3f> RaceScreen::shownPlace(PersonId id) const {
    const auto person = std::ranges::find(m_show->people, id, &ShownPerson::id);
    return person != m_show->people.end() ? std::optional(person->placeAt(m_part_of_step).place) : std::nullopt;
}

std::optional<Vec3f> RaceScreen::shownPlace(ObjectId id) const {
    const auto object = std::ranges::find(m_show->objects, id, &ShownObject::id);
    return object != m_show->objects.end() ? std::optional(object->placeAt(m_part_of_step).place) : std::nullopt;
}

CueSounds::Places RaceScreen::shownPlaces() const {
    return {[this](RiderId id) { return shownPlace(id); }, [this](VehicleId id) { return shownPlace(id); }, [this](ObjectId id) { return shownPlace(id); },
            [this](VehicleId vehicle, ObjectId object) { return std::ranges::any_of(m_views, [&](const RaceView& view) { return sitsIn(view, vehicle, object); }); }};
}

bool RaceScreen::sitsIn(const RaceView& view, VehicleId vehicle, ObjectId object) const {
    const Rider* const rider = m_driver.world().riders.find(view.rider);
    return rider != nullptr && ((vehicle && rider->seat.vehicle == vehicle) || (object && rider->seat.object == object));
}

std::vector<WorldDrawList> RaceScreen::drawWorld() {
    std::vector<WorldDrawList> drawn(m_views.size());
    for (RaceView& view : m_views) {
        view.own_place.reset();
    }
    UiScripts& scripts = m_ui.scripts();
    if (!scripts.hasWorldDrawings()) {
        return drawn;
    }
    scripts.setRace(&m_driver.world(), m_driver.ownRiders());
    const PicturePlaces places = {[this](RiderId id) { return shownPlace(id); }, [this](PersonId id) { return shownPlace(id); },
                                  [this](VehicleId id) { return shownPlace(id); }, [this](ObjectId id) { return shownPlace(id); }};
    for (std::size_t i = 0; i < m_views.size(); i++) {
        RaceView& view = m_views[i];
        if (m_driver.world().riders.find(view.rider) == nullptr) {
            continue;
        }
        const ScreenPart& part = view.part;
        const float width = m_windows[static_cast<std::size_t>(part.window)]->width();
        UiView shown;
        shown.width = (part.right - part.left) * width * VIEW_HEIGHT / ((part.bottom - part.top) * SCREEN_HEIGHT);
        shown.pixel = 1 / (part.bottom - part.top);
        shown.players = static_cast<int>(std::ranges::count(m_views, part.window, [](const RaceView& other) { return other.part.window; }));
        shown.column = part.left > 0 ? 1 : 0;
        shown.row = part.top > 0 ? 1 : 0;
        shown.seconds = m_around.seconds;
        shown.rider = view.rider;
        CameraPlace camera = view.shownPlace(m_part_of_step);
        const WorldEye before = {camera.eye, camera.target};
        WorldEye eye = before;
        drawn[i] = scripts.drawWorld(shown, eye, places);
        if (RR_vec3Distance(eye.eye, before.eye) > 0 || RR_vec3Distance(eye.target, before.target) > 0) {
            const Vec3f ahead = RR_vec3Sub(eye.target, eye.eye);
            const bool looks_down = std::hypot(ahead.x, ahead.y) < 0.001f * std::abs(ahead.z);
            view.own_place = CameraPlace{eye.eye, eye.target, looks_down ? Vec3f{1, 0, 0} : Vec3f{0, 0, 1}, camera.middle};
        }
    }
    return drawn;
}

void RaceScreen::addParticles() {
    for (const NewParticle& particle : m_ui.scripts().takeParticles()) {
        const std::optional<DrawKnowledge::Size> size = particle.picture.empty() ? std::nullopt : m_pictures.pictureSize(particle.picture);
        const TextureId texture = size ? m_pictures.texture(particle.picture) : TextureId();
        m_show->addParticle(particle, texture, size && size->width > 0 ? size->height / size->width : 1);
    }
}

void RaceScreen::hear(Uint64 now_ns) {
    const MusicLevel level = m_choices.demo ? MusicLevel::INTRO : isRaceOver() ? MusicLevel::MENU : MusicLevel::RACE;
    std::optional<MusicLevel> tried = m_menu ? m_menu->settingsMenu().musicToHear(level) : std::nullopt;
    const std::vector<UiScripts::OpenMenu>& open = m_ui.scripts().openMenus();
    if (m_menu && !m_menu->settingsMenu().isOpen() && !open.empty() && open.back().id == PAUSE_OPTIONS && open.back().selected == "music") {
        tried = MusicLevel::RACE;
    }
    m_sound.setMusicLevel(level);
    m_sound.tryMusic(tried);
    if (isStopped() && !tried) {
        m_sound.muteMusic();
    }
    std::vector<Listener> listeners;
    for (const RaceView& view : m_views) {
        if (const ShownRider* const rider = findRider(m_show->riders, view.rider)) {
            const CameraPlace camera = view.shownPlace(m_part_of_step);
            Vec2f ahead = RR_vec3ToVec2(RR_vec3Sub(camera.target, camera.eye));
            RR_vec2Normalize(ahead);
            listeners.push_back({sightBetween(*rider, m_part_of_step).bike_middle, {ahead.x, ahead.y, 0}});
        }
    }
    m_sound.mixer().setListeners(listeners);
    m_sound.mixer().setEffectsSpeed(std::sqrt(timeSpeed()));  // as deep as they really were nothing would be heard of them
    const CueSounds::Places places = shownPlaces();
    std::vector<RiderId> own_riders;
    std::ranges::transform(m_views, std::back_inserter(own_riders), &RaceView::rider);
    const Cues own_cues = m_ui.scripts().takeCues();
    m_sound.ownCues().tell(own_cues, {0, 1, own_riders, places, isStopped()});
    m_show->tellOwnEffects(own_cues);
    m_sound.ownCues().follow(own_riders, places);
    m_race_cues.follow(own_riders, places);
    m_sound.chooseSong(!own_cues.song.empty() ? own_cues.song : m_driver.world().cues.song);
    m_race_sounds.follow({places.rider, places.vehicle, [&places](VehicleId id) { return places.is_own(id, {}); }});
    m_sound.update(m_settings, now_ns);
}

void RaceScreen::moveOn(Uint64 now_ns) {
    if (m_next_step_ns == 0) {
        startClock(now_ns);
    }
    openMenuIfFocusLost();
    if (m_replay != nullptr) {
        updateReplay(now_ns);
    }
    if (m_driver.isOver()) {
        m_is_done = true;
        return;
    }
    float seconds = std::min(static_cast<float>(now_ns - m_last_ns) / 1e9f, 0.1f);
    const float sky_seconds = showsDebug() ? seconds : 0;  // while the race stands still: there one sees what one changes
    // Rain falls sideways because one rides through it. So it doesn't while nobody rides on, although the camera's speed is kept.
    const bool rides_on = !isStopped() && (m_replay == nullptr || !m_replay->isPaused());
    constexpr float UPRIGHT_SECONDS = 0.3f;
    m_rain_slant = std::clamp(m_rain_slant + (rides_on ? seconds : -seconds) / UPRIGHT_SECONDS, 0.0f, 1.0f);
    if (isStopped()) {
        seconds = standStill(now_ns, seconds);
    } else {
        rideOn(now_ns);
    }
    stopRumble(!mayRumble());
    if (m_menu) {
        m_menu->setTime(now_ns);
    }

    m_last_ns = now_ns;
    lookAround(seconds);
    seconds *= timeSpeed();
    m_around.seconds += seconds;
    m_part_clock.advance(seconds, m_driver.world().sky.weather.wind);
    m_standing_parts.pose(m_around, m_part_clock);
    RaceLook look;
    look.parts = m_part_clock;
    look.ground.emplace(ground());
    look.rain_slant = m_rain_slant;
    look.bugs = m_settings.bugs.only(BugScope::LOOK_ONLY);
    look.detail_distance = m_drawing.renderer->settings().detail_distance;
    constexpr float MARK_DISTANCES[] = {65, 200, 400};  // for each DrawDistance
    look.mark_distance = MARK_DISTANCES[static_cast<std::size_t>(m_drawing.renderer->settings().draw_distance)];
    look.has_flat_shadows = !m_drawing.renderer->settings().has_shadows;
    showSky(std::max(seconds, sky_seconds));
    look.fog_clouds = m_weather.fogClouds(m_around);
    look.darkness = darknessOf(m_around.sunlight);
    look.has_blinkers = m_drawing.renderer->settings().has_halos;
    look.seconds = m_around.seconds;
    const Rgba &direct = m_around.sunlight.direct, &around = m_around.sunlight.around;
    look.daylight = {std::min(direct.red + around.red, 1.0f), std::min(direct.green + around.green, 1.0f), std::min(direct.blue + around.blue, 1.0f), 1};
    m_taken.update(m_around, m_driver.world().taken_things);
    showStandingLights(look.darkness);
    const std::vector<WorldDrawList> drawn = drawWorld();
    addParticles();
    m_show->emitting.clear();
    for (const StandingEmitters& thing : m_standing_emitters) {
        if (!m_taken.has(thing.number)) {
            m_show->emitting.push_back(thing.what);
        }
    }
    m_show->draw(m_part_of_step, seconds, look, m_views);
    for (std::size_t i = 0; i < m_views.size(); i++) {
        m_show->addDrawing(m_views[i], drawn[i], look, [this](const TextId& picture) { return m_pictures.texture(picture); });
    }
    hear(now_ns);
    const bool shows_cursor = showsPauseButton() || (m_replay_bar && m_replay_bar->isShown(now_ns));
    if (!m_menu && !m_debug && !shows_cursor && SDL_CursorVisible()) {
        SDL_HideCursor();
    }
    catchMouse(true);
}

void RaceScreen::showStandingLights(float darkness) {
    const World& world = m_driver.world();
    m_around.lights.clear();
    m_around.windows = world.road_lights.windows ? m_drawing.windows : nullptr;
    m_around.window_light = darkness;
    const LightKinds by_switches = switchedOn(world.road_lights.street_lamps, world.signals.on);
    const bool has_blinkers = m_drawing.renderer->settings().has_halos;
    for (const StandingLights& thing : m_standing_lights) {
        if (m_taken.has(thing.number)) {
            continue;
        }
        const LightKinds on = world.signals.rulesOf(thing.number).lit(by_switches);
        if (const std::size_t place = m_taken.placeOf(thing.number); thing.lights.hasBlinkers() && place != TakenFromView::NOT_SHOWN) {
            m_around.instances[place].has_dark_blinkers = (on & lightBit(LightKind::BLINKER)) == 0;
        }
        if ((on & ALL_LAMPS) != 0 && darkness > 0) {
            addLights(m_around.lights, thing.lights.at(m_around.seconds, &m_part_clock, thing.thing.phase), thing.thing, darkness, false, on);
        }
        if (thing.lights.hasSignals()) {
            addSignals(m_around.lights, thing.lights.at(m_around.seconds, &m_part_clock, thing.thing.phase), thing.thing, darkness, on);
        }
        if (has_blinkers && thing.lights.hasBlinkers()) {
            addBlinkers(m_around.lights, thing.lights.at(m_around.seconds, &m_part_clock, thing.thing.phase), thing.thing, darkness, on);
        }
    }
}

// Without the sunlight of the settings it is always the original's day, but everybody has the same weather.
void RaceScreen::showSky(float seconds) {
    const Sky& sky = m_driver.world().sky;
    m_weather.update(sky, static_cast<double>(raceSeconds()) + static_cast<double>((m_part_of_step - 1) * m_driver.world().rules.stepSeconds()), seconds);
    m_around.sunlight = sunlightAt(m_drawing.renderer->settings().has_sunlight ? sky.sun_height : Sky{}.sun_height, sky.sun_rises);
    m_weather.addTo(m_around);
}

// While the crashes are shown there is nothing to point at.
bool RaceScreen::watchesWithMouse() const { return m_replay != nullptr && m_replay->showsCrashes() && !m_menu; }

// The menus, the debug panel, the end of the race and replays need the pointer.
bool RaceScreen::hasMouseInRide() const { return m_input.whoLooksWithMouse() >= 0 && !m_menu && !m_debug && !m_shows_end && !isShow(); }

// Keeps it inside the window of the one who looks with it, where it can be moved without end. SDL lets it go by itself while
// another program has the keyboard.
void RaceScreen::catchMouse(bool may_have_it) {
    const int player = !may_have_it ? -1 : watchesWithMouse() ? 0 : hasMouseInRide() ? m_input.whoLooksWithMouse() : -1;
    const int owner = player >= 0 ? m_views[static_cast<std::size_t>(player)].part.window : -1;
    for (std::size_t i = 0; i < m_windows.size(); i++) {
        SDL_Window* const window = m_windows[i]->window();
        const bool has_it = static_cast<int>(i) == owner;
        if (window != nullptr && SDL_GetWindowRelativeMouseMode(window) != has_it) {
            SDL_SetWindowRelativeMouseMode(window, has_it);
        }
    }
}

// With the right sticks of those who have the camera there, and the mouse.
void RaceScreen::lookAround(float seconds) {
    for (std::size_t i = 0; i < m_views.size(); i++) {
        constexpr float RADIANS_EACH_COUNT = 0.0015f;  // of the mouse
        const bool is_watcher = m_replay != nullptr;
        StickPush push = is_watcher ? m_input.watcherPush() : m_input.stickPushOf(static_cast<int>(i));
        const SDL_FPoint way = is_watcher ? std::exchange(m_watcher_way, {}) : m_input.takeMouseWay(static_cast<int>(i));
        push.turned = way.x * RADIANS_EACH_COUNT;
        push.raised = way.y * RADIANS_EACH_COUNT;
        if (isInMenu(i)) {
            push = {.is_on = push.is_on};  // the stick may be for the menu
        }
        m_views[i].lookAround(push, ground(), seconds, m_part_of_step);
    }
}

// --- Input and menus ---

RaceWindow* RaceScreen::windowOf(const SDL_Event& event) {
    SDL_Window* const named = SDL_GetWindowFromEvent(&event);
    const auto found = std::ranges::find_if(m_windows, [&](const auto& window) { return window->window() == named; });
    return found == m_windows.end() ? nullptr : found->get();
}

bool RaceScreen::isRaceOver() const { return m_driver.world().race.phase == RacePhase::OVER; }

SDL_FRect RaceScreen::pauseButtonRect(float width) {
    constexpr float WIDTH = 220, HEIGHT = 60;
    return {(width - WIDTH) / 2, 16, WIDTH, HEIGHT};
}

bool RaceScreen::isTyping() const {
    const std::vector<UiScripts::OpenMenu>& open = m_ui.scripts().openMenus();
    return m_menu && !m_menu->settingsMenu().isOpen() && !open.empty() && open.back().id == TYPING_MENU;
}

void RaceScreen::placeMenu(int player) {
    m_menu_player = std::clamp(player, 0, static_cast<int>(m_views.size()) - 1);
    RaceView& view = m_views[static_cast<std::size_t>(m_menu_player)];
    m_menu = makeMenu(*m_windows[static_cast<std::size_t>(view.part.window)]);
    m_moves_camera = false;
    m_actions.player = m_menu_player + 1;
    if (isStopped()) {
        m_sound.stopEffects();
    }
}

void RaceScreen::openMenu(int player, const char* id) {
    placeMenu(player);
    m_ui.scripts().open(id);
    m_menu->listenForText();
}

// From anywhere, with their own key or button. Over the ride there is no other menu below them, so it goes on when they close.
// Returns whether the event was for that.
bool RaceScreen::openSettings(const SDL_Event& event, const RaceWindow* window) {
    if (!opensSettings(event)) {
        return false;
    }
    const bool is_button = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    const SDL_JoystickID device = is_button ? event.gbutton.which : KEYS_AND_MOUSE;
    if (m_menu && !isForOpenMenu(event, window)) {
        return true;
    }
    if (!m_menu) {
        placeMenu(is_button ? m_input.whoHas(device) : m_input.whoHasKeys());
    }
    if (m_menu->settingsMenu().isOpen()) {
        return false;  // they close by themselves, or wait for a key or button
    }
    m_menu->openSettings(device);
    m_input.ignorePress(event);
    return true;
}

// --- The debug panel ---

void RaceScreen::openDebug(int player, bool has_keys) {
    const int owner = std::clamp(player, 0, static_cast<int>(m_views.size()) - 1);
    RaceWindow& window = *m_windows[static_cast<std::size_t>(m_views[static_cast<std::size_t>(owner)].part.window)];
    m_debug = std::make_unique<DebugPanel>(window, m_driver, m_settings, m_settings_path, m_next_choices, m_choices, owner);
    m_debug->giveKeys(has_keys);
    if (std::ranges::any_of(m_input.devices(), &PlayerDevices::mouse) || m_input.whoLooksWithMouse() >= 0) {
        m_input.releaseAll();  // it would steer on as it was
    }
    if (has_keys) {
        debugKeysChanged();
    }
    SDL_ShowCursor();
}

void RaceScreen::closeDebug() {
    if (!m_debug) {
        return;
    }
    const bool had_keys = m_debug->hasKeys();
    m_debug->giveKeys(false);
    if (had_keys) {
        debugKeysChanged();
    }
    m_debug.reset();
}

void RaceScreen::debugKeysChanged() {
    if (m_debug->hasKeys()) {
        m_input.releaseAll();
        if (m_driver.canStop()) {
            m_sound.stopEffects();
        }
    } else if (m_driver.canStop()) {
        m_sound.fadeInMusic();
    }
}

// With its key: over the ride, or instead of a menu that is open.
bool RaceScreen::toggleDebug(const SDL_Event& event) {
    const bool is_busy = m_menu && (m_menu->settingsMenu().isOpen() || isTyping());
    if (!opensDebug(event) || isShow() || is_busy || !(m_settings.has_debug_panel || showsDebug())) {
        return false;
    }
    if (showsDebug()) {
        closeDebug();
    } else {
        closeMenu();
        openDebug(m_input.whoHasKeys(), false);
    }
    return true;
}

RaceScreen::LightsNotice RaceScreen::lightsNotice(bool is_on) const {
    constexpr Uint64 SHOWN_NS = 2 * SDL_NS_PER_SECOND;
    return {langText(!is_on ? "race.lights.off" : darknessOf(m_around.sunlight) > 0 ? "race.lights.on" : "race.lights.on_by_day"), m_last_ns + SHOWN_NS};
}

void RaceScreen::noticeOwnLights() {
    const std::span<const RiderId> own = m_driver.ownRiders();
    for (std::size_t i = 0; i < own.size() && i < m_inputs.size(); i++) {
        const Rider* const rider = m_driver.world().riders.find(own[i]);
        if (rider != nullptr && rider->has_lights != m_had_lights[i] && m_inputs[i].buttons.has(RideButton::LIGHTS)) {
            m_own_lights_notices[i] = lightsNotice(rider->has_lights);
        }
    }
}

// Those of all bikes, as a mod would do it.
bool RaceScreen::switchLights(const SDL_Event& event) {
    const bool is_busy = m_menu && (m_menu->settingsMenu().isOpen() || isTyping());
    if (!switchesLights(event) || isShow() || is_busy || !m_settings.has_lights_key) {
        return false;
    }
    const RoadLights& road_lights = m_driver.world().road_lights;
    bool was_on = road_lights.vehicles || road_lights.street_lamps || road_lights.windows;
    for (const auto [id, rider] : m_driver.world().riders) {
        was_on |= rider.has_lights;
    }
    if (m_driver.canEdit()) {
        m_driver.edit([was_on](World& world, const WorldMap&) {
            for (auto [id, rider] : world.riders) {
                rider.has_lights = !was_on;
            }
            world.road_lights = {.vehicles = !was_on, .street_lamps = !was_on, .windows = !was_on};
        });
    }
    m_lights_notice = lightsNotice(!was_on);
    if (!m_driver.canEdit()) {
        m_lights_notice.text = langText("debug.only_host");
    }
    return true;
}

// Returns whether the event was for the panel.
bool RaceScreen::handleDebugEvent(const SDL_Event& event, const RaceWindow* window) {
    if (!showsDebug() || (isMouse(event) && window != &m_debug->place())) {
        return false;
    }
    const bool is_button = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION;
    const SDL_JoystickID gamepad = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? event.gbutton.which : event.gaxis.which;
    if (is_button && m_input.whoHas(gamepad) >= 0 && m_input.whoHas(gamepad) != m_debug->player()) {
        return false;  // somebody else rides with it
    }
    const bool had_keys = m_debug->hasKeys();
    const bool is_pause = had_keys && event.type != SDL_EVENT_KEY_DOWN && m_input.whoPauses(event) == m_debug->player();
    if (!is_pause && !m_debug->handleEvent(event)) {
        return false;
    }
    m_input.ignorePress(event);
    applySettings();
    if (is_pause || m_debug->wantsClose()) {
        closeDebug();
    } else if (m_debug->hasKeys() != had_keys) {
        debugKeysChanged();
    }
    return true;
}

// As in the original the race goes on, the cameras go round the riders, and there is a list of them, until a player goes on to the
// launcher's pages for what comes after a race. It may have ended behind a menu: that closes, but the settings may be used to the end.
void RaceScreen::showEnd() {
    if (m_menu && m_menu->settingsMenu().isOpen()) {
        return;
    }
    closeMenu();
    closeDebug();
    m_ui.scripts().setRace(&m_driver.world(), m_driver.ownRiders());
    if (!m_finale.has_begun) {
        m_finale.has_begun = true;
        m_ui.scripts().raceEnded();
        if (std::optional<Replay> replay = m_driver.takeReplay(); replay && m_finale.keep) {
            m_finale.keep(std::move(*replay));
        }
    }
    m_has_ended = true;
    const Rider* const own = m_driver.ownRiders().empty() ? nullptr : m_driver.world().riders.find(m_driver.ownRiders().front());
    if (m_choices.big_game && own != nullptr && !canRide(own)) {
        m_is_done = true;  // who is out goes straight to the page that says so
        return;
    }
    m_shows_end = true;
    openMenu(0, END_MENU);
}

// --- A replay ---

void RaceScreen::updateReplay(Uint64 now_ns) {
    m_input.lookAt(now_ns);  // the camera also turns while it is paused
    m_replay->update(now_ns);
    if (m_driver.raceNumber() != m_race_number && !m_replay->isOver()) {
        begin();  // also while it is paused, to see where one is
        m_sound.stopEffects();
        m_next_step_ns = now_ns + m_step_ns;
        m_part_of_step = 0;
    }
    if (m_replay->isPaused() != m_was_paused) {
        m_was_paused = m_replay->isPaused();
        if (m_was_paused) {
            m_sound.stopEffects();
        } else {
            m_sound.fadeInMusic();
        }
    }
}

// Beside the bar's pointer the mouse turns the camera only while its middle button is held.
void RaceScreen::handleReplayEvent(const SDL_Event& event, const RaceWindow* window) {
    if (event.type == SDL_EVENT_MOUSE_MOTION && (watchesWithMouse() || (event.motion.state & SDL_BUTTON_MMASK) != 0)) {
        m_watcher_way.x += event.motion.xrel;
        m_watcher_way.y += event.motion.yrel;
    }
    if (m_replay_bar->handleEvent(event, window != nullptr ? *window : *m_windows.front(), m_last_ns)) {
        m_demo_camera++;
        chooseDemoCamera();
    }
}

// --- The demo ---

void RaceScreen::endDemoInTime() {
    constexpr float SHOWN_AFTER = 4, LONGEST = 500;  // seconds
    if ((isRaceOver() && m_driver.world().phase_seconds > SHOWN_AFTER) || raceSeconds() > LONGEST) {
        m_has_ended = m_is_done = true;
    }
}

void RaceScreen::chooseDemoCamera() {
    RaceView& view = m_views.front();
    view.normal_mode = view.camera.mode = m_replay != nullptr ? REPLAY_CAMERAS[static_cast<std::size_t>(m_demo_camera) % std::size(REPLAY_CAMERAS)]
                                                 : m_demo_camera % 2 == 0 ? CameraMode::AUTO : CameraMode::POINT;
}

// What means Start leaves it, as a click does. Any other key or button, and a right click, takes the other camera.
void RaceScreen::handleDemoEvent(const SDL_Event& event) {
    bool leaves = false;
    switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
            if (event.key.repeat || (event.key.mod & SDL_KMOD_ALT) != 0) {
                return;
            }
            leaves = event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER || event.key.key == SDLK_SPACE || event.key.key == SDLK_ESCAPE;
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: leaves = event.gbutton.button == SDL_GAMEPAD_BUTTON_START; break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: leaves = event.button.button == SDL_BUTTON_LEFT; break;
        default: return;
    }
    if (leaves) {
        m_is_done = true;
    } else {
        m_demo_camera++;
        chooseDemoCamera();
    }
}

void RaceScreen::setActions() {
    const auto wish = [this](Wish wanted) { return [this, wanted] { m_wish = wanted; }; };
    m_actions.resume = wish(Wish::GO_ON);
    m_actions.restart = wish(Wish::RESTART);
    m_actions.leave = wish(Wish::LEAVE);
    m_actions.quit = wish(Wish::QUIT);
    m_actions.open_settings = wish(Wish::SETTINGS);
    m_actions.open_debug = wish(Wish::DEBUG);
    m_actions.watch_crashes = wish(Wish::CRASHES);
    m_actions.tilt_camera = [this](int direction) { moveCamera(tiltCamera, direction); };
    m_actions.zoom_camera = [this](int direction) { moveCamera(zoomCamera, direction); };
    m_actions.reset_camera = [this] {
        moveCamera(nullptr, 0);
        RR_cameraResetZoom(m_views[static_cast<std::size_t>(m_menu_player)].camera, m_settings.bugs);
    };
    m_ui.setRaceActions(&m_actions);
}

void RaceScreen::moveCamera(void (*move)(RaceCamera& camera, int direction), int direction) {
    m_moves_camera = true;
    if (move != nullptr) {
        move(m_views[static_cast<std::size_t>(m_menu_player)].camera, direction);
    }
}

// Its own rows are for a script that fails: whatever that is, the player can go on and leave.
std::unique_ptr<RaceMenu> RaceScreen::makeMenu(RaceWindow& window) {
    m_actions.can_stop = m_driver.canStop();
    m_actions.can_restart = m_driver.canRestart();
    m_actions.is_big_game = m_choices.big_game.has_value();
    m_actions.has_debug_panel = m_settings.has_debug_panel;
    const MenuRow go_on = {RowKind::ACTION, langText("race.pause.go_on"), "", "", [this](int) { m_actions.resume(); }};
    const MenuRow leave = {RowKind::ACTION, langText("race.pause.leave"), "", "", [this](int) { m_actions.leave(); }};
    auto menu = std::make_unique<RaceMenu>(window, m_ui, m_settings, m_settings_path, m_next_choices,
                                      std::map<std::string, std::vector<MenuRow>>{{"base:pause", {go_on, leave}}, {END_MENU, {go_on}}});
    menu->settingsMenu().setMusicPlayer(m_sound.player());
    return menu;
}

// For whoever can't ride for a moment. Online the race wouldn't wait for him, so a menu would only be in the way.
void RaceScreen::openMenuIfItStops(int player) {
    if (m_driver.canStop() && !m_menu && !isRaceOver() && m_replay == nullptr) {
        openMenu(player);
    }
}

void RaceScreen::closeMenu(bool brings_music_back) {
    if (m_menu) {
        if (brings_music_back && isStopped()) {
            m_sound.fadeInMusic();
        }
        m_menu->settingsMenu().close();
        m_menu.reset();
        m_moves_camera = false;
        m_ui.scripts().closeMenus();
    }
}

void RaceScreen::handleMenuEvent(RaceMenu& menu, const SDL_Event& event) {
    const bool rides_on = isTyping();
    menu.handleEvent(event);
    if (!rides_on || !menu.isOpen()) {
        m_input.ignorePress(event);
    }
    applySettings();
    Wish wish = std::exchange(m_wish, Wish::NONE);
    if (menu.settingsMenu().wantsQuit()) {
        wish = Wish::QUIT;
    } else if (wish == Wish::NONE && !menu.isOpen()) {
        wish = Wish::GO_ON;  // the script has closed it
    }
    switch (wish) {
        case Wish::NONE: break;
        case Wish::GO_ON: m_shows_end ? void(m_is_done = true) : closeMenu(); break;
        case Wish::RESTART:
            closeMenu();
            m_driver.restart();
            if (m_driver.raceNumber() != m_race_number) {
                begin();
            }  // else the host needs a moment
            break;
        case Wish::CRASHES: m_is_done = m_wants_crashes = m_shows_end; break;
        case Wish::LEAVE: m_is_done = true; break;
        case Wish::QUIT: m_wants_quit = true; break;
        case Wish::SETTINGS: menu.openSettings(); break;
        case Wish::DEBUG:
            closeMenu(false);
            openDebug(m_menu_player, true);
            break;
    }
}

// What the settings menu may have changed.
void RaceScreen::applySettings() {
    const RenderSettings wanted = renderSettings(m_settings);
    if (!(wanted == m_drawing.renderer->settings())) {
        m_drawing.renderer->setSettings(wanted);
    }
    updateSky(m_drawing, m_settings);
    m_around.background.panorama = m_drawing.sky;
    if (m_settings.vsync != m_vsync) {
        m_vsync = m_settings.vsync;
        for (const auto& window : m_windows) {
            window->setVsync(m_vsync);
        }
    }
    m_driver.setBugs(m_settings.bugs);
    applyControls();
}

// Changed keys and devices count at once. Whoever was added or removed counts for the next race only, so everybody here is
// looked for where he is now.
void RaceScreen::applyControls() {
    std::array<bool, MAX_SCREEN_PLAYERS> is_removed = {};
    for (std::size_t i = 0; i < m_choices.persons.size(); i++) {
        const auto person = std::ranges::find(m_next_choices.persons, m_choices.persons[i]);
        is_removed[i] = person == m_next_choices.persons.end();
        if (!is_removed[i]) {
            const auto now = static_cast<std::size_t>(person - m_next_choices.persons.begin());
            m_controls.players[i] = m_settings.controls.players[now];
            m_choices.players[i].device = m_next_choices.players[now].device;
        }
    }
    // A removed player rides on with what he had, but without keys that somebody has taken since.
    for (std::size_t i = 0; i < is_removed.size(); i++) {
        for (std::size_t other = 0; is_removed[i] && other < is_removed.size(); other++) {
            for (const SDL_Scancode key : m_controls.players[other].keys) {
                if (!is_removed[other]) {
                    std::ranges::replace(m_controls.players[i].keys, key, SDL_SCANCODE_UNKNOWN);
                }
            }
        }
    }
    m_input.setDevices(assignDevices(m_choices, m_controls, connectedGamepads()));
}

void RaceScreen::handleEvent(const SDL_Event& event) {
    // Beside the debug panel the mouse doesn't ride. Nor does the click that closes a menu hit anybody; but what was pressed before
    // may be let go there.
    const bool is_for_pointer = m_input.whoLooksWithMouse() >= 0 && !hasMouseInRide() && event.type != SDL_EVENT_MOUSE_BUTTON_UP;
    if (!isMouse(event) || (!showsDebug() && !is_for_pointer)) {
        m_input.handleEvent(event, isTyping());
    }
    if (handleSystemEvent(event)) {
        return;
    }
    RaceWindow* const window = windowOf(event);
    if (openSettings(event, window) || switchLights(event) || toggleDebug(event) || handleDebugEvent(event, window)) {
        return;
    }
    if (m_menu) {
        handleOpenMenuEvent(event, window);
    } else if (m_choices.demo) {
        handleDemoEvent(event);
    } else if (m_replay != nullptr) {
        handleReplayEvent(event, window);
    } else {
        handleRideEvent(event, window);
    }
}

// Windows and gamepads that come and go, whatever is on the screen. Returns whether the event was one of these.
bool RaceScreen::handleSystemEvent(const SDL_Event& event) {
    switch (event.type) {
        case SDL_EVENT_QUIT: m_wants_quit = true; return true;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            // That is the whole program, if there is no other window.
            (m_is_in_program_window ? m_wants_quit : m_is_done) = true;
            return true;
        case SDL_EVENT_GAMEPAD_ADDED:
            SDL_OpenGamepad(event.gdevice.which);
            m_input.setDevices(assignDevices(m_choices, m_controls, connectedGamepads()));
            return true;
        case SDL_EVENT_GAMEPAD_REMOVED: closeGamepad(event.gdevice.which); return true;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            // Nobody tells us any more when keys are let go.
            m_input.releaseAll();
            m_lost_focus = true;
            return true;
        case SDL_EVENT_KEY_DOWN:
            if (event.key.key != SDLK_F11) {
                return false;
            }
            if (RaceWindow* const window = windowOf(event); window != nullptr && !event.key.repeat) {
                SettingsMenu(*window, m_settings, m_settings_path, m_next_choices).toggleFullscreen();
            }
            return true;
        default: return false;
    }
}

// It was unplugged. Whoever rode with it needs a moment.
void RaceScreen::closeGamepad(SDL_JoystickID gamepad) {
    const int player = m_input.whoHas(gamepad);
    const bool rode_with_it = player >= 0 && m_input.deviceInUse(player) == gamepad;
    SDL_CloseGamepad(SDL_GetGamepadFromID(gamepad));
    m_input.setDevices(assignDevices(m_choices, m_controls, connectedGamepads()));
    if (rode_with_it) {
        openMenuIfItStops(player);
    }
}

// As in the original, only the player who opened the menu moves through it with his controller. But if it asks for a key or
// button, that can be another player's.
bool RaceScreen::isForOpenMenu(const SDL_Event& event, const RaceWindow* window) const {
    if (isMouse(event)) {
        return window == nullptr || window == &m_menu->place();
    }
    if (m_shows_end) {
        return true;
    }
    if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.type != SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        return true;
    }
    const int owner = m_input.whoHas(event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? event.gbutton.which : event.gaxis.which);
    return owner < 0 || owner == m_menu_player || m_menu->settingsMenu().isListening();
}

void RaceScreen::handleOpenMenuEvent(const SDL_Event& event, const RaceWindow* window) {
    if (!isForOpenMenu(event, window)) {
        return;
    }
    // The player's pause button closes it again, but not while he gives that button something else to do.
    if (!m_shows_end && !m_menu->settingsMenu().isOpen() && event.type != SDL_EVENT_KEY_DOWN && m_input.whoPauses(event) == m_menu_player) {
        const bool is_at_camera = !m_ui.scripts().openMenus().empty() && m_ui.scripts().openMenus().back().id == CAMERA_MENU;
        closeMenu(!is_at_camera || !m_settings.bugs.has(OriginalBug::NO_MUSIC_AFTER_CAMERA));
        return;
    }
    handleMenuEvent(*m_menu, event);
}

// Without a menu. The controls themselves are RaceInput's.
void RaceScreen::handleRideEvent(const SDL_Event& event, RaceWindow* window) {
    if (const int player = m_input.whoPauses(event); player >= 0) {
        openMenu(player);
        return;
    }
    if (const int player = m_driver.hasOthers() ? m_input.whoTalks(event) : -1; player >= 0) {
        openMenu(player, TYPING_MENU);
        return;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && window != nullptr) {
        clickRide(event.button, *window);
    }
}

// The pause button, or a right click anywhere if nobody rides with the mouse.
bool RaceScreen::showsPauseButton() const { return m_click_ns != 0 && m_last_ns <= m_click_ns + CURSOR_NS; }

// The first click shows the cursor and the pause button. Only moving the mouse doesn't, as it is easily bumped.
void RaceScreen::clickRide(const SDL_MouseButtonEvent& click, RaceWindow& window) {
    if (hasMouseInRide()) {
        const auto player = static_cast<std::size_t>(m_input.whoLooksWithMouse());
        if (click.button == SDL_BUTTON_LEFT && isWatching(player)) {
            watchNext(player, 1);
        }
        return;
    }
    const SDL_FPoint mouse = window.toLayout(click.x, click.y);
    const SDL_FRect button = pauseButtonRect(window.width());
    const bool is_button = showsPauseButton() && click.button == SDL_BUTTON_LEFT && SDL_PointInRectFloat(&mouse, &button);
    const bool rides_with_mouse = std::ranges::any_of(m_input.devices(), &PlayerDevices::mouse);
    if (is_button || (click.button == SDL_BUTTON_RIGHT && !rides_with_mouse)) {
        const auto number = std::ranges::find(m_windows, &window, &std::unique_ptr<RaceWindow>::get) - m_windows.begin();
        m_click_ns = 0;
        openMenu(m_choices.has_own_windows ? static_cast<int>(number) : 0);
        return;
    }
    if (!rides_with_mouse) {
        m_click_ns = m_last_ns;
        SDL_ShowCursor();
    }
    for (std::size_t player = 0; player < m_views.size() && click.button == SDL_BUTTON_LEFT; player++) {
        const ScreenPart& part = m_views[player].part;
        const SDL_FRect area = {part.left * window.width(), part.top * SCREEN_HEIGHT, (part.right - part.left) * window.width(), (part.bottom - part.top) * SCREEN_HEIGHT};
        if (isWatching(player) && m_windows[static_cast<std::size_t>(part.window)].get() == &window && SDL_PointInRectFloat(&mouse, &area)) {
            watchNext(player, 1);
        }
    }
}

// --- Drawing ---

void RaceScreen::drawHud(std::size_t window, float width, OverlayPainter& painter) {
    const auto isHere = [window](const RaceView& view) { return view.part.window == static_cast<int>(window); };
    UiView whole;
    whole.players = static_cast<int>(std::ranges::count_if(m_views, isHere));
    whole.seconds = m_around.seconds;
    for (const RaceView& view : m_views) {
        if (!isHere(view) || m_driver.world().riders.find(view.rider) == nullptr) {
            continue;
        }
        const ScreenPart& part = view.part;
        UiView shown = whole;
        shown.rider = view.rider;
        shown.column = part.left > 0 ? 1 : 0;
        shown.row = part.top > 0 ? 1 : 0;
        m_ui.drawHud(painter, shown, {part.left * width, part.top * SCREEN_HEIGHT, (part.right - part.left) * width, (part.bottom - part.top) * SCREEN_HEIGHT}, false);
        if (whole.players == 1) {
            whole.rider = view.rider;
        }
    }
    m_ui.drawHud(painter, whole, {0, 0, width, SCREEN_HEIGHT}, true);
    for (std::size_t player = 0; player < m_views.size(); player++) {
        const RaceView& view = m_views[player];
        const Rider* const rider = m_driver.world().riders.find(view.rider);
        if (isHere(view) && isWatching(player) && rider != nullptr && !isRaceOver()) {
            constexpr float ABOVE_END = 90, LINE = 40;
            const SDL_FRect line = {view.part.left * width, view.part.bottom * SCREEN_HEIGHT - ABOVE_END, (view.part.right - view.part.left) * width, LINE};
            painter.textCentered(langText("race.watching", {{"name", rider->name}}), line, {30, 4.8f, 0, CREAM});
            painter.textCentered(langText("race.watching.help"), {line.x, line.y + LINE, line.w, LINE}, {19, 3.1f, 0, CREAM});
        }
        if (const LightsNotice& notice = m_own_lights_notices[player]; isHere(view) && m_last_ns < notice.end) {
            const float height = view.part.bottom - view.part.top;
            const float from_top = height < 1 ? 0.4f : 0.2f;  // in a low view the names of others are above it
            painter.textCentered(notice.text, {view.part.left * width, (view.part.top + height * from_top) * SCREEN_HEIGHT, (view.part.right - view.part.left) * width, 60},
                                 {26, 4.2f, 0, CREAM});
        }
    }
}

void RaceScreen::drawOver(RaceWindow& window, std::size_t number, OverlayPainter& painter) {
    const World& world = m_driver.world();
    const float width = window.width();
    const bool has_menu = m_menu && &m_menu->place() == &window;
    m_ui.scripts().setRace(&world, m_driver.ownRiders());
    if (m_choices.demo) {
        UiView view;
        view.width = width * VIEW_HEIGHT / SCREEN_HEIGHT;
        view.seconds = m_around.seconds;
        painter.drawList(m_ui.scripts().drawMenu(DEMO_MENU, view), {0, 0, width, SCREEN_HEIGHT});
    } else if ((!has_menu || isTyping() || m_shows_end) && (m_replay == nullptr || !m_replay->showsCrashes())) {
        drawHud(number, width, painter);
    }
    if (m_replay_bar && !m_menu) {
        m_replay_bar->draw(painter, width, m_last_ns);
    }
    if (!m_menu && !isShow()) {
        if (showsPauseButton()) {
            const SDL_FRect button = pauseButtonRect(width);
            painter.box(button, {0.03f, 0.015f, 0.015f, 0.80f});
            painter.textCentered(langText(m_driver.canStop() ? "race.pause.button" : "race.pause.no_stop"), button, {23, 4, 0, CREAM});
        }
    }
    if (showsDebug() && &m_debug->place() == &window) {
        m_debug->draw(painter, m_frame_rate);
    }
    if (has_menu) {
        m_menu->draw(painter);
    } else if (m_menu && isStopped()) {
        painter.textCentered(langText("race.pause.title"), {0, 0, width, SCREEN_HEIGHT}, {44, 7.5f, 0, CREAM});
    }
    if (const std::string notice = m_driver.notice(); !notice.empty() && !has_menu) {
        painter.textCentered(notice, {0, SCREEN_HEIGHT * 0.32f, width, 60}, {30, 4.8f, 0, CREAM});
    }
    if (m_last_ns < m_lights_notice.end) {
        painter.textCentered(m_lights_notice.text, {0, SCREEN_HEIGHT * 0.2f, width, 60}, {26, 4.2f, 0, CREAM});
    }
    if (m_settings.show_frame_rate) {
        painter.textRight(std::to_string(m_frame_rate), width - 12, 8, {19, 3.1f, 0, CREAM});
    }
}

Frame RaceScreen::frame(std::size_t number, int width, int height) {
    RaceWindow& window = *m_windows[number];
    OverlayPainter painter = window.begin(width, height);
    drawOver(window, number, painter);
    Frame frame;
    frame.window = window.id();
    frame.overlay = &window.overlay();
    for (const RaceView& view : m_views) {
        if (view.part.window == static_cast<int>(number)) {
            frame.views.push_back(view.toView(m_around));
        }
    }
    return frame;
}

DrawResult RaceScreen::draw(Uint64 now_ns) {
    m_frames++;
    if (now_ns >= m_frames_since + SDL_NS_PER_SECOND / 2) {
        m_frame_rate = static_cast<int>(std::lround(m_frames * 1e9 / static_cast<double>(now_ns - m_frames_since)));
        m_frames = 0;
        m_frames_since = now_ns;
    }
    m_letters.nextFrame();
    moveOn(now_ns);
    if (m_is_done) {
        return DrawResult::NOTHING_TO_SHOW;
    }
    std::vector<Frame> frames;
    for (std::size_t i = 0; i < m_windows.size(); i++) {
        frames.push_back(frame(i));
    }
    return m_drawing.renderer->draw(frames);
}

RaceEnd runRace(Drawing& drawing, RaceDriver& driver, GameUi& ui, Settings& settings, const std::string& settings_path, RaceChoices& choices, SDL_Window* window,
                GameSound& sound, RaceFinale* finale) {
    // Closing a window goes back to the launcher if there are several; handleEvent() decides.
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    RaceEnd end = RaceEnd::LEFT;
    {
        RaceScreen screen(drawing, driver, ui, settings, settings_path, choices, window, sound, finale);
        if (!screen.hasWindows()) {
            end = RaceEnd::NO_WINDOW;
        }
        while (end == RaceEnd::LEFT && !screen.isDone()) {
            reportAlive();
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                screen.handleEvent(event);
            }
            if (screen.wantsQuit()) {
                end = RaceEnd::QUIT;
                break;
            }
            if (isDiscordDue(settings.discord_presence)) {
                showOnDiscord(raceActivity(driver, choices));
            }
            const DrawResult result = screen.draw(SDL_GetTicksNS());
            if (result == DrawResult::LOST) {
                end = RaceEnd::LOST;
            } else if (result == DrawResult::NOTHING_TO_SHOW) {
                SDL_Delay(16);
            }
        }
        if (end == RaceEnd::LEFT && screen.hasEnded()) {
            end = screen.wantsCrashes() ? RaceEnd::CRASHES : RaceEnd::ENDED;
        }
    }
    LOG_INFO("race", "left");
    SDL_ResetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE);
    SDL_ShowCursor();
    return end;
}
