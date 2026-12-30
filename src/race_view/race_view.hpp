// How a race is seen: any number of views, in split screen or in windows of their own.
//
//     RaceShow show(assets, uploaded);                      // one for a race
//     std::vector<RaceView> views;
//     for (const ScreenPart& part : splitScreen(2)) {       // or one RaceView with ScreenPart{}
//         views.emplace_back(rider_ids[part.number], part);
//     }
//
//     show.step(world);                                     // after each step of the race
//     for (RaceView& view : views) { view.step(show, seconds, ground, look.bugs, step_seconds); }
//
//     show.tell(events, views, look.bugs);                  // what happened, once it is certain: sparks and the like
//     show.draw(part_of_step, seconds_since_last, look, views);     // for each picture
//     for (RaceView& view : views) { frame.views.push_back(view.toView(world_scene)); }
//
// Nothing in here changes a race.
#pragma once

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "animation/rider_animation.hpp"
#include "animation/standing_body.hpp"
#include "animation/moving_parts.hpp"
#include "assets/assets.hpp"
#include "fog_clouds.hpp"
#include "free_look.hpp"
#include "game/core/random.hpp"
#include "mods/world_draw_list.hpp"
#include "object_lights.hpp"
#include "running_lights.hpp"
#include "effects.hpp"
#include "emitters.hpp"
#include "particles.hpp"
#include "race_camera.hpp"
#include "render/asset_upload.hpp"
#include "render/scene.hpp"
#include "rider_sight.hpp"
#include "shown_things.hpp"
#include "skid_marks.hpp"
#include "standing_vehicles.hpp"

// A view's part of its window: 0 to 1 from the left and the top.
struct ScreenPart {
    int number = 0;  // which view of `count`
    int count = 1;
    float left = 0, top = 0, right = 1, bottom = 1;
    int window = 0;  // views with the same number share a window
};
// As in the original: 1, 2 on top of each other, 3 and 4 in the corners. With 3 players the fourth
// corner is there for a view of whomever one likes.
std::vector<ScreenPart> splitScreen(int players, int window = 0);

// The sign over a thing to pick up. Where the decomp has it in g_item_sprites.
SpriteNumber pickupSprite(PickupKind kind);

// The player's own settings.
struct RaceLook {
    OriginalBugs bugs = OriginalBugs::defaults(BugScope::LOOK_ONLY);
    float detail_distance = 1;  // as in RenderSettings
    double seconds = 0;  // Scene::seconds of what stands around
    bool has_flat_shadows = true;  // the original's, without RenderSettings::has_shadows
    float mark_distance = 65;   // how far away skid marks are seen, in metres
    FogCloudLook fog_clouds;
    float darkness = 0;            // from 0 to 1: how bright lamps are
    bool has_blinkers = true;      // RenderSettings::has_halos: without them the police only blinks in its pictures
    Rgba daylight;                 // on flat ground, for the sprites and triangles of mods
    PartClock parts;               // for what moves by itself
    std::optional<Ground> ground;  // for the light of lamps that shine down from above
    float rain_slant = 1;          // how much of the speed one rides at leans the rain over: 0 while the race stands still
};

class RaceShow;

class RaceView {
public:
    explicit RaceView(RiderId rider, const ScreenPart& part = {});

    // After each step of the race, or while the player moves his camera in the pause menu.
    // `race_seconds`: since the race began. `step_seconds`: how long this step was.
    void step(const RaceShow& show, float race_seconds, const Ground& ground, const OriginalBugs& bugs, float step_seconds);

    // Instead of the last step(), after RaceShow::redo. `part_of_step`: of the last picture.
    void redo(const RaceShow& show, float race_seconds, const Ground& ground, const OriginalBugs& bugs, float step_seconds, float part_of_step);

    void watch(RiderId who);  // from the next step on; the camera jumps there

