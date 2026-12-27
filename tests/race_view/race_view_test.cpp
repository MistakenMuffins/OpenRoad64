// The parts of the view that need no ROM: pictures between two steps, cuts, any frame rate, split screen,
// skid marks and the original's bugs.
#include "race_view/race_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../check_test.hpp"
#include "assets/asset_names.hpp"
#include "game/core/angles.hpp"

namespace {

constexpr RiderId RIDER = {0, 1};
constexpr RiderId OTHER = {1, 1};
constexpr float STEP_SECONDS = 1.0f / 25;

bool isNear(float a, float b, float tolerance = 1e-3f) { return std::fabs(a - b) <= tolerance; }

// Rides along x.
RiderSight riding(float x, float speed = 30) {
    RiderSight sight;
    sight.bike_place = {x, 0, 0.1f};
    sight.bike_middle = {x + 0.7f, 0, 0.6f};
    sight.rider_place = sight.body_place = {x + 0.6f, 0, 1};
    sight.velocity = {speed, 0, 0};
    sight.speed = sight.bike.speed = sight.rider.speed = speed;
    sight.rear.place = {x, 0, 0};
    sight.front.place = {x + 1.4f, 0, 0};
    return sight;
}

struct Stage {
    Assets assets;
    UploadedAssets uploaded;
    WorldMap map;
    SurfaceTunings surfaces;
    RaceShow show{assets, uploaded};
    OriginalBugs bugs = OriginalBugs::defaults(BugScope::LOOK_ONLY);
    float seconds = 0;

