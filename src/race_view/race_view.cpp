#include "race_view.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "assets/asset_names.hpp"
#include "debug/log.hpp"
#include "figures.hpp"
#include "game/core/angles.hpp"

namespace {

constexpr float RIDING_SPEED = 5;  // metres a second; slower, a camera that he has turned stays so
constexpr float ORIGINAL_FRAMES_PER_SECOND = 30;
constexpr float PACE_SECONDS = 0.3f;  // the slant of the rain follows the speed about that fast

// How far one sees, in metres.
constexpr float SIGHT_ONE_VIEW = 900;
constexpr float SIGHT_TWO_VIEWS = SIGHT_ONE_VIEW * 0.666f;
constexpr float SIGHT_FOUR_VIEWS = SIGHT_ONE_VIEW * 0.5f;
constexpr float SIGHT_SHADOWS = 20;

Vec3d preciseOf(const Vec3f& v) { return {v.x, v.y, v.z}; }

Rgba lightOf(const std::array<std::uint8_t, 3>& color) {
    return {static_cast<float>(color[0]) / 255, static_cast<float>(color[1]) / 255, static_cast<float>(color[2]) / 255, 1};
}
constexpr Rgba DARK = {0, 0, 0, 1};

// RR_instUpdateLod: which model the original shows, 0 is the best. `distance_sq` is from the eye, squared.
int detailLevel(float distance_sq, bool is_rider, bool is_finished, int view_count, float detail_distance) {
    constexpr float BIKE_NEAR = 225, BIKE_FAR = 1600, RIDER_NEAR = 189, RIDER_FAR = 1375, AFTER_FINISH = 5;
    const float near = (is_rider ? RIDER_NEAR : BIKE_NEAR) + (is_finished ? AFTER_FINISH : 0);
    const float far = is_rider ? RIDER_FAR : BIKE_FAR;
    distance_sq /= detail_distance * detail_distance;
    const int level = distance_sq < near ? 0 : distance_sq < far ? 1 : 2;
    // The N64 has less time for each of several views. Who wants more detail has the time.
    return std::min(level + (view_count >= 2 && detail_distance <= 1 ? 1 : 0), 2);
}

struct Levels {
    int bike, rider;
};
Levels levelsOf(const RaceView& view, const Vec3f& eye, const RiderSight& state, float detail_distance) {
    const bool is_finished = state.is_finished;
    return {detailLevel(RR_vec3DistanceSq(state.rear.place, eye), false, is_finished, view.part.count, detail_distance),
            detailLevel(RR_vec3DistanceSq(state.body_place, eye), true, is_finished, view.part.count, detail_distance)};
}

// The renderer wants only the bones of the level that is shown.
std::uint32_t firstPoseOf(const Model& model, std::uint32_t first, int level) {
    for (int i = 0; i < level; i++) {
        first += static_cast<std::uint32_t>(model.levels[static_cast<std::size_t>(i)].bones.size());
    }
    return first;
}

// Whether there is something over a place that keeps the rain off, such as a bridge or a tunnel.
bool hasRoof(const Ground& ground, const Vec3f& place) {
    constexpr float HIGHEST = 40, LEAST = 1;  // metres above it
    GroundPoint above;
    above.x = place.x * GROUND_UNITS_PER_METRE;
    above.y = place.y * GROUND_UNITS_PER_METRE;
    above.z = (place.z + HIGHEST) * GROUND_UNITS_PER_METRE;
    RR_objInit(above);
    return RR_objUpdateGround(ground, above) && above.z > (place.z + LEAST) * GROUND_UNITS_PER_METRE;
}

// Which way the camera looks, level and with length 1.
Vec3f aheadOf(const CameraPlace& camera) {
    Vec2f ahead = RR_vec3ToVec2(RR_vec3Sub(camera.target, camera.eye));
    RR_vec2Normalize(ahead);
    return {ahead.x, ahead.y, 0};
}

}  // namespace

SpriteNumber pickupSprite(PickupKind kind) {
    switch (kind) {
        case PickupKind::DOUBLE_DAMAGE: return SPRITE_PICKUP_DOUBLE_DAMAGE;
        case PickupKind::QUAD_DAMAGE: return SPRITE_PICKUP_QUAD_DAMAGE;
        case PickupKind::REPAIR: return SPRITE_PICKUP_REPAIR;
        case PickupKind::SPIKED_CLUB: return SPRITE_PICKUP_SPIKED_CLUB;
        case PickupKind::LEAD_PIPE: return SPRITE_PICKUP_LEAD_PIPE;
        case PickupKind::BASEBALL_BAT: return SPRITE_PICKUP_BASEBALL_BAT;
        case PickupKind::BATON: return SPRITE_PICKUP_BATON;
        case PickupKind::HAMMER: return SPRITE_PICKUP_HAMMER;
        case PickupKind::POOL_CUE: return SPRITE_PICKUP_POOL_CUE;
        case PickupKind::PIPE_WRENCH: return SPRITE_PICKUP_PIPE_WRENCH;
        case PickupKind::BANANA: return SPRITE_PICKUP_BANANA;
        case PickupKind::CATTLE_PROD: return SPRITE_PICKUP_CATTLE_PROD;
        case PickupKind::TAZER: return SPRITE_PICKUP_TAZER;
        case PickupKind::MACE_SPRAY: return SPRITE_PICKUP_MACE_SPRAY;
        case PickupKind::NUNCHAKU: return SPRITE_PICKUP_NUNCHAKU;
        case PickupKind::CHAIN: return SPRITE_PICKUP_CHAIN;
    }
    return SPRITE_PICKUP_REPAIR;
}

std::vector<ScreenPart> splitScreen(int players, int window) {
    if (players <= 1) {
        return {{0, 1, 0, 0, 1, 1, window}};
    }
    if (players == 2) {
        return {{0, 2, 0, 0, 1, 0.5f, window}, {1, 2, 0, 0.5f, 1, 1, window}};
    }
    std::vector<ScreenPart> parts;
    for (int i = 0; i < 4; i++) {
        const float left = i % 2 == 0 ? 0 : 0.5f;
        const float top = i < 2 ? 0 : 0.5f;
        parts.push_back({i, 4, left, top, left + 0.5f, top + 0.5f, window});
    }
    return parts;
}

// --- One view ---

RaceView::RaceView(RiderId whose, const ScreenPart& screen_part) : rider(whose), part(screen_part) {
    camera.distance_normal = part.count >= 2 ? DISTANCE_SPLIT_SCREEN : DISTANCE_ONE_VIEW;
    camera.distance = camera.distance_normal;
    m_progress.random.seed = whose.index + 1;
}

void RaceView::watch(RiderId who) {
    if (who != rider) {
        rider = who;
        const Random random = m_progress.random;
        m_progress = {};
        m_progress.random = random;
    }
}

