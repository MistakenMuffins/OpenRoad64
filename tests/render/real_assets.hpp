// The assets of the player's ROM, for the tests that look at real models and the real world.
#pragma once

#include <optional>

#include "../assets/read_file.hpp"
#include "render/asset_upload.hpp"

// Everything that stands still in the world.
inline Scene worldScene(const Assets& assets, const UploadedAssets& uploaded) {
    constexpr float BRIGHTNESS = 5 / 255.0f;
    Scene scene;
    for (std::size_t number = 0; number < assets.world.cells.size(); number++) {
        const WorldCell& cell = assets.world.cells[number];
        if (uploaded.cells[number]) {
            Instance ground;
            ground.model = uploaded.cells[number];
            ground.position = {cell.middle.x, cell.middle.y, cell.middle.z};
            ground.glow = {BRIGHTNESS, BRIGHTNESS, BRIGHTNESS, 0};
            scene.instances.push_back(ground);
        }
        for (const SceneryItem& item : cell.scenery) {
            if (item.is_here) {
                Instance thing;
                thing.model = uploaded.model(item.model);
                thing.position = {item.position.x, item.position.y, item.position.z};
                thing.rotation = item.faces_camera ? Quat{} : item.rotation;
                thing.faces_eye = item.faces_camera;
                scene.instances.push_back(thing);
            }
        }
    }
    scene.background.panorama.strips = uploaded.sky;
    return scene;
}