    void step(const RiderSight& now, RaceView& view, float step_seconds = STEP_SECONDS) {
        seconds += step_seconds;
        updateShownRider(show.riders, RIDER, {}, {}, now, step_seconds);
        show.stepMarks();
        view.step(show, seconds, {map, surfaces}, bugs, step_seconds);
    }
};

void testBetweenSteps() {
    Stage stage;
    RaceView view(RIDER);
    for (int i = 0; i < 120; i++) {
        stage.step(riding(static_cast<float>(i) * 0.5f), view);
    }
    const CameraPlace first = view.place(0), middle = view.place(0.5f), last = view.place(1);
    expect(isNear(last.eye.x - first.eye.x, 0.5f, 0.01f) && isNear(middle.eye.x - first.eye.x, 0.25f, 0.01f), "the camera moves evenly between two steps");
    const RiderSight between = sightBetween(stage.show.riders[0], 0.5f);
    expect(isNear(between.bike_place.x, 59.25f), "and so does the bike");
    expect(last.eye.x < 59.5f && last.target.x > 60, "it is behind him and looks ahead");

    stage.step(riding(500), view);
    expect(view.place(0).eye.x > 400 && sightBetween(stage.show.riders[0], 0).bike_place.x == 500, "whoever is put elsewhere is there at once, with his camera");
    expect(isNear(view.place(1).eye.y, 0, 0.01f) && view.place(1).eye.x < 500, "which is behind him");
}

void testFrameRate() {
    // Turns the corner at the same speed, whether there are 30, 60 or 144 steps in a second.
    float headings[3];
    int i = 0;
    for (const int rate : {30, 60, 144}) {
        Stage stage;
        RaceView view(RIDER);
        stage.step(riding(0), view, 1.0f / static_cast<float>(rate));
        RiderSight turned = riding(0);
        turned.velocity = {0, 30, 0};
        for (int frame = 0; frame < rate / 3 - rate / 3 % 2; frame++) {
            stage.step(turned, view, 1.0f / static_cast<float>(rate));
        }
        const Vec3f ahead = view.camera.look_direction;
        headings[i++] = std::atan2(ahead.y, ahead.x);
    }
    std::printf("      after 1/3 second: %.3f %.3f %.3f radians\n", headings[0], headings[1], headings[2]);
    expect(headings[0] > 0.8f && headings[0] < 1.3f && isNear(headings[0], headings[1], 0.01f) && isNear(headings[0], headings[2], 0.02f),
           "the camera follows as fast at any frame rate");
}

void testModes() {
    Stage stage;
    RaceView view(RIDER);
    updateShownRider(stage.show.riders, OTHER, {}, {}, riding(100), STEP_SECONDS);
    stage.step(riding(0), view);
    RiderSight fallen = riding(0.5f);
    fallen.rider.is_tumbling = true;
    fallen.body_place = {0, 5, 1};
    stage.step(fallen, view);
    const CameraMode mode = view.camera.mode;
    expect(mode == CameraMode::RIDER_TO_BIKE || mode == CameraMode::BIKE_TO_RIDER || mode == CameraMode::ORBIT_SLOW, "a fall has a camera of its own");
    stage.step(riding(0.6f), view);
    expect(view.camera.mode == CameraMode::FOLLOW, "back on the bike it follows again");
    RiderSight finished = riding(1);
    finished.is_finished = true;
    stage.step(finished, view);
    expect(view.camera.mode == CameraMode::POINT, "after the finish it looks at the others");
    view.is_race_over = true;
    stage.step(finished, view);
    expect(view.camera.mode == CameraMode::ORBIT, "then it goes round him");
    finished.is_out = true;
    stage.step(finished, view);
    expect(view.camera.mode == CameraMode::ORBIT, "who has just been busted still sees himself");
    finished.has_left = true;
    stage.step(finished, view);
    expect(view.camera.mode == CameraMode::ORBIT_FAST && view.place(0).eye.x > 80, "who is out watches somebody else");
}

void testButtons() {
    RaceCamera camera;
    for (int i = 0; i < 20; i++) {
        tiltCamera(camera, 1);
        zoomCamera(camera, -1);
    }
    expect(isNear(camera.pitch, 0.64f) && isNear(camera.zoom, 0.5f), "the player's buttons stop at the original's limits");
    OriginalBugs bugs = OriginalBugs::defaults(BugScope::LOOK_ONLY);
    RaceCamera with = camera, without = camera;
    RR_cameraResetZoom(with, bugs);
    bugs.set(OriginalBug::CAMERA_RESET_KEEPS_TILT, false);
    RR_cameraResetZoom(without, bugs);
    expect(with.pitch_change > 0.3f && without.pitch_change == 0 && with.zoom == 1, "a reset leaves it tilted, or not without the bug");
}

void testSplitScreen() {
    const std::vector<ScreenPart> two = splitScreen(2), three = splitScreen(3);
    expect(splitScreen(1).size() == 1 && two.size() == 2 && three.size() == 4 && splitScreen(4).size() == 4, "1, 2 or 4 views");
    expect(two[1].top == 0.5f && two[1].left == 0 && two[1].right == 1 && three[3].left == 0.5f && three[3].top == 0.5f, "one above the other, or in the corners");

    Stage stage;
    std::vector<RaceView> views;
    for (const ScreenPart& part : splitScreen(4)) {
        views.emplace_back(RiderId{static_cast<std::uint32_t>(part.number), 1}, part);
        RiderSight sight = riding(static_cast<float>(part.number) * 50);
        const float heading = static_cast<float>(part.number) * 0.5f;
        sight.velocity = {30 * std::cos(heading), 30 * std::sin(heading), 0};
        sight.bike_euler.z = heading;
        updateShownRider(stage.show.riders, views.back().rider, {}, {}, sight, STEP_SECONDS);
    }
    for (RaceView& view : views) {
        view.step(stage.show, 1, {stage.map, stage.surfaces}, stage.bugs, STEP_SECONDS);
    }
    const Scene around;
    const auto headingOf = [&](int view) { return views[static_cast<std::size_t>(view)].toView(around).sky->heading; };
    RaceLook look;
    stage.show.draw(1, 0, look, views);
    expect(headingOf(1) > headingOf(0) + 10 && headingOf(3) > headingOf(2) + 10, "everybody has their own sky by default");
    look.bugs.set(OriginalBug::SHARED_SKY_IN_SPLIT_SCREEN, true);
    stage.show.draw(1, 0, look, views);
    expect(headingOf(1) == headingOf(0) && headingOf(2) == headingOf(3) && headingOf(2) > headingOf(0) + 10, "each row shares a sky");
}

void testMarks() {
    // 20 m at any frame rate.
    std::size_t counts[3];
    bool are_even = true;
    int i = 0;
    for (const int rate : {30, 60, 144}) {
        Stage stage;
        RaceView view(RIDER);
        for (int frame = 0; frame <= rate; frame++) {
            RiderSight sight = riding(20.0f * static_cast<float>(frame) / static_cast<float>(rate), 20);
            sight.rear.leaves_mark = frame > 0;
            stage.step(sight, view, 1.0f / static_cast<float>(rate));
        }
        const std::deque<SkidMark>& marks = stage.show.marks().all();
        for (std::size_t mark = 1; mark < marks.size(); mark++) {
            are_even = are_even && isNear(marks[mark].place.x - marks[mark - 1].place.x, 0.72f);
        }
        counts[i++] = marks.size();
    }
    std::printf("      %zu %zu %zu marks\n", counts[0], counts[1], counts[2]);
    expect(counts[0] == 28 && counts[1] == 28 && counts[2] == 28 && are_even, "skid marks have the same distance at any frame rate");
}

// --- What needs models: a rider whose first bone turns with his lean, and a bike with two wheels ---

struct ModelStage : Stage {
    TextId bike = *TextId::parse("base:bike_test");