// In the original, whatever happens to the rider sets the mode.
void RaceView::chooseMode(const ShownRider& shown) {
    const RiderSight& now = shown.now;
    if (now.rider.is_tumbling && !shown.before.rider.is_tumbling) {
        const float chance = RR_rand01(m_progress.random) * 3.5f;
        camera.mode = chance < 1 ? CameraMode::RIDER_TO_BIKE : chance < 2 ? CameraMode::ORBIT_SLOW : CameraMode::BIKE_TO_RIDER;
    }
    if (now.is_finished && !m_progress.was_finished) {
        camera.mode = CameraMode::POINT;
    }
    if (is_race_over && !m_progress.was_over) {
        camera.mode = CameraMode::ORBIT;
    }
    if (now.has_left && !m_progress.had_left) {
        camera.mode = CameraMode::ORBIT_FAST;
    }
    m_progress.was_finished = now.is_finished;
    m_progress.was_over = is_race_over;
    m_progress.had_left = now.has_left;
}

CameraSight RaceView::look(const RaceShow& show, const ShownRider& shown) const {
    const RiderSight* watched = &shown.now;
    if (camera.mode == CameraMode::ORBIT_FAST) {
        // Somebody who is still in the race.
        const auto found = std::ranges::find_if(show.riders, [](const ShownRider& other) { return !other.now.is_out && (other.now.is_racing || other.now.is_finished); });
        watched = found != show.riders.end() ? &found->now : watched;
    }
    CameraSight sight = {shown.now, *watched, {}, 1e6f, {}, 0, 1};
    float weight = 0;
    for (const ShownRider& other : show.riders) {
        const Vec3f& place = other.now.bike_middle;
        if (other.id != shown.id) {
            const float gap = RR_vec3Distance(place, shown.now.bike_middle);
            if (gap < sight.nearest_gap) {
                sight.nearest_gap = gap;
                sight.nearest = other.now.body_place;
            }
        }
        if (!other.now.is_out) {
            const float counts = other.now.is_racing && !other.now.is_finished ? 2.0f : 1.0f;
            sight.middle_of_riders = RR_vec3Add(sight.middle_of_riders, RR_vec3Scale(place, counts));
            weight += counts;
        }
    }
    if (weight > 0) {
        sight.middle_of_riders = RR_vec3Scale(sight.middle_of_riders, 1 / weight);
    }
    return sight;
}

void RaceView::step(const RaceShow& show, float race_seconds, const Ground& ground, const OriginalBugs& bugs, float step_seconds) {
    const ShownRider* const shown = findRider(show.riders, rider);
    if (shown == nullptr) {
        return;  // gone: the picture stays where it was
    }
    m_progress_before = m_progress;
    m_camera_before = camera;
    const CameraMode mode_before = camera.mode;
    bool cuts = shown->jumped || !m_progress.has_begun;
    if (!m_progress.has_begun && shown->now.speed < 1) {
        putCameraAtStart(camera, shown->now);
        camera.mode = normal_mode;
    } else if (cuts) {
        putCameraBehind(camera, shown->now, shown->now.bike_euler.z);
        camera.mode = normal_mode;
        m_free_look.reset();
    }
    m_progress.has_begun = true;
    m_is_riding = shown->now.speed > RIDING_SPEED;
    chooseMode(*shown);
    cuts = cuts || camera.mode != mode_before;

    CameraSight sight = look(show, *shown);
    sight.seconds = race_seconds;
    sight.frames = step_seconds * ORIGINAL_FRAMES_PER_SECOND;
    RR_cameraUpdateDirs(camera, sight);
    m_before = m_progress.now;
    m_catch_up.nextStep();
    m_has_cut = false;
    m_progress.now = RR_cameraUpdate(camera, sight, ground, bugs);
    // Somebody else to look at, for example.
    const float farthest_step = FASTEST_SHOWN * step_seconds;
    if (cuts || RR_vec3Distance(m_progress.now.eye, m_before.eye) > farthest_step || RR_vec3Distance(m_progress.now.target, m_before.target) > farthest_step) {
        m_before = m_progress.now;
        m_catch_up = {};
        m_has_cut = true;
    }
    if (!m_has_cut) {
        const float pace = std::max(RR_vec3Dot(RR_vec3Sub(m_progress.now.eye, m_before.eye), aheadOf(m_progress.now)) / step_seconds, 0.0f);
        m_progress.pace += (pace - m_progress.pace) * step_seconds / (step_seconds + PACE_SECONDS);
    }
    m_is_sheltered = hasRoof(ground, m_progress.now.eye);
}

void RaceView::redo(const RaceShow& show, float race_seconds, const Ground& ground, const OriginalBugs& bugs, float step_seconds, float part_of_step) {
    const CameraPlace last = place(part_of_step);
    const bool had_cut = m_has_cut;
    m_progress = m_progress_before;
    camera = m_camera_before;
    step(show, race_seconds, ground, bugs, step_seconds);
    if (!m_has_cut && !had_cut) {
        const CameraPlace path = pathPlace(part_of_step);
        m_gap = {RR_vec3Sub(last.eye, path.eye), RR_vec3Sub(last.target, path.target), RR_vec3Sub(last.up, path.up), RR_vec3Sub(last.middle, path.middle)};
        m_catch_up.begin = part_of_step;
    }
}

CameraPlace RaceView::pathPlace(float part_of_step) const {
    const CameraPlace& now = m_progress.now;
    return {RR_vec3Lerp(m_before.eye, now.eye, part_of_step), RR_vec3Lerp(m_before.target, now.target, part_of_step), RR_vec3Lerp(m_before.up, now.up, part_of_step),
            RR_vec3Lerp(m_before.middle, now.middle, part_of_step)};
}

// Only straight ahead: in a turn the camera also swings to the side, and all the rain would lean over with it.
Vec3f RaceView::rideSpeed(float part_of_step) const { return RR_vec3Scale(aheadOf(place(part_of_step)), m_progress.pace); }

CameraPlace RaceView::shownPlace(float part_of_step) const { return own_place ? *own_place : m_free_look.placeFor(place(part_of_step)); }

CameraPlace RaceView::place(float part_of_step) const {
    CameraPlace shown = pathPlace(part_of_step);
    if (const float left = m_catch_up.left(part_of_step); left > 0) {
        shown.eye = RR_vec3Add(shown.eye, RR_vec3Scale(m_gap.eye, left));
        shown.target = RR_vec3Add(shown.target, RR_vec3Scale(m_gap.target, left));
        shown.up = RR_vec3Add(shown.up, RR_vec3Scale(m_gap.up, left));
        shown.middle = RR_vec3Add(shown.middle, RR_vec3Scale(m_gap.middle, left));
    }
    return shown;
}

void RaceView::lookAround(const StickPush& push, const Ground& ground, float seconds, float part_of_step) {
    m_free_look.turn(push, place(part_of_step), ground, seconds, m_is_riding);
}

View RaceView::toView(const Scene& world) const {
    View view;
    view.scene = &world;
    view.only_here = &m_scene;
    view.camera.eye = preciseOf(m_shown.eye);
    lookAt(view.camera, preciseOf(m_shown.target));
    view.camera.up = m_shown.up;
    view.camera.far_limit = part.count == 1 ? SIGHT_ONE_VIEW : part.count == 2 ? SIGHT_TWO_VIEWS : SIGHT_FOUR_VIEWS;
    view.sky = m_sky;
    view.left = part.left;
    view.top = part.top;
    view.right = part.right;
    view.bottom = part.bottom;
    view.speed = m_speed;
    view.is_sheltered = m_is_sheltered;
    return view;
}