    // Before each RaceShow::draw, with the same `part_of_step`, for a player who can look round with a stick.
    void lookAround(const StickPush& push, const Ground& ground, float seconds, float part_of_step);

    // For the renderer, after RaceShow::draw. The scene is the world that stands around the race. Both have to
    // stay where they are until the picture is drawn.
    View toView(const Scene& world) const;

    RiderId rider;
    ScreenPart part;
    CameraMode normal_mode = CameraMode::FOLLOW;  // AUTO for somebody who only watches
    bool is_race_over = false;
    RaceCamera camera;  // for the player's buttons
    std::optional<CameraPlace> own_place;  // where a script wants the camera, in the next picture

    // Where the camera is, `part_of_step` of the way from the last step to this one. Without looking round.
    CameraPlace place(float part_of_step) const;
    // The same with it, as in the picture.
    CameraPlace shownPlace(float part_of_step) const;

private:
    friend class RaceShow;
    void chooseMode(const ShownRider& shown);
    CameraSight look(const RaceShow& show, const ShownRider& shown) const;
    // As place(), without what is left to catch up with after a redo().
    CameraPlace pathPlace(float part_of_step) const;
    // For the renderer, see View::speed.
    Vec3f rideSpeed(float part_of_step) const;

    // What goes on from step to step, besides the camera.
    struct Progress {
        bool has_begun = false;
        bool had_left = false, was_finished = false, was_over = false;
        CameraPlace now;
        float pace = 0;  // how fast the camera goes the way it looks, in metres a second, without its jerks
        Random random;  // which way to look at a fall. Never the race's numbers
    };
    Progress m_progress;
    Progress m_progress_before;  // the last step
    RaceCamera m_camera_before;

    CameraPlace m_before;  // where the camera was a step ago
    CatchUp m_catch_up;  // as ShownRider's
    CameraPlace m_gap;       // what is missing to what the last picture showed, when the catching up began
    bool m_has_cut = false;  // in this step: nothing between m_before and now
    bool m_is_sheltered = false;  // the camera, under a roof
    std::optional<Vec2f> m_clouds_ahead;  // where the camera looks, slowly: or fog clouds would turn with each bend
    FreeLook m_free_look;
    bool m_is_riding = false;

    // For the picture.
    CameraPlace m_shown;
    Vec3f m_speed;  // rideSpeed()
    SkyPart m_sky;
    Scene m_scene;
};

class RaceShow {
public:
    // `mod_models`: for what riders wear. All of these have to stay.
    RaceShow(const Assets& assets, const UploadedAssets& uploaded, const ExtraModels* mod_models = nullptr, const EffectKinds* effects = nullptr);

    // `corrections`: online, see game/correction.hpp.
    void step(const World& world, std::span<const RiderCorrection> corrections = {});
    // Instead of the last step(), which was done again. `part_of_step`: of the last picture; the next ones go on from there.
    void redo(const World& world, float part_of_step, std::span<const RiderCorrection> corrections = {});
    // Sparks, dust and smoke for what has happened near a view.
    void tell(std::span<const RideEvent> events, std::span<const RaceView> views, const OriginalBugs& bugs);
    // The effects that mods want: of the race after each step, and of ui.lua for each picture.
    void tellEffects(const Cues& cues, std::uint32_t step, int steps_per_second) {
        m_effects.tell(cues, step, steps_per_second);
        m_marks.addPlaced(cues, {m_assets.world, m_surfaces});
    }
    void tellOwnEffects(const Cues& cues) { m_own_effects.tell(cues, 0, 1); }
    void stepMarks(const Cues& cues = {}) { m_marks.step(riders, vehicles, cues); }  // after `riders` was brought up to date some other way

    // Poses everybody and fills the views' scenes. `part_of_step`: 0 is the last step, 1 is this one.
    // `seconds`: since the last picture; 0 while the race is paused.
    void draw(float part_of_step, float seconds, const RaceLook& look, std::span<RaceView> views);

