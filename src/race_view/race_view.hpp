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
//     show.draw(part_of_step, seconds_since_last, look, views);     // for each picture
//     for (RaceView& view : views) { frame.views.push_back(view.toView(world_scene)); }
//
// Nothing in here changes a race. For riders whose states come over the network there is
// updateShownRider(show.riders, ...) with stepMarks() instead of step().
#pragma once

#include <array>
#include <map>
#include <span>
#include <vector>

#include "animation/rider_animation.hpp"
#include "assets/assets.hpp"
#include "game/core/random.hpp"
#include "race_camera.hpp"
#include "render/asset_upload.hpp"
#include "render/scene.hpp"
#include "rider_sight.hpp"
#include "skid_marks.hpp"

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

// The player's own settings.
struct RaceLook {
    OriginalBugs bugs = OriginalBugs::defaults(BugScope::LOOK_ONLY);
    float detail_distance = 1;  // as in RenderSettings
    float mark_distance = 65;   // how far away skid marks are seen, in metres
};

class RaceShow;

class RaceView {
public:
    explicit RaceView(RiderId rider, const ScreenPart& part = {});

    // After each step of the race, or while the player moves his camera in the pause menu.
    // `race_seconds`: since the race began. `step_seconds`: how long this step was.
    void step(const RaceShow& show, float race_seconds, const Ground& ground, const OriginalBugs& bugs, float step_seconds);

    // For the renderer, after RaceShow::draw. The scene is the world that stands around the race. Both have to
    // stay where they are until the picture is drawn.
    View toView(const Scene& world) const;

    RiderId rider;
    ScreenPart part;
    CameraMode normal_mode = CameraMode::FOLLOW;  // AUTO for somebody who only watches
    bool is_race_over = false;
    RaceCamera camera;  // for the player's buttons

    // Where the camera is, `part_of_step` of the way from the last step to this one.
    CameraPlace place(float part_of_step) const;

private:
    friend class RaceShow;
    void chooseMode(const ShownRider& shown);
    CameraSight look(const RaceShow& show, const ShownRider& shown) const;

    bool m_has_begun = false;
    bool m_was_out = false, m_was_finished = false, m_was_over = false;
    CameraPlace m_now, m_before;
    Random m_random;  // which way to look at a fall. Never the race's numbers
    CameraPlace m_shown;
    SkyPart m_sky;
    Scene m_scene;
};

class RaceShow {
public:
    RaceShow(const Assets& assets, const UploadedAssets& uploaded);

    void step(const World& world);
    void stepMarks() { m_marks.step(riders); }  // after `riders` was brought up to date some other way

    // Poses everybody and fills the views' scenes. `part_of_step`: 0 is the last step, 1 is this one.
    // `seconds`: since the last picture; 0 while the race is paused.
    void draw(float part_of_step, float seconds, const RaceLook& look, std::span<RaceView> views);

    std::vector<ShownRider> riders;
    const SkidMarks& marks() const { return m_marks; }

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
    void pose(Figure& figure, const RiderSight& state, float seconds, const RaceLook& look, int view_count);
    void addRider(RaceView& view, const ShownRider& rider, const RiderSight& state, const Figure& figure, const RaceLook& look);
    void addMarks(RaceView& view, float part_of_step, const RaceLook& look) const;
    static void setSky(RaceView& view, std::span<const RaceView> views, const OriginalBugs& bugs);

    const Assets& m_assets;
    const UploadedAssets& m_uploaded;
    AnimationSet m_animations;
    SkidMarks m_marks;
    std::map<std::uint32_t, Figure> m_figures;  // by RiderId::index
    std::vector<RiderSight> m_states;           // of `riders`, for this picture
};