// --- The race ---

RaceShow::RaceShow(const Assets& assets, const UploadedAssets& uploaded, const ExtraModels* mod_models, const EffectKinds* effects)
    : m_assets(assets), m_uploaded(uploaded), m_mod_models(mod_models),
      m_animations(assets.animations, mod_models != nullptr ? std::span<const GestureAnimations>(mod_models->gestures) : std::span<const GestureAnimations>()),
      m_effect_kinds(effects), m_effects(effects), m_own_effects(effects), m_model_emitters(effects) {
    const Model* const person = assets.models.find(baseId(MODEL_PEDESTRIAN));
    for (const ModelNumber number : {MODEL_RIDER_SPORT_MAN, MODEL_RIDER_SPORT_WOMAN, MODEL_RIDER_CRUISER_MAN, MODEL_RIDER_CRUISER_WOMAN}) {
        const TextId id = baseId(number);
        if (const Model* const rider = assets.models.find(id); rider != nullptr && person != nullptr) {
            const auto jointsOf = [&](FigureKind kind) { return assets.joints[static_cast<std::size_t>(kind)]; };
            m_standing_bodies.emplace(id, StandingBody(*rider, jointsOf(*figureOfModel(id)), *person, jointsOf(FigureKind::FOOT)));
        }
    }
}

void RaceShow::step(const World& world, std::span<const RiderCorrection> corrections) {
    m_riders_before = riders;
    updateShownRiders(riders, world, corrections);
    m_vehicles_before = vehicles;
    updateShownVehicles(vehicles, world, corrections);
    stepStanding(world);
    m_people_before = people;
    updateShownPeople(people, world);
    m_objects_before = objects;
    updateShownObjects(objects, world, corrections);
    stepMarks(world.cues);
    noteWorld(world);
}

void RaceShow::redo(const World& world, float part_of_step, std::span<const RiderCorrection> corrections) {
    m_marks.takeBack();
    redoShownRiders(riders, m_riders_before, world, part_of_step, corrections);
    redoShownVehicles(vehicles, m_vehicles_before, world, part_of_step, corrections);
    m_standing.takeBack();
    stepStanding(world);
    redoShownPeople(people, m_people_before, world, part_of_step);
    redoShownObjects(objects, m_objects_before, world, part_of_step, corrections);
    stepMarks(world.cues);
    noteWorld(world);
}

void RaceShow::stepStanding(const World& world) {
    if (shows_all_vehicles) {
        m_standing.step(world, m_assets.world, m_vehicles_before);
    } else {
        m_standing.clear();
    }
}

void RaceShow::noteWorld(const World& world) {
    m_pickups = world.race.pickups;
    m_road_lights = world.road_lights;
    m_signals_on = world.signals.on;
    findIgnoring(world.content);
    m_surfaces = world.content.ride_tuning.surfaces;
    m_step_seconds = world.rules.stepSeconds();
    if (m_attachments.kinds.size() != world.content.attachments.kinds.size()) {
        m_attachments = world.content.attachments;  // stays the same from here on
    }
    if (m_gestures.size() != world.content.gestures.kinds.size()) {
        m_gestures = world.content.gestures.kinds;
    }
    if (m_added_vehicles.size() != world.content.added_vehicles.size()) {
        m_added_vehicles.clear();
        std::ranges::transform(world.content.added_vehicles, std::back_inserter(m_added_vehicles), [](const auto& kind) { return kind.value; });
    }
    if (m_lamps.size() != world.content.object_lights.size()) {
        m_lamps = world.content.object_lights;  // so does this
        m_lights_on.clear();
    }
    m_players.clear();
    for (const auto [id, rider] : world.riders) {
        if (rider.control == RiderControl::PLAYER) {
            m_players.push_back(id);
        }
    }
}

void RaceShow::tell(std::span<const RideEvent> events, std::span<const RaceView> views, const OriginalBugs& bugs) {
    std::vector<Vec3f> eyes;
    for (const RaceView& view : views) {
        eyes.push_back(view.m_shown.eye);
    }
    const auto is_player = [this](RiderId id) { return std::ranges::find(m_players, id) != m_players.end(); };
    m_particles.tell(events, is_player, eyes, bugs, m_step_seconds);
    constexpr float SMOKES = 0.9f;
    for (const ShownVehicle& vehicle : vehicles) {
        for (std::size_t i = 0; vehicle.has_tracks && i < CAR_WHEELS; i++) {
            if (vehicle.wheels[i].leaves_mark && (i < 2 ? vehicle.slide.rear : vehicle.slide.front) >= SMOKES) {
                m_particles.addSliding(vehicle.wheels[i].place, vehicle.velocity, eyes, bugs, m_step_seconds);
            }
        }
    }
}

RaceShow::Models RaceShow::find(const TextId& id) const {
    if (id.mod() != "base" && m_mod_models != nullptr) {
        const auto model = m_mod_models->models.find(id);
        const auto uploaded = m_mod_models->uploaded.find(id);
        if (model != m_mod_models->models.end() && uploaded != m_mod_models->uploaded.end()) {
            return {&model->second, uploaded->second};
        }
    }
    return {m_assets.models.find(id), m_uploaded.model(id)};  // those of a mod's world.json are there too
}

RaceShow::Models RaceShow::findBody(const TextId& rider_model, const TextId& usual) const {
    if (!rider_model.empty() && m_mod_models != nullptr) {
        if (const auto body = m_mod_models->rider_bodies.find({rider_model, usual}); body != m_mod_models->rider_bodies.end()) {
            return {&body->second.model, body->second.uploaded};
        }
    }
    return find(usual);
}

void RaceShow::findIgnoring(const Content& content) {
    if (m_ignore_light) {
        return;  // stays the same for the whole race
    }
    m_ignore_light.emplace();
    for (const std::set<TextId>* const ids : {&content.ignore_light, &m_assets.ignore_light}) {
        for (const TextId& id : *ids) {
            const Models models = find(id).model != nullptr ? find(id) : find(bikeModel(id));
            if (models.model != nullptr) {
                m_ignore_light->push_back(models.uploaded);
            } else {
                LOG_WARNING("race", "'{}' should ignore the light, but there is no such bike or model", id.text());
            }
        }
    }
}

void RaceShow::ignoreLight(std::span<Instance> instances, const Content& content) {
    findIgnoring(content);
    markIgnoring(instances);
}

void RaceShow::markIgnoring(std::span<Instance> instances) const {
    if (!m_ignore_light || m_ignore_light->empty()) {
        return;
    }
    for (Instance& instance : instances) {
        instance.ignores_light = std::ranges::find(*m_ignore_light, instance.model) != m_ignore_light->end();
    }
}