    // After draw(): what scripts want in one view. `texture`: of a picture that they may name.
    void addDrawing(RaceView& view, const WorldDrawList& list, const RaceLook& look, const std::function<TextureId(const TextId&)>& texture) const;
    void addParticle(const NewParticle& particle, TextureId texture, float shape);  // `shape`: the picture's height for a width of 1

    // Marks those whose models ignore the light: for what the race doesn't draw itself, such as the things beside the road.
    void ignoreLight(std::span<Instance> instances, const Content& content);

    std::vector<ShownRider> riders;
    std::vector<ShownVehicle> vehicles;
    std::vector<ShownPerson> people;
    std::vector<ShownObject> objects;  // of mods
    // What stands around the race and has a model that something comes out of, see emitters.hpp. Whoever draws the race sets it.
    struct Emitting {
        TextId model;
        LitThing thing;
    };
    std::vector<Emitting> emitting;
    // The player's setting: also the vehicles that aren't on the road yet, or not any more. Counts from the next step on.
    bool shows_all_vehicles = false;
    const StandingVehicles& standing() const { return m_standing; }
    const SkidMarks& marks() const { return m_marks; }
    const Particles& particles() const { return m_particles; }
    std::size_t effectPieces() const { return m_effects.count() + m_own_effects.count(); }

private:
    static constexpr int LEVELS = 3;

    // The movements of one rider that go on from picture to picture.
    struct Figure {
        std::array<RiderPose, LEVELS> poses;  // see OLD_POSE_AFTER_FINISH; else they are all the same
        float lean = 0, rest_time = 0;
        WheelPoses wheels;
        std::array<bool, LEVELS> is_seen{};
        bool is_new = true;
    };
    struct Models {
        const Model* model = nullptr;
        ModelId uploaded;
    };

    Models find(const TextId& id) const;
    // What a rider's body looks like. `usual`: the game's own one, whose place a mod's `rider_model` takes.
    Models findBody(const TextId& rider_model, const TextId& usual) const;
    // Finds the models that ignore the light, once for the race.
    void findIgnoring(const Content& content);
    void markIgnoring(std::span<Instance> instances) const;  // as ignoreLight(), with what was found
    void pose(Figure& figure, const RiderSight& state, float seconds, const RaceLook& look, int view_count);
    void addRider(RaceView& view, const ShownRider& rider, const RiderSight& state, const Figure& figure, const RaceLook& look);
    // What hangs on a bike or rider that was just put into the scene. `poses`: where the bones of its best level begin there.
    void addAttachments(RaceView& view, const ShownRider& rider, AttachTo on, const TextId& wearer, const Model& model, const Instance& instance,
                        std::uint32_t poses, const RaceLook& look);
    // Those of a bike or a model. A bike is called otherwise than its model.
    const RunningLights& lightsOn(const TextId& id, const TextId& model_id, const Model& model);
    // What shines now on something that moves, of the kinds that are on.
    void addLightsOf(RaceView& view, const RunningLights& lights, const LitThing& thing, LightKinds on, bool brakes, const RaceLook& look) const;
    void emitFrom(const TextId& id, const Model& model, const LitThing& thing, const RaceLook& look);
    void addLamps(RaceView& view, const ShownRider& rider, const RiderSight& state, const TextId& model_id, const Model& model, const RaceLook& look);
    const Quat& frontAhead(int object_kind);
    void addVehicles(RaceView& view, float part_of_step, const RaceLook& look);
    // `added`: one that a mod has added, or null. `phase`: for the parts that move by themselves.
    void addVehicle(RaceView& view, ThingPlace shown, int object_kind, const AddedVehicle* added, const std::array<std::uint8_t, 3>& color, bool brakes, const LightRules& rules, int phase, const RaceLook& look);
    void stepStanding(const World& world);
    void addPeople(RaceView& view, float part_of_step, const RaceLook& look) const;
    // The bones of a rider or somebody on foot who plays an animation of the game or of a mod, or keeps still. Gives Instance::first_pose
    // of the best level.
    std::uint32_t addFigurePoses(Scene& scene, const Model& model, const TextId& model_id, const TextId& animation, double seconds, bool stays) const;
    // Of somebody on foot, for a rider's model.
    void stand(const TextId& model_id, std::span<BonePose, RIDER_BONE_COUNT> bones) const;
    void wear(Instance& instance, int skin) const;
    void addObjects(RaceView& view, float part_of_step, const RaceLook& look);
    void addMarks(RaceView& view, float part_of_step, const RaceLook& look) const;
    // Where the one is that an effect goes with, in the picture.
    std::optional<Effects::Source> sourceOf(const Cue& cue, float part_of_step) const;
    void addSprites(RaceView& view, std::span<const Particle> from_weapons, const RaceLook& look) const;
    void addFogClouds(RaceView& view, float seconds, const FogCloudLook& look);
    // A picture that is SCREEN pixels large.
    Sprite spriteAt(SpriteNumber number, const Vec3f& place, float scale) const;
    // Keeps what the pictures need of the world until the next step.
    void noteWorld(const World& world);

