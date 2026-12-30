// Not a test: draws pictures for us to look at, with the player's ROM. They show the original's art, so
// they stay on your own PC.
//
//     render_pictures ROM sheets FOLDER            all models, from the front and from behind
//     render_pictures ROM scenes FOLDER SCALE      the scenes made by reference_scene.py: *.txt gives *.ppm
#include <algorithm>
#include <cstring>
#include <map>
#include <sstream>

#include "real_assets.hpp"
#include "render_test_tools.hpp"

namespace {

void drawSheets(Renderer& renderer, const Assets& assets, const UploadedAssets& uploaded, const std::string& folder) {
    constexpr int COLUMNS = 8;
    constexpr int ROWS = 6;
    constexpr int CELL = 200;
    const ImageId image = renderer.addImage(COLUMNS * CELL, ROWS * CELL);
    RenderSettings settings;
    settings.anti_aliasing = 8;
    settings.aspect_ratio = FILLS_WINDOW;
    renderer.setSettings(settings);
    const auto count = static_cast<int>(assets.models.size());
    for (int sheet = 0; sheet * COLUMNS * ROWS < count; sheet++) {
        for (const bool from_behind : {false, true}) {
            std::vector<Scene> scenes(COLUMNS * ROWS);
            std::vector<View> views;
            for (int i = 0; i < COLUMNS * ROWS && sheet * COLUMNS * ROWS + i < count; i++) {
                const auto& [id, model] = assets.models[static_cast<std::uint32_t>(sheet * COLUMNS * ROWS + i)];
                Scene& scene = scenes[i];
                scene.fog.is_on = false;
                scene.background.horizon = scene.background.above = {96 / 255.0f, 112 / 255.0f, 136 / 255.0f, 1};
                Instance instance;
                instance.model = uploaded.model(id);
                instance.textures = uploaded.skins[0];
                instance.level = 0;
                scene.instances = {instance};
                const Vec3d middle = {(model.lowest.x + model.highest.x) / 2, (model.lowest.y + model.highest.y) / 2, (model.lowest.z + model.highest.z) / 2};
                const double size = std::max<double>(0.01, std::hypot(model.highest.x - model.lowest.x, model.highest.y - model.lowest.y, model.highest.z - model.lowest.z));
                // As in asset_sheets.cpp.
                const double side = from_behind ? -1 : 1;
                Camera camera;
                camera.view_angle = 20;
                camera.stretch = 1;
                camera.eye = {middle.x + side * size * 1.7, middle.y + side * size * 2.1, middle.z + size * 1.0};
                camera.near_limit = static_cast<float>(size) * 0.1f;
                camera.far_limit = 0;
                lookAt(camera, middle);
                const float left = static_cast<float>(i % COLUMNS) / COLUMNS;
                const float top = static_cast<float>(i / COLUMNS) / ROWS;
                views.push_back({&scene, nullptr, camera, left, top, left + 1.0f / COLUMNS, top + 1.0f / ROWS});
            }
            const Frame frame = {{}, image, views, nullptr};
            renderer.draw({&frame, 1});
            savePicture(renderer.readImage(image), std::format("{}/models{}_{:02}.ppm", folder, from_behind ? "_behind" : "", sheet));
        }
    }
    renderer.remove(image);
}

void readScene(std::istream& file, const Assets& assets, const UploadedAssets& uploaded, std::vector<Scene>& scenes, std::vector<View>& views) {
    constexpr float BRIGHTNESS = 5 / 255.0f;
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream in(line);
        std::string what;
        std::size_t view_number = 0;
        in >> what >> view_number;
        Scene& scene = scenes[view_number];
        if (what == "view") {
            View view;
            Vec3d target;
            Camera& camera = view.camera;
            in >> camera.eye.x >> camera.eye.y >> camera.eye.z >> target.x >> target.y >> target.z >> camera.up.x >> camera.up.y >> camera.up.z >>
                camera.view_angle >> camera.near_limit >> camera.far_limit >> scene.background.panorama.columns >> view.left >> view.top >> view.right >> view.bottom;
            lookAt(camera, target);
            view.scene = &scene;
            scene.background.panorama.strips = uploaded.sky;
            views.push_back(view);
        } else if (what == "cell") {
            std::size_t number = 0;
            in >> number;
            const Vec3f& middle = assets.world.cells[number].middle;
            Instance ground;
            ground.model = uploaded.cells[number];
            ground.position = {middle.x, middle.y, middle.z};
            ground.glow = {BRIGHTNESS, BRIGHTNESS, BRIGHTNESS, 0};
            scene.instances.push_back(ground);
        } else {
            std::string kind;
            int model = 0, skin = 0;
            std::size_t pose_count = 0;
            Instance thing;
            in >> kind >> model >> thing.level >> skin >> thing.has_near_fog >> thing.faces_eye >> thing.light.red >> thing.light.green >> thing.light.blue >>
                thing.position.x >> thing.position.y >> thing.position.z >> thing.rotation.x >> thing.rotation.y >> thing.rotation.z >> thing.rotation.w >> pose_count;
            const TextId id = baseId(AssetKind::MODEL, model);
            thing.model = uploaded.model(id);
            thing.textures = uploaded.skins[static_cast<std::size_t>(skin)];
            thing.light = {thing.light.red / 255, thing.light.green / 255, thing.light.blue / 255, 1};
            if (thing.faces_eye) {
                thing.rotation = {};
            }
            if (kind == "shadows" || kind == "skid_marks") {
                thing.light = {0, 0, 0, 1};
                thing.decal_layer = 1;
            }
            const Model* const source = assets.models.find(id);
            if (source == nullptr || source->levels[static_cast<std::size_t>(thing.level)].bones.size() != pose_count) {
                LOG_ERROR("test", "model {}, level {} doesn't have the scene's {} bones", model, thing.level, pose_count);
            } else {
                thing.first_pose = static_cast<std::uint32_t>(scene.poses.size());
                for (std::size_t i = 0; i < pose_count; i++) {
                    BonePose pose;
                    in >> pose.position.x >> pose.position.y >> pose.position.z >> pose.rotation.x >> pose.rotation.y >> pose.rotation.z >> pose.rotation.w;
                    scene.poses.push_back(pose);
                }
            }
            scene.instances.push_back(thing);
        }
    }
}