void RaceShow::pose(Figure& figure, const RiderSight& state, float seconds, const RaceLook& look, int view_count) {
    if (look.bugs.has(OriginalBug::FAST_WHEELS_IN_SPLIT_SCREEN) && view_count >= 2) {
        seconds *= static_cast<float>(1 + view_count);  // ORIGINAL BUG, kept: once for the race and once for each view
    }
    turnWheels(state.bike, seconds, look.bugs, figure.wheels);

    // ORIGINAL BUG, kept: only the levels of detail that somebody sees are posed, the others keep what they had.
    const bool keeps_old = look.bugs.has(OriginalBug::OLD_POSE_AFTER_FINISH) && !figure.is_new;
    float lean = figure.lean;
    float rest_time = figure.rest_time;
    for (int level = 0; level < LEVELS; level++) {
        if (keeps_old && !figure.is_seen[level]) {
            continue;
        }
        RiderPose& pose = figure.poses[level];
        pose.lean = figure.lean;
        pose.rest_time = figure.rest_time;
        poseRider(m_animations, state.rider, seconds, look.bugs, pose);
        lean = pose.lean;
        rest_time = pose.rest_time;
    }
    figure.lean = lean;
    figure.rest_time = rest_time;
    figure.is_new = false;
}

void RaceShow::addRider(RaceView& view, const ShownRider& rider, const RiderSight& state, const Figure& figure, const RaceLook& look) {
    if (state.is_seated) {
        return;
    }
    Scene& scene = view.m_scene;
    const Vec3f& eye = view.m_shown.eye;
    const Levels levels = levelsOf(view, eye, state, look.detail_distance);

    const auto add = [&](const Models& models, const Vec3f& place, const Quat& rotation, const Rgba& light) -> Instance& {
        Instance& instance = scene.instances.emplace_back();
        instance.model = models.uploaded;
        instance.position = preciseOf(place);
        instance.rotation = rotation;
        instance.light = light;
        instance.has_near_fog = true;
        instance.has_one_shade = true;
        return instance;
    };
    const auto setPose = [](Instance& instance, const Model& model, std::uint32_t first_pose, int level) {
        instance.level = std::min(level, static_cast<int>(model.levels.size()) - 1);
        instance.first_pose = firstPoseOf(model, first_pose, instance.level);
    };

    const TextId bike_model = bikeModel(rider.bike);
    if (const Models bike = find(bike_model); bike.model != nullptr && !state.is_seated) {
        const std::uint32_t first_pose = addWheelPoses(scene, *bike.model, figure.wheels, look.bugs);
        moveParts(std::span(scene.poses).subspan(first_pose), *bike.model, look.parts);
        Instance& instance = add(bike, state.bike_place, state.bike_rotation, lightOf(state.bike_color));
        setPose(instance, *bike.model, first_pose, rider.hidden_pieces != 0 ? 0 : levels.bike);
        instance.hidden_pieces = rider.hidden_pieces;
        instance.has_near_fog = levels.bike < 2;
        instance.textures_stand_still = look.bugs.has(OriginalBug::POLICE_LIGHTS_FROZEN);
        instance.has_dark_blinkers = (rider.lights.lit(ALL_LIGHTS) & lightBit(LightKind::BLINKER)) == 0;
        if (!rider.attachments.empty()) {
            addAttachments(view, rider, AttachTo::BIKE, bike_model, *bike.model, Instance(instance), first_pose, look);
        }
        addLamps(view, rider, state, bike_model, *bike.model, look);
    }
    const TextId body_id = riderModel(state.rider.seat, rider.figure);
    if (const Models body = findBody(rider.model, body_id); body.model != nullptr) {
        const std::uint32_t first_pose = addPoses(scene, *body.model, figure.poses[static_cast<std::size_t>(levels.rider)].bones);
        Instance& instance = add(body, state.rider_place, state.rider_rotation, lightOf(state.rider_color));
        setPose(instance, *body.model, first_pose, levels.rider);
        const int skin = std::clamp(rider.figure.skin, 0, static_cast<int>(m_uploaded.skins.size()) - 1);
        instance.textures = m_uploaded.skins[static_cast<std::size_t>(skin)];
        if (!rider.attachments.empty()) {
            addAttachments(view, rider, AttachTo::RIDER, body_id, *body.model, Instance(instance), first_pose, look);
        }
    }
    if (const std::optional<WeaponPose> weapon = poseWeapon(m_animations, state.rider)) {
        if (const Models models = find(baseId(weapon->model)); models.model != nullptr) {
            const std::uint32_t first_pose = addPoses(scene, *models.model, weapon->bones);
            add(models, state.rider_place, state.rider_rotation, lightOf(state.rider_color)).first_pose = first_pose;
        }
    }

    // The shadows, a little above the ground so that it doesn't hide them.
    if (look.has_flat_shadows && RR_vec3DistanceSq(state.rear.place, eye) < SIGHT_SHADOWS * SIGHT_SHADOWS) {
        constexpr float ABOVE_GROUND = 0.1f;
        const auto addShadow = [&](ModelNumber model, const Vec3f& below, float ground, const Quat& rotation) {
            add(find(baseId(model)), {below.x, below.y, ground + ABOVE_GROUND}, rotation, DARK).decal_layer = 1;
        };
        if (state.bike_has_shadow) {
            addShadow(MODEL_SHADOW_BIKE, state.rear.place, state.bike_ground, state.bike_shadow_rotation);
        }
        if (state.rider_has_shadow) {
            // ORIGINAL BUG, kept: nobody turns it.
            const bool is_turned = !look.bugs.has(OriginalBug::RIDER_SHADOW_NOT_TURNED);
            addShadow(MODEL_SHADOW_RIDER, state.body_place, state.rider_ground, is_turned ? state.rider_shadow_rotation : Quat{});
        }
    }
}

const std::optional<RaceShow::Fitted>& RaceShow::fit(const TextId& kind_id, const TextId& wearer, const Model& model) {
    const auto [found, is_new] = m_fitted.try_emplace({kind_id, wearer});
    if (!is_new) {
        return found->second;
    }
    const AttachmentKind* const kind = m_attachments.kinds.find(kind_id);
    const auto places = m_places.try_emplace(wearer);
    if (places.second) {
        places.first->second = placesOf(wearer, model, m_attachments.places);
    }
    const ModelPlace* const place = kind != nullptr ? findPlace(places.first->second, kind->place) : nullptr;
    const Models models = kind != nullptr ? find(kind->model) : Models{};
    if (place != nullptr && models.model != nullptr && models.uploaded) {
        const Vec3f& low = models.model->lowest;
        const Vec3f& high = models.model->highest;
        const Vec3f farthest = {std::max(-low.x, high.x), std::max(-low.y, high.y), std::max(-low.z, high.z)};
        found->second = Fitted{models, moved(*place, kind->position, kind->turn), kind->scale, RR_vec3Length(farthest) * kind->scale};
    }
    return found->second;
}