    // A kind of attachment on one model of a bike or rider.
    struct Fitted {
        Models models;
        ModelPlace place;  // with the kind's own position and turn
        float scale = 1;
        float radius = 0;  // in metres, around `place`
    };
    // Nothing if it can't be there: worked out once for each two.
    const std::optional<Fitted>& fit(const TextId& kind, const TextId& wearer, const Model& model);
    static void setSky(RaceView& view, std::span<const RaceView> views, const OriginalBugs& bugs);

    const Assets& m_assets;
    const UploadedAssets& m_uploaded;
    const ExtraModels* m_mod_models;
    AnimationSet m_animations;
    SkidMarks m_marks;
    Particles m_particles;
    const EffectKinds* m_effect_kinds;
    Effects m_effects, m_own_effects;
    ModelEmitters m_model_emitters;
    // For the picture that is drawn now.
    float m_emit_seconds = 0;
    std::vector<Vec3f> m_eyes;
    std::vector<std::pair<TextId, Vec3d>> m_emitted;  // where each thing was that has smoked, or it would again in each view that shows it
    std::vector<PickupPlace> m_pickups;
    Attachments m_attachments;  // the race's kinds
    ContentList<GestureKind> m_gestures;  // the same
    std::map<TextId, StandingBody> m_standing_bodies;  // for each model of a rider
    std::map<TextId, std::vector<ModelPlace>> m_places;  // by the bike's or rider's model
    std::map<std::pair<TextId, TextId>, std::optional<Fitted>> m_fitted;  // by kind and wearer
    ObjectLights m_lamps;        // the race's
    std::vector<AddedVehicle> m_added_vehicles;  // the same
    std::map<int, Quat> m_fronts_ahead;  // of vehicles, by their object kind
    std::map<TextId, RunningLights> m_lights_on;  // on the bikes and models that were seen so far
    RoadLights m_road_lights;
    LightKinds m_signals_on = 0;  // the switches for all things
    std::optional<std::vector<ModelId>> m_ignore_light;  // those models; nothing: not looked for yet
    SurfaceTunings m_surfaces;
    float m_step_seconds = 0;
    std::vector<RiderId> m_players;
    double m_seconds = 0;  // of all pictures, while the race goes on
    std::vector<ShownRider> m_riders_before;    // the last step
    std::vector<ShownVehicle> m_vehicles_before;
    std::vector<ShownPerson> m_people_before;
    StandingVehicles m_standing;
    std::vector<ShownObject> m_objects_before;
    std::map<std::uint32_t, Figure> m_figures;  // by RiderId::index
    std::vector<RiderSight> m_states;           // of `riders`, for this picture
    FogClouds m_fog_clouds;
};