void drawScenes(Renderer& renderer, const Assets& assets, const UploadedAssets& uploaded, const std::string& folder, int scale) {
    RenderSettings settings;
    settings.aspect_ratio = FILLS_WINDOW;
    settings.anti_aliasing = scale > 1 ? 8 : 0;
    settings.smooth_distance = scale > 1;
    renderer.setSettings(settings);
    Canvas canvas(renderer, 320 * scale, 240 * scale);
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() != ".txt") {
            continue;
        }
        std::ifstream file(entry.path());
        std::vector<Scene> scenes(4);
        std::vector<View> views;
        readScene(file, assets, uploaded, scenes, views);
        const std::string name = folder + "/" + entry.path().stem().string();
        savePicture(canvas.draw(views), std::format("{}_x{}.ppm", name, scale));
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::printf("render_pictures ROM sheets|scenes FOLDER [SCALE]\n");
        return 1;
    }
    LogWatch log;
    const std::optional<Assets> assets = loadAssets(readWholeFile(argv[1]));
    if (!assets) {
        return 1;
    }
    const std::unique_ptr<Renderer> renderer = startRenderer();
    const UploadedAssets uploaded = uploadAssets(*renderer, *assets);
    if (std::strcmp(argv[2], "sheets") == 0) {
        drawSheets(*renderer, *assets, uploaded, argv[3]);
    } else {
        drawScenes(*renderer, *assets, uploaded, argv[3], argc > 4 ? std::atoi(argv[4]) : 1);
    }
    return log.problems() == 0 ? 0 : 1;
}