void RaceShow::addAttachments(RaceView& view, const ShownRider& rider, AttachTo on, const TextId& wearer, const Model& model, const Instance& instance,
                              std::uint32_t poses, const RaceLook& look) {
    // Nobody sees what isn't even as large as one row of the N64's picture. In a split screen each part has
    // fewer rows for the same angle.
    constexpr float ROWS = 240, HALF_ANGLE = 0.364f;  // the tangent of half the angle from top to bottom
    constexpr float ROWS_AT_ONE_METRE = ROWS / 2 / HALF_ANGLE;
    const Vec3f& eye = view.m_shown.eye;
    const Vec3f away = {static_cast<float>(instance.position.x) - eye.x, static_cast<float>(instance.position.y) - eye.y, static_cast<float>(instance.position.z) - eye.z};
    const float distance = RR_vec3Length(away);
    const float rows_each_metre = ROWS_AT_ONE_METRE * look.detail_distance * (view.part.bottom - view.part.top);

    Scene& scene = view.m_scene;
    const DetailLevel& best = model.levels.front();
    for (const TextId& id : rider.attachments) {
        const AttachmentKind* const kind = m_attachments.kinds.find(id);
        if (kind == nullptr || kind->on != on) {
            continue;
        }
        const std::optional<Fitted>& fitted = fit(id, wearer, model);
        if (!fitted || 2 * fitted->radius * rows_each_metre < distance) {
            continue;
        }
        const PlaceNow place = placeNow(fitted->place, best, std::span(scene.poses).subspan(poses, best.bones.size()), instance);
        Instance& thing = scene.instances.emplace_back(instance);  // the same light and fog
        thing.model = fitted->models.uploaded;
        thing.position = place.position;
        thing.rotation = place.rotation;
        thing.scale = {fitted->scale, fitted->scale, fitted->scale};
        thing.textures = {};
        const Model& own = *fitted->models.model;
        thing.level = std::min(instance.level, static_cast<int>(own.levels.size()) - 1);
        wear(thing, kind->skin);
        if (figureOfModel(kind->model)) {
            thing.first_pose = firstPoseOf(own, addFigurePoses(scene, own, kind->model, kind->animation, look.parts.seconds, false), thing.level);
        } else {
            thing.first_pose = addMovingPoses(scene, own, look.parts);
        }
        const LitThing lit = {place.position, place.rotation, own.lowest.z, thing.scale};
        if (!own.lights.empty()) {
            addLightsOf(view, lightsOn(kind->model, kind->model, own), lit, switchedOn(true, m_signals_on), false, look);
        }
        emitFrom(kind->model, own, lit, look);
    }
}

// What a mod says counts first, then the thing's own file in objects.
const RunningLights& RaceShow::lightsOn(const TextId& id, const TextId& model_id, const Model& model) {
    const auto [found, is_new] = m_lights_on.try_emplace(id);
    if (is_new) {
        const std::vector<ObjectLight>* const placed = findLights(id, m_lamps, m_assets.object_lights);
        found->second = RunningLights(placed != nullptr ? *placed : usualLights(model_id, model, m_assets.textures), model, m_assets.textures);
    }
    return found->second;
}

void RaceShow::addLightsOf(RaceView& view, const RunningLights& lights, const LitThing& thing, LightKinds on, bool brakes, const RaceLook& look) const {
    const bool shines = (on & ALL_LAMPS) != 0 && look.darkness > 0, blinks = look.has_blinkers && lights.hasBlinkers();
    if (!shines && !blinks && (on & ALL_SIGNALS) == 0) {
        return;
    }
    const std::span<const ObjectLight> now = lights.at(look.bugs.has(OriginalBug::POLICE_LIGHTS_FROZEN) ? 0 : look.seconds, &look.parts, thing.phase);
    std::vector<Light>& to = view.m_scene.lights;
    if (shines) {
        LitThing over = thing;
        over.ground = look.ground ? &*look.ground : nullptr;
        addLights(to, now, over, look.darkness, brakes, on);
    }
    addSignals(to, now, thing, look.darkness, on);
    if (blinks) {
        addBlinkers(to, now, thing, look.darkness, on);
    }
}

void RaceShow::emitFrom(const TextId& id, const Model& model, const LitThing& thing, const RaceLook& look) {
    if (model.emitters.empty()) {
        return;
    }
    const auto is_same = [&](const auto& done) { return done.first == id && done.second.x == thing.place.x && done.second.y == thing.place.y && done.second.z == thing.place.z; };
    if (std::ranges::any_of(m_emitted, is_same)) {
        return;
    }
    m_emitted.emplace_back(id, thing.place);
    m_model_emitters.emit(m_effects, id, model, thing, look.parts, m_emit_seconds, m_eyes);
}

void RaceShow::addLamps(RaceView& view, const ShownRider& rider, const RiderSight& state, const TextId& model_id, const Model& model, const RaceLook& look) {
    constexpr float SEEN = 250;  // metres. Further away only halos are
    const LitThing thing = {preciseOf(state.bike_place), state.bike_rotation, model.lowest.z};
    emitFrom(model_id, model, thing, look);
    const float distance_sq = RR_vec3DistanceSq(state.bike_place, view.m_shown.eye);
    if (distance_sq > HALOS_END * HALOS_END) {
        return;
    }
    const RunningLights& lights = lightsOn(m_lamps.contains(rider.kind) ? rider.kind : rider.bike, model_id, model);
    std::vector<Light>& all = view.m_scene.lights;
    const auto before = static_cast<std::ptrdiff_t>(all.size());
    addLightsOf(view, lights, thing, rider.lights.lit(switchedOn(rider.has_lights, m_signals_on)), state.rider.brake_time > 0, look);
    if (distance_sq > SEEN * SEEN) {
        all.erase(std::remove_if(all.begin() + before, all.end(), [](const Light& light) { return light.halo <= 0; }), all.end());
    }
}

// Where the model of a mod's vehicle is, whose place is on the ground in its middle.
void standOnFoot(ThingPlace& shown, const AddedVehicle& kind) {
    shown.rotation = RR_quatMul(shown.rotation, RR_quatFromAxisAngle({0, 0, 1}, -kind.front * std::numbers::pi_v<float> / 180));
    shown.place = RR_vec3Sub(shown.place, RR_quatRotate(shown.rotation, kind.foot));
}

// The turn that brings the front of such a vehicle's model to where it drives.
const Quat& RaceShow::frontAhead(int object_kind) {
    const auto [turn, is_new] = m_fronts_ahead.try_emplace(object_kind);
    if (is_new) {
        const TextId& id = m_assets.world.object_kinds[static_cast<std::size_t>(object_kind)].model;
        if (const Model* const model = m_assets.models.find(id)) {
            turn->second = RR_quatFromAxisAngle({0, 0, 1}, -frontOf(id, *model) * std::numbers::pi_v<float> / 180);
        }
    }
    return turn->second;
}

// As in the original: one model each, whose wheels don't turn and which has no shadow.
void RaceShow::addVehicles(RaceView& view, float part_of_step, const RaceLook& look) {
    for (const ShownVehicle& vehicle : vehicles) {
        const bool is_added = vehicle.added >= 0 && vehicle.added < static_cast<int>(m_added_vehicles.size());
        const AddedVehicle* const added = is_added ? &m_added_vehicles[static_cast<std::size_t>(vehicle.added)] : nullptr;
        addVehicle(view, vehicle.placeAt(part_of_step), vehicle.object_kind, added, vehicle.color, vehicle.brakes, vehicle.lights, static_cast<int>(vehicle.id.index % StandingParts::PHASES), look);
    }
    // With their lamps on, as if they drove. Whoever finds a way to one off the track sees that there is nothing to hit.
    constexpr float NEAREST = 15;
    for (const std::span<const StandingVehicle> cars : {m_standing.coming(), m_standing.left()}) {
        for (const StandingVehicle& car : cars) {
            if (RR_vec3DistanceSq(car.place.place, view.m_shown.eye) > NEAREST * NEAREST) {
                addVehicle(view, car.place, car.object_kind, nullptr, car.color, false, {}, 0, look);
            }
        }
    }
}