    ModelStage() {
        const auto addModel = [&](const TextId& id, int bones, bool has_wheels) {
            Model model;
            for (int level = 0; level < 3; level++) {
                DetailLevel& detail = model.levels.emplace_back();
                for (int bone = 0; bone < bones; bone++) {
                    detail.bones.push_back({bone == 0 ? Bone::NONE : 0, {static_cast<float>(bone), 0, 0}, {}, has_wheels && bone > 0});
                }
            }
            assets.models.add(id, model);
            uploaded.models.emplace(id, ModelId{static_cast<std::uint32_t>(uploaded.models.size()), 1});
        };
        addModel(baseId(MODEL_RIDER_SPORT_MAN), 2, false);
        addModel(*TextId::parse("base:model_bike_test"), 3, true);
        uploaded.skins.resize(1);
        Animation lean;
        lean.length = 1;
        lean.tracks.push_back({{{{0, 0, 0, 1}, 0}, {RR_eulerToQuat({1, 0, 0}), 1}}, {}});
        assets.animations.add(baseId(AssetKind::ANIM, ANIM_RIDER_SPORT_LEAN), lean);
    }
};

// The pose of the second bone of a rider's or a bike's model, as the scene shows it.
float bonePose(const RaceView& view, const TextId& model, const UploadedAssets& uploaded) {
    const Scene around;
    const Scene& scene = *view.toView(around).only_here;
    for (const Instance& instance : scene.instances) {
        if (instance.model == uploaded.model(model)) {
            const Quat& turn = scene.poses[instance.first_pose + 1].rotation;
            return 2 * std::atan2(model == baseId(MODEL_RIDER_SPORT_MAN) ? turn.x : turn.y, turn.w);
        }
    }
    return NAN;
}

// Rides near the camera leaning one way, far away the other way, then rolls on near the camera after the finish.
float poseAfterFinish(bool has_bug) {
    ModelStage stage;
    RaceShow show(stage.assets, stage.uploaded);
    RaceView view(RIDER);
    RaceLook look;
    look.bugs.set(OriginalBug::OLD_POSE_AFTER_FINISH, has_bug);
    const auto ride = [&](float x, float lean, bool is_finished) {
        RiderSight other = riding(x);
        other.rider.wanted_lean = lean;
        other.is_finished = is_finished;
        other.rider.finish_time = is_finished ? 1.0f : 0.0f;
        updateShownRider(show.riders, OTHER, {}, {}, other, STEP_SECONDS);
        updateShownRider(show.riders, RIDER, {}, {}, riding(0), STEP_SECONDS);
        view.step(show, 0, {stage.map, stage.surfaces}, look.bugs, STEP_SECONDS);
        show.draw(1, 0.5f, look, {&view, 1});
    };
    for (int i = 0; i < 20; i++) {
        ride(3, 0.4f, false);
    }
    for (int i = 0; i < 20; i++) {
        ride(100, -0.4f, false);
    }
    ride(100, 0, true);
    ride(3, 0, true);
    return bonePose(view, baseId(MODEL_RIDER_SPORT_MAN), stage.uploaded);
}

void testOldPose() {
    const float with = poseAfterFinish(true), without = poseAfterFinish(false);
    std::printf("      leans %.2f with the bug, %.2f without\n", with, without);
    expect(std::fabs(with) > 0.2f && isNear(with, -without, 0.01f), "after the finish he has the pose from when he was last as near, or his last one");
}

void testFastWheels() {
    float turned[2];
    for (const bool has_bug : {false, true}) {
        ModelStage stage;
        RaceShow show(stage.assets, stage.uploaded);
        RiderSight sight = riding(0);
        sight.bike.rear.turn_speed = sight.bike.front.turn_speed = 1;
        updateShownRider(show.riders, RIDER, stage.bike, {}, sight, STEP_SECONDS);
        std::vector<RaceView> views;
        for (const ScreenPart& part : splitScreen(2)) {
            views.emplace_back(RIDER, part);
        }
        RaceLook look;
        look.bugs.set(OriginalBug::FAST_WHEELS_IN_SPLIT_SCREEN, has_bug);
        show.draw(1, 0.1f, look, views);
        turned[has_bug ? 1 : 0] = bonePose(views[1], *TextId::parse("base:model_bike_test"), stage.uploaded);
    }
    expect(isNear(turned[0], 0.1f) && isNear(turned[1], 0.3f), "wheels turn three times as fast with two views, or not without the bug");
}

// Hats and plates: on what they are, with its light, not where nobody could see them, and nothing changes without them.
void testAttachments() {
    ModelStage stage;
    ExtraModels mod_models;
    const TextId hat_model = *TextId::parse("test:model_hat"), hat = *TextId::parse("test:hat"), sticker = *TextId::parse("test:sticker"), lost = *TextId::parse("test:lost");
    Model model;
    model.levels.push_back({{{}}, {}, {}, {}});
    model.lowest = {-0.1f, -0.1f, 0};
    model.highest = {0.1f, 0.1f, 0.2f};
    const ModelId hat_id = {77, 1};
    mod_models.models.emplace(hat_model, model);
    mod_models.uploaded.emplace(hat_model, hat_id);

    // The bike has the names of a real one, so that it has places: here only those that need no triangles.
    const TextId bike = *TextId::parse("base:bike_dumoto_500");
    Model wheels = *stage.assets.models.find(*TextId::parse("base:model_bike_test"));
    for (DetailLevel& level : wheels.levels) {
        level.vertices = {{{-0.3f, 0, 0}, {}, 0, 0}, {{0.3f, 0, 0}, {}, 0, 0}, {{0, 0, 0.6f}, {}, 0, 0}};
        level.indices = {0, 1, 2, 0, 1, 2};
        level.parts = {{1, {}, SkinPicture::NONE, 0, 3}, {2, {}, SkinPicture::NONE, 3, 3}};
    }
    stage.assets.models.add(baseId(MODEL_BIKE_DUMOTO_500), wheels);
    const ModelId bike_id = {50, 1};
    stage.uploaded.models.emplace(baseId(MODEL_BIKE_DUMOTO_500), bike_id);

    World world;
    world.content.attachments.kinds.add(hat, {.model = hat_model, .on = AttachTo::BIKE, .place = "rear_wheel", .position = {0, 0, 0.5f}, .scale = 2});
    world.content.attachments.kinds.add(sticker, {.model = hat_model, .on = AttachTo::BIKE, .place = "front_wheel"});
    world.content.attachments.kinds.add(lost, {.model = hat_model, .on = AttachTo::BIKE, .place = "nowhere"});
    const auto draw = [&](std::vector<TextId> worn, float x, float detail_distance, int players) {
        RaceShow show(stage.assets, stage.uploaded, &mod_models);
        show.step(world);  // tells it of the kinds
        RiderSight sight = riding(x);
        sight.bike_color = {10, 20, 30};
        updateShownRider(show.riders, RIDER, {}, {}, riding(0), STEP_SECONDS);
        updateShownRider(show.riders, OTHER, bike, {}, sight, STEP_SECONDS);
        show.riders.back().attachments = std::move(worn);
        RaceView view(RIDER, splitScreen(players)[0]);
        view.step(show, 0, {stage.map, stage.surfaces}, stage.bugs, STEP_SECONDS);
        RaceLook look;
        look.detail_distance = detail_distance;
        show.draw(1, 0, look, {&view, 1});
        const Scene around;
        return view.toView(around).only_here->instances;
    };
    const auto count = [&](const std::vector<Instance>& instances) { return std::ranges::count(instances, hat_id, &Instance::model); };
    const std::vector<Instance> without = draw({}, 5, 1, 1), with = draw({hat, sticker, lost}, 5, 1, 1);
    expect(count(without) == 0 && count(with) == 2 && with.size() == without.size() + 2, "what is worn is drawn, but for a place that isn't there");
    const auto worn_by = std::ranges::find(with, bike_id, &Instance::model);
    const auto worn = std::ranges::find(with, hat_id, &Instance::model);
    expect(worn != with.end() && worn_by != with.end() && worn->light.red == worn_by->light.red && worn->has_near_fog == worn_by->has_near_fog && worn->scale.x == 2 && worn->first_pose == Instance::AT_REST,
           "with the light and fog of what it is on");
    // The bones of the test's bike are 1 and 2 m ahead, and so are its wheels' middles; the hat is half a metre higher.
    expect(worn != with.end() && isNear(static_cast<float>(worn->position.x), 5 + 1, 0.01f) && isNear(static_cast<float>(worn->position.z), 0.1f + 0.3f + 0.5f, 0.01f), "at its place");
    expect(count(draw({hat, sticker}, 100, 1, 1)) == 2 && count(draw({hat, sticker}, 200, 1, 1)) == 1 && count(draw({hat, sticker}, 400, 1, 1)) == 0 &&
               count(draw({hat, sticker}, 400, 4, 1)) == 2, "small things go first with the distance, later with more detail");
    expect(count(draw({hat, sticker}, 40, 1, 1)) == 2 && count(draw({hat, sticker}, 100, 1, 4)) == 1, "and earlier in a split screen");
}

// Who is near is shown better, and in a crowd each keeps what is theirs while others come and go.
void testPeople() {
    ModelStage stage;
    stage.assets.models.add(baseId(MODEL_PEDESTRIAN), *stage.assets.models.find(baseId(MODEL_RIDER_SPORT_MAN)));
    const ModelId person_id = {60, 1};
    stage.uploaded.models.emplace(baseId(MODEL_PEDESTRIAN), person_id);
    stage.uploaded.skins.resize(static_cast<std::size_t>(FIRST_PERSON_SKIN) + 1);
    RaceShow show(stage.assets, stage.uploaded);
    RaceView view(RIDER);
    updateShownRider(show.riders, RIDER, {}, {}, riding(0), STEP_SECONDS);
    view.step(show, 0, {stage.map, stage.surfaces}, stage.bugs, STEP_SECONDS);
    const auto levelAt = [&](float x, float detail_distance) {
        ShownPerson person;
        person.skin = FIRST_PERSON_SKIN;
        person.now.place = person.before.place = {x, 0, 0};
        show.people = {person};
        RaceLook look;
        look.detail_distance = detail_distance;
        show.draw(1, 0, look, {&view, 1});
        const std::vector<Instance>& shown = view.toView(Scene{}).only_here->instances;
        const auto found = std::ranges::find(shown, person_id, &Instance::model);
        return found != shown.end() ? found->level : -1;
    };
    const float looked_at = view.place(1).target.x;
    expect(levelAt(looked_at + 29, 1) == 0 && levelAt(looked_at + 31, 1) == 1 && levelAt(looked_at + 31, 2) == 0,
           "somebody 30 m from the point looked at gets the simple model, later with more detail");

    World world;
    std::vector<PersonId> ids;
    for (int i = 0; i < 300; i++) {
        ids.push_back(world.people.add({}));
        world.people.find(ids.back())->body.pos.x = static_cast<float>(i);
    }
    std::vector<ShownPerson> people;
    updateShownPeople(people, world);
    for (int i = 0; i < 300; i += 3) {
        world.people.remove(ids[static_cast<std::size_t>(i)]);
    }
    for (const auto [id, person] : world.people) {
        person.body.pos.x += 0.25f;
    }
    const PersonId fresh = world.people.add({});
    updateShownPeople(people, world);
    const auto moves_on = [&](const ShownPerson& person) { return person.now.place.x - person.before.place.x == (person.id == fresh ? 0.0f : 0.25f); };
    expect(people.size() == 201 && std::ranges::all_of(people, moves_on), "each of a crowd goes on from their own place, and who takes a free slot starts there");
}

// Sparks and the like come from the events, only near a view, and move alike at any frame rate.
void testParticles() {
    const Stage stage;
    const Ground ground = {stage.map, stage.surfaces};
    const auto is_player = [](RiderId) { return true; };
    const Vec3f near_eye[] = {{0, -5, 1}}, far_eye[] = {{0, -500, 1}};
    RideEvent scrape;
    scrape.kind = RideEventKind::WALL_SPARKS;
    scrape.rider = RIDER;
    scrape.velocity = {20, 0, 0};
    scrape.normal = {0, 0, 1};

    Particles away;
    away.tell({&scrape, 1}, is_player, far_eye, stage.bugs, STEP_SECONDS);
    expect(away.all().empty(), "no sparks where nobody looks");

    std::vector<Vec3f> places;
    for (const int rate : {30, 60, 240}) {
        Particles particles;
        particles.tell({&scrape, 1}, is_player, near_eye, stage.bugs, STEP_SECONDS);
        expect(particles.all().size() == 4, "a player's bike scrapes off four sparks");
        for (int i = 0; i < rate / 5; i++) {
            particles.move(ground, 1.0f / static_cast<float>(rate));
        }
        places.push_back(particles.all().at(0).place);
    }
    expect(RR_vec3Distance(places[0], places[1]) < 0.05f && RR_vec3Distance(places[1], places[2]) < 0.05f, "they fly as far at any frame rate");

    // Across the way that they fly, all of them turn to one side with the original's bug.
    const auto spread = [&](const OriginalBugs& bugs) {
        Particles particles;
        for (int i = 0; i < 100; i++) {
            particles.tell({&scrape, 1}, is_player, near_eye, bugs, STEP_SECONDS);
        }
        // One that flies straight back counts as neither.
        return std::ranges::count_if(particles.all(), [](const Particle& particle) { return particle.velocity.y > 0; });
    };
    OriginalBugs without = stage.bugs;
    without.set(OriginalBug::SPARKS_TO_ONE_SIDE, false);
    const auto with_bug = spread(stage.bugs), spread_out = spread(without);
    std::printf("      %d of 400 sparks fly to the left, %d without the bug\n", static_cast<int>(with_bug), static_cast<int>(spread_out));
    expect(with_bug > 395 && spread_out > 150 && spread_out < 250, "sparks all fly to one side, or not without the bug");

    // Two players far apart, dust beside the first one.
    {
        Stage split;
        updateShownRider(split.show.riders, RIDER, {}, {}, riding(0), STEP_SECONDS);
        updateShownRider(split.show.riders, OTHER, {}, {}, riding(500), STEP_SECONDS);
        std::vector<RaceView> views;
        views.emplace_back(RIDER, splitScreen(2)[0]);
        views.emplace_back(OTHER, splitScreen(2)[1]);
        RaceLook look;
        for (RaceView& view : views) {
            view.step(split.show, STEP_SECONDS, {split.map, split.surfaces}, look.bugs, STEP_SECONDS);
        }
        split.show.draw(1, 0, look, views);  // now the cameras are in place
        split.show.tell({&scrape, 1}, views, look.bugs);
        split.show.draw(1, 0, look, views);
        const auto sprites = [&](std::size_t view) { return views[view].toView(Scene{}).only_here->sprites.size(); };
        expect(sprites(0) > 0 && sprites(1) > 0, "a crash far away is seen in the other view too");
    }

    // What comes out of a weapon holds still within one of the original's frames.
    const WeaponSpray zap = {WeaponSpray::Kind::ZAP, 0.4f, {0, 0.5f, 0}, {0, 1, 0}};
    const std::vector<Particle> now = weaponParticles(zap, {}, 0, 1.001), same = weaponParticles(zap, {}, 0, 1.02), later = weaponParticles(zap, {}, 0, 1.05);
    expect(now.size() == 3 && RR_vec3Distance(now[1].place, same[1].place) == 0 && RR_vec3Distance(now[1].place, later[1].place) > 0, "a tazer's sparks jump 30 times a second");
    expect(weaponParticles({}, {}, 0, 1).empty(), "and there are none without a blow");
}

}  // namespace

int main() {
    testOldPose();
    testFastWheels();
    testAttachments();
    testBetweenSteps();
    testFrameRate();
    testModes();
    testButtons();
    testSplitScreen();
    testMarks();
    testPeople();
    testParticles();
    return finishTest("race_view_test");
}