void RaceShow::addVehicle(RaceView& view, ThingPlace shown, int object_kind, const AddedVehicle* added, const std::array<std::uint8_t, 3>& color, bool brakes, const LightRules& rules, int phase, const RaceLook& look) {
    if (added != nullptr) {
        standOnFoot(shown, *added);
    } else {
        shown.rotation = RR_quatMul(shown.rotation, frontAhead(object_kind));
    }
    const TextId& model = added != nullptr ? added->model : m_assets.world.object_kinds[static_cast<std::size_t>(object_kind)].model;
    const Models models = find(model);
    Instance& instance = view.m_scene.instances.emplace_back();
    instance.model = models.uploaded;
    if (models.model != nullptr) {
        instance.first_pose = addMovingPoses(view.m_scene, *models.model, look.parts, phase);
    }
    instance.position = preciseOf(shown.place);
    instance.rotation = shown.rotation;
    instance.light = lightOf(color);
    instance.has_one_shade = true;
    instance.textures_stand_still = look.bugs.has(OriginalBug::POLICE_LIGHTS_FROZEN);
    instance.has_dark_blinkers = (rules.lit(ALL_LIGHTS) & lightBit(LightKind::BLINKER)) == 0;
    if (models.model != nullptr) {
        const LightKinds on = rules.lit(switchedOn(m_road_lights.vehicles, m_signals_on));
        const LitThing thing = {instance.position, shown.rotation, models.model->lowest.z, {1, 1, 1}, phase};
        addLightsOf(view, lightsOn(model, model, *models.model), thing, on, brakes, look);
        emitFrom(model, *models.model, thing, look);
    }
}

// They have no shadow in the original either.
void RaceShow::addPeople(RaceView& view, float part_of_step, const RaceLook& look) const {
    constexpr float NEAR = 30;  // further from the point looked at, not from the eye, the original has another model
    // The police's outfits are made for the riders' bodies: on that of the people front and back are swapped. The bones are the same.
    const Models usual = find(baseId(MODEL_PEDESTRIAN)), policeman = find(baseId(MODEL_RIDER_SPORT_MAN)), policewoman = find(baseId(MODEL_RIDER_SPORT_WOMAN));
    for (const ShownPerson& person : people) {
        const Models& models = isPoliceOutfit(person.skin) ? (isWomanOutfit(person.skin) ? policewoman : policeman) : usual;
        if (models.model == nullptr) {
            continue;
        }
        const ThingPlace shown = person.placeAt(part_of_step);
        std::array<BonePose, RIDER_BONE_COUNT> bones;
        RR_animPose(m_animations[person.animation], person.animAt(part_of_step), bones);
        if (person.gesture != ShownPerson::NO_GESTURE) {
            const float time = person.gesture_before + (person.gesture_now - person.gesture_before) * part_of_step;
            addGesture(m_animations.gesture(person.gesture, FigureKind::FOOT), time, person.gesture_end, bones);
        }
        if (isPoliceOutfit(person.skin)) {
            stand(baseId(isWomanOutfit(person.skin) ? MODEL_RIDER_SPORT_WOMAN : MODEL_RIDER_SPORT_MAN), bones);
        }
        const std::uint32_t first_pose = addPoses(view.m_scene, *models.model, bones);
        Instance& instance = view.m_scene.instances.emplace_back();
        instance.model = models.uploaded;
        instance.position = preciseOf(shown.place);
        instance.rotation = shown.rotation;
        instance.light = lightOf(person.color);
        instance.has_one_shade = true;
        instance.level = RR_vec3Distance(shown.place, view.m_shown.target) < NEAR * look.detail_distance ? 0 : std::min(1, static_cast<int>(models.model->levels.size()) - 1);
        instance.first_pose = firstPoseOf(*models.model, first_pose, instance.level);
        instance.textures = m_uploaded.skins[static_cast<std::size_t>(person.skin)];
    }
}

std::uint32_t RaceShow::addFigurePoses(Scene& scene, const Model& model, const TextId& model_id, const TextId& animation, double seconds, bool stays) const {
    const FigureKind figure = figureOfModel(model_id).value();
    constexpr float UNITS_PER_SECOND = 256;  // of Animation::length
    constexpr EnumArray<AnimNumber, FigureKind, FIGURE_KIND_COUNT> AT_REST = {ANIM_RIDER_SPORT_LEAN, ANIM_RIDER_CRUISER_LEAN, ANIM_PEDESTRIAN_STAND};
    std::array<BonePose, RIDER_BONE_COUNT> bones;
    RR_animPose(m_animations[AT_REST[figure]], 0, bones);
    if (const std::optional<std::uint32_t> number = animation.empty() ? std::nullopt : m_gestures.numberOf(animation)) {
        addGesture(m_animations.gesture(static_cast<int>(*number), figure), static_cast<float>(seconds), stays ? GestureEnd::STAYS : GestureEnd::REPEATS, bones);
    } else if (const Animation* const own = m_assets.animations.find(animation); own != nullptr && own->length > 0) {
        const double times = seconds * static_cast<double>(UNITS_PER_SECOND / own->length);
        const bool walks = figureOf(animation) == FigureKind::FOOT && figure != FigureKind::FOOT;
        if (walks) {
            RR_animPose(m_animations[ANIM_PEDESTRIAN_STAND], 0, bones);
        }
        RR_animPose(*own, static_cast<float>(stays ? std::min(times, 1.0) : std::fmod(times, 1.0)), bones);
        if (walks) {
            stand(model_id, bones);
        }
    }
    return addPoses(scene, model, bones);
}

void RaceShow::stand(const TextId& model_id, std::span<BonePose, RIDER_BONE_COUNT> bones) const {
    if (const auto body = m_standing_bodies.find(model_id); body != m_standing_bodies.end()) {
        body->second.change(bones);
    }
}

void RaceShow::wear(Instance& instance, int skin) const {
    if (skin >= 0 && skin < static_cast<int>(m_uploaded.skins.size())) {
        instance.textures = m_uploaded.skins[static_cast<std::size_t>(skin)];
    }
}

// As what stands beside the road, so that nothing changes when a mod takes a thing from there and moves it.
void RaceShow::addObjects(RaceView& view, float part_of_step, const RaceLook& look) {
    for (const ShownObject& object : objects) {
        const TextId& id = m_assets.world.object_kinds[static_cast<std::size_t>(object.kind)].model;
        const std::optional<FigureKind> figure = figureOfModel(id);
        const auto rider = figure && object.rider ? std::ranges::find(riders, object.rider, &ShownRider::id) : riders.end();
        const Models models = rider != riders.end() ? findBody(rider->model, id) : find(id);
        if (models.model == nullptr) {
            continue;
        }
        const ThingPlace shown = object.placeAt(part_of_step);
        const int phase = static_cast<int>(object.id.index % StandingParts::PHASES);
        const double seconds = object.animation_before + (object.animation_now - object.animation_before) * static_cast<double>(part_of_step);
        const std::string_view animation = std::string_view(object.animation.text()).substr(object.animation.empty() ? 0 : object.animation.mod().size() + 1);
        Instance& instance = view.m_scene.instances.emplace_back();
        instance.model = models.uploaded;
        std::uint32_t first_pose = 0;
        if (figure) {
            constexpr float NEAR = 30;  // metres, as for people
            first_pose = addFigurePoses(view.m_scene, *models.model, id, object.animation, seconds, object.animation_stays);
            instance.level = RR_vec3Distance(shown.place, view.m_shown.eye) < NEAR * look.detail_distance ? 0 : std::min(1, static_cast<int>(models.model->levels.size()) - 1);
            instance.first_pose = firstPoseOf(*models.model, first_pose, instance.level);
        } else {
            instance.first_pose = animation.empty() ? addMovingPoses(view.m_scene, *models.model, look.parts, phase)
                                                    : addAnimatedPoses(view.m_scene, *models.model, animation, seconds, look.parts, phase, object.animation_stays);
        }
        wear(instance, object.skin);
        // One that has only some pieces is where the middle of those is.
        instance.position = preciseOf(RR_vec3Sub(shown.place, RR_quatRotate(shown.rotation, RR_vec3Scale(object.pieces_middle, object.scale))));
        instance.rotation = shown.rotation;
        instance.scale = {object.scale, object.scale, object.scale};
        if (object.hidden_pieces != 0) {
            instance.level = 0;
            instance.hidden_pieces = object.hidden_pieces;
        }
        instance.has_one_shade = true;
        instance.has_dark_blinkers = (object.lights.lit(ALL_LIGHTS) & lightBit(LightKind::BLINKER)) == 0;
        if (object.is_in_pieces) {
            continue;  // its lamps stay with the rest
        }
        const LitThing thing = {instance.position, shown.rotation, models.model->lowest.z, instance.scale, phase};
        emitFrom(id, *models.model, thing, look);
        addLightsOf(view, lightsOn(id, id, *models.model), thing, object.lights.lit(switchedOn(m_road_lights.street_lamps, m_signals_on)), false, look);
        if (rider != riders.end() && !rider->attachments.empty()) {
            addAttachments(view, *rider, AttachTo::RIDER, id, *models.model, Instance(instance), first_pose, look);
        }
    }
}

void RaceShow::addMarks(RaceView& view, float part_of_step, const RaceLook& look) const {
    const Vec3f& target = view.m_shown.target;
    const ModelId rear = m_uploaded.model(baseId(MODEL_SKID_MARK_REAR));
    const ModelId front = m_uploaded.model(baseId(MODEL_SKID_MARK_FRONT));
    const auto addIfNear = [&](const SkidMark& mark) {
        if (RR_vec3DistanceSq(mark.place, target) < look.mark_distance * look.mark_distance) {
            Instance& instance = view.m_scene.instances.emplace_back();
            instance.model = mark.is_rear ? rear : front;
            instance.position = preciseOf(mark.place);
            instance.rotation = mark.rotation;
            instance.scale = {mark.size, mark.size, 1};
            instance.light = DARK;
            instance.has_near_fog = true;
            instance.decal_layer = 1;
        }
    };
    for (const SkidMark& mark : m_marks.all()) {
        if (m_marks.isThere(mark, part_of_step)) {
            addIfNear(mark);
        }
    }
    std::ranges::for_each(m_marks.placed(), addIfNear);
}

Sprite RaceShow::spriteAt(SpriteNumber number, const Vec3f& place, float scale) const {
    const TextId id = baseId(number);
    const Texture* const texture = m_assets.sprites.find(id);
    Sprite sprite;
    sprite.texture = m_uploaded.sprite(id);
    sprite.position = preciseOf(place);
    sprite.width = texture != nullptr ? static_cast<float>(texture->width) * scale : 0;
    sprite.height = texture != nullptr ? static_cast<float>(texture->height) * scale : 0;
    sprite.unit = SpriteUnit::SCREEN;
    return sprite;
}

void RaceShow::addSprites(RaceView& view, std::span<const Particle> from_weapons, const RaceLook& look) const {
    constexpr float SHRINK = 0.98f;
    std::vector<Sprite>& sprites = view.m_scene.sprites;
    // As in the original every view shows them all, and distance doesn't make them smaller: in split screen a crash far
    // away is seen by its dust.
    for (const std::span<const Particle> particles : {std::span(m_particles.all()), from_weapons}) {
        for (const Particle& particle : particles) {
            sprites.push_back(spriteOf(particle, m_assets, m_uploaded, m_effect_kinds));
        }
    }
    m_effects.addTo(sprites, m_assets, m_uploaded, look.daylight);
    m_own_effects.addTo(sprites, m_assets, m_uploaded, look.daylight);
    // Things to pick up glow in changing colours.
    const auto glow = [this](double times_a_second) { return static_cast<float>(std::fmod(m_seconds * times_a_second, 1.0)); };
    for (const PickupPlace& pickup : m_pickups) {
        constexpr float PICKUP_SCALE = 4;
        Sprite& sprite = sprites.emplace_back(spriteAt(pickupSprite(pickup.kind), pickup.position, PICKUP_SCALE));
        sprite.colors = PictureColors::TWO_COLORS;
        sprite.color = {1, 0, 0, 1};
        sprite.second_color = {glow(1.5), glow(0.3), glow(3), 1};
        sprite.ignores_light = true;  // seen as well at night
        sprite.shrink = SHRINK;
    }
    // In the mode TAG an arrow over whoever is it, but not in his own view.
    for (std::size_t i = 0; i < riders.size(); i++) {
        if (m_states[i].is_it && riders[i].id != view.rider) {
            constexpr float ARROW_SCALE = 2;
            const Vec3f& body = m_states[i].body_place;
            Sprite& arrow = sprites.emplace_back(spriteAt(SPRITE_ARROW_DOWN, {body.x, body.y, body.z + m_states[i].top + 1}, ARROW_SCALE));
            arrow.color.alpha = 0.75f;
            arrow.shrink = SHRINK;
        }
    }
}

void RaceShow::addFogClouds(RaceView& view, float seconds, const FogCloudLook& look) {
    constexpr float FARTHEST_BIKE = 15;     // metres: a camera that is further away sees the clouds between them
    constexpr float FOLLOW_SECONDS = 0.4f;  // the clouds turn after the camera about that fast
    const Vec3f level = aheadOf(view.m_shown);
    const Vec2f now = {level.x, level.y};
    Vec2f ahead = view.m_clouds_ahead.value_or(now);
    if (ahead.x * now.x + ahead.y * now.y < 0) {
        ahead = now;  // the camera has jumped, or looks back
    }
    const float part = seconds / (seconds + FOLLOW_SECONDS);
    ahead = {ahead.x + (now.x - ahead.x) * part, ahead.y + (now.y - ahead.y) * part};
    RR_vec2Normalize(ahead);
    view.m_clouds_ahead = ahead;
    const Vec3f to_bike = RR_vec3Sub(view.m_shown.middle, view.m_shown.eye);
    const float bike_ahead = std::clamp(to_bike.x * ahead.x + to_bike.y * ahead.y, 0.0f, FARTHEST_BIKE);
    m_fog_clouds.add(view.m_scene.sprites, m_uploaded.fog_cloud, look, view.m_shown.eye, ahead, bike_ahead, {m_assets.world, m_surfaces});
}

// The sky moves with the camera.
void RaceShow::setSky(RaceView& view, std::span<const RaceView> views, const OriginalBugs& bugs) {
    SkyPart sky;
    const RaceView* whose = &view;
    if (view.part.count >= 2 && bugs.has(OriginalBug::SHARED_SKY_IN_SPLIT_SCREEN)) {
        // ORIGINAL BUG, kept: a sky always fills the whole width of the screen. With two views it is stretched; with
        // four, the right one shows the rest of the left one's, and in the lower row view 1's covers the others.
        if (view.part.count == 2) {
            sky.width = 0.5f;
        } else {
            const int number = view.part.number < 2 ? 0 : 1;
            const auto found = std::ranges::find_if(views, [&](const RaceView& other) { return other.part.window == view.part.window && other.part.number == number; });
            whose = found != views.end() ? &*found : whose;
            sky.left = view.part.left;
            sky.right = view.part.right;
        }
    }
    Vec3f ahead = RR_vec3Sub(whose->m_shown.target, whose->m_shown.eye);
    RR_vec3Normalize(ahead);
    sky.heading = std::atan2(ahead.y, ahead.x) * 180 / PI;
    // ORIGINAL BUG, kept: it takes the length of the whole direction for that along the ground.
    sky.rise = bugs.has(OriginalBug::SLOW_SKY) ? ahead.z / std::sqrt(1 + ahead.z * ahead.z) : ahead.z;
    view.m_sky = sky;
}

std::optional<Effects::Source> RaceShow::sourceOf(const Cue& cue, float part_of_step) const {
    if (cue.object) {
        const auto object = std::ranges::find(objects, cue.object, &ShownObject::id);
        if (object == objects.end()) {
            return std::nullopt;
        }
        const ThingPlace shown = object->placeAt(part_of_step);
        return Effects::Source{shown.place, shown.rotation, object->velocity};
    }
    if (cue.vehicle) {
        const auto vehicle = std::ranges::find(vehicles, cue.vehicle, &ShownVehicle::id);
        if (vehicle == vehicles.end()) {
            return std::nullopt;
        }
        const ThingPlace shown = vehicle->placeAt(part_of_step);
        return Effects::Source{shown.place, shown.rotation, vehicle->velocity};
    }
    const auto rider = std::ranges::find(riders, cue.rider, &ShownRider::id);
    if (rider == riders.end()) {
        return std::nullopt;
    }
    const RiderSight& state = m_states[static_cast<std::size_t>(rider - riders.begin())];
    return Effects::Source{state.bike_middle, state.bike_rotation, state.velocity};
}

void RaceShow::addParticle(const NewParticle& particle, TextureId texture, float shape) {
    const auto colorOf = [](const DrawColor& color) { return Rgba{color.red, color.green, color.blue, color.alpha}; };
    EffectKind kind;
    kind.picture = particle.picture;
    kind.texture = texture;
    kind.shape = shape;
    kind.life = {particle.life, particle.life};
    kind.size = particle.size;
    kind.end_size = particle.end_size;
    kind.color = colorOf(particle.color);
    kind.end_color = colorOf(particle.end_color);
    kind.gravity = particle.gravity;
    kind.drag = particle.drag;
    kind.bounce = particle.bounce;
    kind.ignores_light = particle.ignores_light;
    m_own_effects.add(std::move(kind), particle.place, particle.velocity, -particle.turn, -particle.spin);
}

void RaceShow::draw(float part_of_step, float seconds, const RaceLook& look, std::span<RaceView> views) {
    std::erase_if(m_figures, [&](const auto& entry) {
        return std::ranges::none_of(riders, [&](const ShownRider& rider) { return rider.id.index == entry.first; });
    });
    int view_count = 1;
    for (RaceView& view : views) {
        view.m_shown = view.shownPlace(part_of_step);
        view.m_speed = RR_vec3Scale(view.rideSpeed(part_of_step), look.rain_slant);
        view.m_scene.instances.clear();
        view.m_scene.poses.clear();
        view.m_scene.sprites.clear();
        view.m_scene.triangles.clear();
        view.m_scene.lights.clear();
        view_count = std::max(view_count, view.part.count);
    }
    m_states.clear();
    for (const ShownRider& rider : riders) {
        const RiderSight& state = m_states.emplace_back(sightBetween(rider, part_of_step));
        Figure& figure = m_figures[rider.id.index];
        figure.is_seen = {};
        for (const RaceView& view : views) {
            figure.is_seen[static_cast<std::size_t>(levelsOf(view, view.m_shown.eye, state, look.detail_distance).rider)] = true;
        }
        pose(figure, state, seconds, look, view_count);
    }
    m_seconds += seconds;
    m_particles.move({m_assets.world, m_surfaces}, seconds);
    std::vector<Vec3f> eyes;
    std::ranges::transform(views, std::back_inserter(eyes), [](const RaceView& view) { return view.m_shown.eye; });
    m_standing.look(eyes);
    const auto source_of = [this, part_of_step](const Cue& cue) { return sourceOf(cue, part_of_step); };
    m_effects.move({m_assets.world, m_surfaces}, seconds, eyes, source_of);
    m_own_effects.move({m_assets.world, m_surfaces}, seconds, eyes, source_of);
    m_emit_seconds = seconds;
    m_emitted.clear();
    m_eyes = eyes;
    for (const Emitting& thing : emitting) {
        if (const Model* const model = find(thing.model).model) {
            m_model_emitters.emit(m_effects, thing.model, *model, thing.thing, look.parts, seconds, eyes);  // each is in the list once
        }
    }
    std::vector<Particle> from_weapons;
    for (std::size_t i = 0; i < riders.size(); i++) {
        const std::vector<Particle> particles = weaponParticles(m_states[i].spray, m_states[i].body_place, riders[i].id.index, m_seconds);
        from_weapons.insert(from_weapons.end(), particles.begin(), particles.end());
    }
    for (RaceView& view : views) {
        setSky(view, views, look.bugs);
        for (std::size_t i = 0; i < riders.size(); i++) {
            addRider(view, riders[i], m_states[i], m_figures[riders[i].id.index], look);
        }
        addVehicles(view, part_of_step, look);
        addPeople(view, part_of_step, look);
        addObjects(view, part_of_step, look);
        addMarks(view, part_of_step, look);
        addSprites(view, from_weapons, look);
        markIgnoring(view.m_scene.instances);
        addFogClouds(view, seconds, look.fog_clouds);
    }
}
