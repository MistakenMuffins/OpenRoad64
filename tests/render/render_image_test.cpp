// Draws into images and compares single pixels with what they must be.
#include <algorithm>
#include <cstring>
#include <random>

#include "render_test_tools.hpp"

namespace {

constexpr Rgba RED = {1, 0, 0, 1};
constexpr Rgba GREEN = {0, 1, 0, 1};
constexpr Rgba BLUE = {0, 0, 1, 1};
constexpr Rgba WHITE = {1, 1, 1, 1};
constexpr Rgba GREY = {0.2f, 0.2f, 0.2f, 1};

// Every pixel as it is: no fog, one sample, the texture's own pixels.
RenderSettings exactSettings() {
    RenderSettings settings;
    settings.anti_aliasing = 0;
    settings.aspect_ratio = FILLS_WINDOW;
    settings.smooth_distance = false;
    return settings;
}

Scene plainScene() {
    Scene scene;
    scene.fog.is_on = false;
    scene.background.horizon = GREY;
    scene.background.above = GREY;
    return scene;
}

Instance at(ModelId model, Vec3d position, Rgba light, float size = 1) {
    Instance instance;
    instance.model = model;
    instance.position = position;
    instance.light = light;
    instance.scale = {size, size, size};
    return instance;
}

std::vector<std::uint8_t> randomPixels(int count, unsigned seed, bool is_solid = true) {
    std::mt19937 random(seed);
    std::vector<std::uint8_t> pixels(std::size_t(count) * 4);
    for (std::size_t i = 0; i < pixels.size(); i++) {
        pixels[i] = is_solid && i % 4 == 3 ? 255 : static_cast<std::uint8_t>(random());
    }
    return pixels;
}

void testTriangles(Renderer& renderer) {
    constexpr int SIZE = 128;
    Canvas canvas(renderer, SIZE, SIZE);
    const std::vector<Vec3f> corners = {{-4, 10, -6}, {7, 10, -2}, {-1, 10, 8}};
    const ModelId front = renderer.addMesh(plainMesh(corners), "triangle");
    const ModelId back = renderer.addMesh(plainMesh({corners[0], corners[2], corners[1]}), "triangle from behind");
    Scene scene = plainScene();
    scene.instances = {at(front, {}, RED), at(back, {0, -5, 0}, GREEN)};
    const Picture picture = canvas.draw(scene, squareCamera());

    int wrong = 0;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            // Where the pixel's middle is on the triangle's plane, and how far inside each edge.
            const float px = ((static_cast<float>(x) + 0.5f) / SIZE * 2 - 1) * 10;
            const float pz = (1 - (static_cast<float>(y) + 0.5f) / SIZE * 2) * 10;
            float inside = 1e9f;
            for (int i = 0; i < 3; i++) {
                const Vec3f& a = corners[i];
                const Vec3f& b = corners[(i + 1) % 3];
                inside = std::min(inside, ((b.x - a.x) * (pz - a.z) - (b.z - a.z) * (px - a.x)) / std::hypot(b.x - a.x, b.z - a.z));
            }
            if (std::abs(inside) > 0.01f) {
                wrong += !isNear(pixelOf(picture, x, y), pixelOf(inside > 0 ? RED : GREY), 1);
            }
        }
    }
    expect(wrong == 0, "a triangle covers exactly its pixels, and only its front is drawn");
    renderer.remove(front);
    renderer.remove(back);
}

void testDepth(Renderer& renderer) {
    Canvas canvas(renderer, 32, 32);
    const ModelId wall = renderer.addMesh(wallMesh(), "wall");
    for (const auto& [distance, gap] : {std::pair{1.5, 0.0001}, {1000.0, 0.05}, {100'000.0, 5.0}}) {
        bool is_right = true;
        for (const bool near_first : {true, false}) {
            Scene scene = plainScene();
            const float size = static_cast<float>(distance);
            scene.instances = {at(wall, {0, distance, 0}, RED, size), at(wall, {0, distance + gap, 0}, GREEN, size)};
            if (!near_first) {
                std::swap(scene.instances[0], scene.instances[1]);
            }
            const Picture picture = canvas.draw(scene, squareCamera());
            for (int i = 10; i < 22; i++) {
                is_right &= isPixel(picture, i, 31 - i, pixelOf(RED));
            }
        }
        expect(is_right, std::format("at {} m, what is {} m nearer hides the other", distance, gap).c_str());
    }
    renderer.remove(wall);
}

void testFarFromOrigin(Renderer& renderer) {
    constexpr int SIZE = 128;
    Canvas canvas(renderer, SIZE, SIZE);
    const TextureId texture = renderer.addTexture(plainTexture(16, 16, randomPixels(256, 1)), "noise");
    const ModelId wall = renderer.addMesh(wallMesh(texture), "wall");
    const auto drawAt = [&](Vec3d origin, int step) {
        Scene scene = plainScene();
        for (int i = 0; i < 12; i++) {
            Instance instance = at(wall, {origin.x + i % 4 * 1.7 - 2.5, origin.y + 5 + i * 0.37, origin.z + i / 4 * 1.3 - 1.5}, WHITE);
            const float half = 0.05f * static_cast<float>(i);
            instance.rotation = {0, 0, std::sin(half), std::cos(half)};
            scene.instances.push_back(instance);
        }
        Camera camera = squareCamera();
        camera.eye = {origin.x + step * 0.013, origin.y - step * 0.007, origin.z + step * 0.003};
        lookAt(camera, {origin.x + 0.2, origin.y + 7, origin.z});
        return canvas.draw(scene, camera);
    };
    // Coordinates in floats would jump by 8 mm here, which is several pixels.
    int most = 0;
    for (int step = 0; step < 20; step++) {
        const Picture here = drawAt({}, step);
        const Picture there = drawAt({100'000.3, -100'000.7, 3000.1}, step);
        int different = 0;
        for (int i = 0; i < SIZE * SIZE; i++) {
            different += !isNear(pixelOf(here, i % SIZE, i / SIZE), pixelOf(there, i % SIZE, i / SIZE), 12);
        }
        most = std::max(most, different);
    }
    std::printf("      at most %d of %d pixels differ\n", most, SIZE * SIZE);
    expect(most < SIZE * SIZE / 500, "100 km from the origin a moving camera sees the same as at the origin");
    renderer.remove(wall);
    renderer.remove(texture);
}

void testDecals(Renderer& renderer) {
    constexpr int WIDTH = 320;
    constexpr int HEIGHT = 240;
    Canvas canvas(renderer, WIDTH, HEIGHT);
    // A sloping, uneven road of long triangles, whose corners have nothing to do with the decal's.
    std::vector<Vec3f> corners;
    constexpr float SLOPE = 0.07f;
    for (int i = 0; i < 40; i++) {
        const float y0 = static_cast<float>(i) * 25.3f - 20;
        const float y1 = y0 + 25.3f;
        const Vec3f a = {-9.1f, y0, y0 * SLOPE}, b = {8.7f, y0, y0 * SLOPE}, c = {8.7f, y1, y1 * SLOPE}, d = {-9.1f, y1, y1 * SLOPE};
        corners.insert(corners.end(), {a, b, c, a, c, d});
    }
    const ModelId road = renderer.addMesh(plainMesh(corners), "road");
    const ModelId wall = renderer.addMesh(wallMesh(), "wall");
    int missing = 0;
    int seen = 0;
    int through = 0;
    for (int step = 0; step < 240; step++) {
        const float distance = 5 * std::pow(1.0215f, static_cast<float>(step));  // up to 800 m
        const float place = distance + 1;
        Decal decal;
        decal.position = {0.3, place, place * SLOPE};
        const float half = std::atan(SLOPE) / 2;
        decal.rotation = {std::sin(half), 0, 0, std::cos(half)};
        decal.width = 3 + distance * 0.05f;
        decal.height = 4 + distance * 0.1f;
        decal.light = RED;
        Scene scene = plainScene();
        scene.decals = {decal};
        Camera camera;
        camera.far_limit = 0;
        camera.eye = {0.1, 1 + step * 0.0017, 1.2 + step * 0.01};
        lookAt(camera, decal.position);
        const Picture alone = canvas.draw(scene, camera);
        scene.instances = {at(road, {}, GREEN)};
        const Picture on_road = canvas.draw(scene, camera);
        // Something in front must still hide it.
        scene.instances.push_back(at(wall, {0.3, place - decal.height / 2 - 0.01 * distance, place * SLOPE}, BLUE, decal.width * 1.2f));
        const Picture behind = canvas.draw(scene, camera);
        for (int i = 0; i < WIDTH * HEIGHT; i++) {
            const int x = i % WIDTH;
            const int y = i / WIDTH;
            const Pixel red = pixelOf(RED);
            if (isNear(pixelOf(alone, x, y), red, 1)) {
                seen++;
                missing += !isNear(pixelOf(on_road, x, y), red, 1);
            }
            through += isNear(pixelOf(behind, x, y), red, 1) && y < HEIGHT / 2 + 1 && x > WIDTH / 2 - 2 && x < WIDTH / 2 + 2 && y > HEIGHT / 2 - 1;
        }
    }
    std::printf("      %d pixels of the decal seen, %d missing, %d through the wall\n", seen, missing, through);
    expect(seen > 100'000 && missing == 0, "a decal on a road never flickers, from 5 m to 800 m");
    expect(through == 0, "it doesn't shine through what stands in front");
    renderer.remove(road);
    renderer.remove(wall);
}

// The N64's formula, from the distance.
float originalFog(float distance, float near_limit, float far_limit) {
    const float z = (far_limit + near_limit) / (far_limit - near_limit) - 2 * far_limit * near_limit / ((far_limit - near_limit) * distance);
    return std::clamp((32000 * z - 31744) / 256, 0.0f, 1.0f);
}

void testFog(Renderer& renderer) {
    Canvas canvas(renderer, 16, 16);
    const ModelId wall = renderer.addMesh(wallMesh(), "wall");
    const auto fogAt = [&](float distance, float far_limit, bool is_near) {
        Scene scene = plainScene();
        scene.fog = {};
        scene.fog.color = BLUE;
        scene.instances = {at(wall, {0, distance, 0}, RED, distance * 4)};
        scene.instances[0].has_near_fog = is_near;
        Camera camera = squareCamera();
        camera.far_limit = far_limit;
        return pixelOf(canvas.draw(scene, camera), 8, 8);
    };
    bool is_right = true;
    bool is_near_right = true;
    for (const float distance : {5.0f, 100.0f, 197.0f, 250.0f, 322.0f, 440.0f, 700.0f, 890.0f}) {
        for (const float far_limit : {450.0f, 900.0f}) {
            if (distance >= far_limit) {
                continue;
            }
            const auto wanted = [](float fog) {
                return Pixel{static_cast<int>(std::lround((1 - fog) * 255)), 0, static_cast<int>(std::lround(fog * 255))};
            };
            is_right &= isNear(fogAt(distance, far_limit, false), wanted(originalFog(distance, 1, far_limit)), 2);
            is_near_right &= isNear(fogAt(distance, far_limit, true), wanted(originalFog(distance, 1, 327.67f)), 2);
        }
    }
    expect(is_right, "fog is as the N64 calculates it");
    expect(is_near_right, "models near the camera have the original's thicker fog");

    RenderSettings settings = renderer.settings();
    expect(isNear(fogAt(950, 900, false), pixelOf(GREY), 1), "nothing beyond the N64's limit");
    settings.draw_distance = DrawDistance::FURTHER;
    renderer.setSettings(settings);
    expect(fogAt(950, 900, false)[0] > 120 && isNear(fogAt(2750, 900, false), pixelOf(GREY), 1), "'further' shows three times as much");
    settings.draw_distance = DrawDistance::NO_LIMIT;
    renderer.setSettings(settings);
    expect(fogAt(1500, 900, false)[2] == 0 && fogAt(50'000, 900, false)[0] > 0, "without a limit there is only a little haze, even at 50 km");
    renderer.setSettings(exactSettings());
    renderer.remove(wall);
}

void testFilter(Renderer& renderer) {
    constexpr int TEXELS = 8;
    constexpr int SIZE = 200;
    Canvas canvas(renderer, SIZE, SIZE);
    const std::vector<std::uint8_t> pixels = randomPixels(TEXELS * TEXELS, 7);
    const TextureId texture = renderer.addTexture(plainTexture(TEXELS, TEXELS, pixels), "noise");
    const ModelId wall = renderer.addMesh(wallMesh(texture), "wall");
    Scene scene = plainScene();
    scene.instances = {at(wall, {0, 2, 0}, WHITE, 4)};  // exactly the view
    const Picture picture = canvas.draw(scene, squareCamera());

    // As the N64 does it, with the picture as it lies in the ROM: upside down.
    const auto stored = [&](int s, int t, int channel) {
        const int x = (s % TEXELS + TEXELS) % TEXELS;
        const int y = TEXELS - 1 - (t % TEXELS + TEXELS) % TEXELS;
        return static_cast<float>(pixels[(std::size_t(y) * TEXELS + x) * 4 + channel]);
    };
    int wrong = 0;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            const float s = (static_cast<float>(x) + 0.5f) / SIZE * TEXELS - 0.5f;
            const float t = (1 - (static_cast<float>(y) + 0.5f) / SIZE) * TEXELS - 0.5f;
            const int s0 = static_cast<int>(std::floor(s));
            const int t0 = static_cast<int>(std::floor(t));
            const float fs = s - static_cast<float>(s0);
            const float ft = t - static_cast<float>(t0);
            Pixel wanted;
            for (int c = 0; c < 3; c++) {
                const float t00 = stored(s0, t0, c), t10 = stored(s0 + 1, t0, c), t01 = stored(s0, t0 + 1, c), t11 = stored(s0 + 1, t0 + 1, c);
                wanted[c] = static_cast<int>(std::lround(fs + ft < 1 ? t00 + fs * (t10 - t00) + ft * (t01 - t00)
                                                                     : t11 + (1 - fs) * (t01 - t11) + (1 - ft) * (t10 - t11)));
            }
            wrong += !isNear(pixelOf(picture, x, y), wanted, 2);
        }
    }
    std::printf("      %d of %d pixels differ\n", wrong, SIZE * SIZE);
    expect(wrong == 0, "the filter mixes the same three pixels as the N64");
    renderer.remove(wall);
    renderer.remove(texture);
}

void testAlpha(Renderer& renderer) {
    constexpr int SIZE = 64;
    Canvas canvas(renderer, SIZE, SIZE);
    // The left half is a hole; the other texture is see-through all over.
    const TextureId holes = renderer.addTexture(plainTexture(2, 1, {255, 255, 255, 0, 255, 255, 255, 255}, DrawMode::CUT_OUT), "holes");
    const TextureId glass = renderer.addTexture(plainTexture(1, 1, {255, 255, 255, 128}, DrawMode::SEE_THROUGH), "glass");
    const ModelId fence = renderer.addMesh(wallMesh(holes), "fence");
    const ModelId pane = renderer.addMesh(wallMesh(glass), "pane");
    const auto mix = [](const Pixel& below, const Rgba& above) {
        Pixel out;
        const Pixel top = pixelOf(above);
        for (int i = 0; i < 3; i++) {
            out[i] = static_cast<int>(std::lround((static_cast<float>(top[i]) * 128 + static_cast<float>(below[i]) * 127) / 255));
        }
        return out;
    };
    for (const int samples : {0, 4}) {
        RenderSettings settings = exactSettings();
        settings.anti_aliasing = samples;
        settings.texture_filter = TextureFilter::SHARP;
        renderer.setSettings(settings);
        Scene scene = plainScene();
        std::vector<Instance> all = {at(pane, {0, 10, 0}, RED, 30), at(pane, {0, 8, 0}, GREEN, 30), at(fence, {0, 6, 0}, BLUE, 12),
                                     at(pane, {0, 4, 0}, WHITE, 30)};
        std::mt19937 random(3);
        bool is_right = true;
        for (int i = 0; i < 24; i++) {
            std::shuffle(all.begin(), all.end(), random);
            scene.instances = all;
            const Picture picture = canvas.draw(scene, squareCamera());
            is_right &= isPixel(picture, SIZE / 4, SIZE / 2, mix(mix(mix(pixelOf(GREY), RED), GREEN), WHITE), 2);
            is_right &= isPixel(picture, SIZE * 3 / 4, SIZE / 2, mix(pixelOf(BLUE), WHITE), 2);
        }
        expect(is_right, samples == 0 ? "holes and see-through things are right, whatever their order in the scene"
                                      : "the same with anti-aliasing");
    }
    renderer.setSettings(exactSettings());
    for (const ModelId id : {fence, pane}) {
        renderer.remove(id);
    }
    renderer.remove(holes);
    renderer.remove(glass);
}

void testSplitScreen(Renderer& renderer) {
    Canvas canvas(renderer, 101, 77);  // odd, so that edges have to be rounded
    const ModelId wall = renderer.addMesh(wallMesh(), "wall");
    const Rgba colors[4] = {RED, GREEN, BLUE, WHITE};
    std::vector<Scene> scenes(4, plainScene());
    std::vector<View> views;
    for (int i = 0; i < 4; i++) {
        scenes[i].instances = {at(wall, {0, 2, 0}, colors[i], 50)};
        const float left = static_cast<float>(i % 2) / 2;
        const float top = static_cast<float>(i / 2) / 2;
        views.push_back({&scenes[i], nullptr, squareCamera(), left, top, left + 0.5f, top + 0.5f});
    }
    const Picture picture = canvas.draw(views);
    int wrong = 0;
    for (int y = 0; y < 77; y++) {
        for (int x = 0; x < 101; x++) {
            wrong += !isNear(pixelOf(picture, x, y), pixelOf(colors[(x >= 51) + (y >= 39) * 2]), 1);
        }
    }
    expect(wrong == 0, "four views each fill their quarter, without a gap");

    // One scene for all, and something that only one of them sees.
    Scene shared = plainScene();
    shared.instances = {at(wall, {0, 5, 0}, RED, 2)};
    Scene own = plainScene();
    own.instances = {at(wall, {0, 3, 0}, GREEN, 1)};
    views[0].only_here = &own;
    for (View& view : views) {
        view.scene = &shared;
    }
    const Picture same = canvas.draw(views);
    expect(isPixel(same, 25, 19, pixelOf(GREEN)) && isPixel(same, 76, 19, pixelOf(RED)) && isPixel(same, 25, 58, pixelOf(RED)),
           "views share a scene, and one has something of its own");
    renderer.remove(wall);
}

void testShape(Renderer& renderer) {
    Canvas canvas(renderer, 400, 150);
    const ModelId wall = renderer.addMesh(wallMesh(), "wall");
    Scene scene = plainScene();
    scene.instances = {at(wall, {0, 10, 0}, RED, 4)};
    Camera camera = squareCamera();
    const auto width = [&] {
        const Picture picture = canvas.draw(scene, camera);
        int count = 0;
        for (int x = 0; x < 400; x++) {
            count += isNear(pixelOf(picture, x, 75), pixelOf(RED), 1);
        }
        return std::pair(count, pixelOf(picture, 50, 75));
    };
    RenderSettings settings = exactSettings();
    const auto [filled, side] = width();
    settings.aspect_ratio = ORIGINAL_ASPECT;
    renderer.setSettings(settings);
    const auto [with_bars, bar] = width();
    expect(filled == 30 && with_bars == 30, "a wide window shows more, not wider things");
    expect(isNear(side, pixelOf(GREY), 1) && isNear(bar, {0, 0, 0}, 0), "4:3 has black bars");
    const auto areaIs = [](int width, int height, float aspect, const PictureArea& wanted) {
        const PictureArea area = pictureAreaIn(width, height, aspect);
        return area.left == wanted.left && area.top == wanted.top && area.width == wanted.width && area.height == wanted.height;
    };
    constexpr float WIDE = 64 / 27.0f;
    expect(areaIs(3440, 1440, WIDE, {0, 0, 3440, 1440}) && areaIs(2560, 1080, WIDE, {0, 0, 2560, 1080}) && areaIs(3840, 1600, WIDE, {0, 0, 3840, 1600}), "21:9 fills all screens that are called so");
    expect(areaIs(5120, 1440, 16 / 9.0f, {1280, 0, 2560, 1440}) && areaIs(2560, 1440, 32 / 9.0f, {0, 360, 2560, 720}), "other shapes have bars at the sides or above and below");
    settings.internal_resolution = 1;
    settings.texture_filter = TextureFilter::SHARP;
    renderer.setSettings(settings);
    const auto [low, low_bar] = width();
    expect(std::abs(low - 30) <= 1 && isNear(low_bar, {0, 0, 0}, 0), "the N64's resolution fills the same place");
    renderer.setSettings(exactSettings());
    renderer.remove(wall);
}

void testSkeleton(Renderer& renderer) {
    constexpr int SIZE = 100;  // a pixel is 0.2 m at 10 m
    Canvas canvas(renderer, SIZE, SIZE);
    // Two levels. The first has a second bone 3 m to the right of the first, the other is one big wall.
    Model model;
    model.levels.resize(2);
    const Mesh wall = wallMesh();
    for (DetailLevel& level : model.levels) {
        level.bones = {Bone{}};
        level.vertices = wall.vertices;
        level.indices = wall.indices;
        ModelPart part;
        part.index_count = 6;
        part.skin = SkinPicture::HEAD;
        level.parts = {part};
    }
    DetailLevel& best = model.levels[0];
    best.bones.push_back({0, {3, 0, 0}, {}, false});
    best.vertices.insert(best.vertices.end(), wall.vertices.begin(), wall.vertices.end());
    for (const std::uint32_t index : wall.indices) {
        best.indices.push_back(index + 4);
    }
    ModelPart torso;
    torso.bone = 1;
    torso.first_index = 6;
    torso.index_count = 6;
    torso.skin = SkinPicture::TORSO;
    best.parts.push_back(torso);
    for (Vertex& vertex : model.levels[1].vertices) {
        vertex.position.x *= 4;
        vertex.position.z *= 4;
    }
    const ModelOptions options = {[](const ModelPart& part) { return PartPicture{{}, part.skin == SkinPicture::HEAD ? 0 : 1}; }, {15}};
    const ModelId id = renderer.addModel(model, options, "skeleton");
    const TextureId red = renderer.addTexture(plainTexture(1, 1, {255, 0, 0, 255}), "red");
    const TextureId green = renderer.addTexture(plainTexture(1, 1, {0, 255, 0, 255}), "green");
    const TextureSetId skin = renderer.addTextureSet(std::array{red, green});
    const TextureSetId other_skin = renderer.addTextureSet(std::array{green, red});

    Scene scene = plainScene();
    scene.instances = {at(id, {0, 10, 0}, WHITE, 1)};
    scene.instances[0].textures = skin;
    const Picture at_rest = canvas.draw(scene, squareCamera());
    expect(isPixel(at_rest, 50, 50, pixelOf(RED)) && isPixel(at_rest, 65, 50, pixelOf(GREEN)) && isPixel(at_rest, 57, 50, pixelOf(GREY)),
           "a model at rest, with a skin");
    scene.instances[0].textures = other_skin;
    expect(isPixel(canvas.draw(scene, squareCamera()), 50, 50, pixelOf(GREEN)), "another skin");

    // Turned by a quarter, and the arm 2 m further out: up now. The third pose is the other level's bone.
    const float quarter = std::sqrt(0.5f);
    scene.poses = {{{}, {0, -quarter, 0, quarter}}, {{5, 0, 0}, {}}, {{}, {}}};
    scene.instances[0].textures = skin;
    scene.instances[0].first_pose = 0;
    const Picture posed = canvas.draw(scene, squareCamera());
    expect(isPixel(posed, 50, 50, pixelOf(RED)) && isPixel(posed, 50, 25, pixelOf(GREEN)) && isPixel(posed, 65, 50, pixelOf(GREY)),
           "bones move what hangs on them");
    // Only the arm is in view: the sphere for leaving things out must follow the pose.
    scene.poses[1].position = {40, 0, 0};
    Camera up = squareCamera();
    up.eye = {0, 0, 40};
    scene.instances[0].level = 0;
    expect(isPixel(canvas.draw(scene, up), 50, 50, pixelOf(GREEN)), "a long arm is seen without the body");

    scene.instances[0].level = Instance::BY_DISTANCE;
    scene.instances[0].position.y = 16;
    scene.poses[1].position = {3, 0, 0};
    expect(isPixel(canvas.draw(scene, squareCamera()), 45, 45, pixelOf(RED)), "far away the simpler level is used");
    scene.instances[0].position.y = 10;
    scene.instances[0].level = 1;
    scene.poses = {{{0, 0, 3}, {}}};
    const Picture simple = canvas.draw(scene, squareCamera());
    expect(isPixel(simple, 45, 35, pixelOf(RED)) && isPixel(simple, 50, 50, pixelOf(GREY)), "a level by number, with only its poses");
    renderer.remove(id);
    renderer.remove(skin);
    renderer.remove(other_skin);
    renderer.remove(red);
    renderer.remove(green);
}

void testFacing(Renderer& renderer) {
    Canvas canvas(renderer, 100, 50);
    // A tree is flat, and looks along its x axis.
    Mesh tree = wallMesh();
    for (Vertex& vertex : tree.vertices) {
        vertex.position = {0, vertex.position.x, vertex.position.z};
    }
    const ModelId id = renderer.addMesh(tree, "tree");
    Scene scene = plainScene();
    scene.instances = {at(id, {100, 200, 0}, RED, 4)};
    scene.instances[0].faces_eye = true;
    std::vector<View> views;
    for (const bool is_right : {false, true}) {
        Camera camera = squareCamera();
        camera.eye = is_right ? Vec3d{110, 200, 0} : Vec3d{94, 192, 0};
        lookAt(camera, {100, 200, 0});
        views.push_back({&scene, nullptr, camera, is_right ? 0.5f : 0.0f, 0, is_right ? 1.0f : 0.5f, 1});
    }
    const Picture picture = canvas.draw(views);
    bool is_right = true;
    for (const int middle : {25, 75}) {
        is_right &= isPixel(picture, middle - 4, 25, pixelOf(RED)) && isPixel(picture, middle + 3, 25, pixelOf(RED)) &&
                    isPixel(picture, middle - 6, 25, pixelOf(GREY)) && isPixel(picture, middle + 6, 25, pixelOf(GREY));
    }
    expect(is_right, "a flat tree faces both cameras at once");
    renderer.remove(id);
}

// A lamp 10 m over the ground, and a plate halfway down.
void testLampShadows(Renderer& renderer) {
    constexpr int SIZE = 960;
    constexpr double METRE = SIZE / 2 / 30.0;  // on the ground, as the camera is 30 m above it
    Canvas canvas(renderer, SIZE, SIZE);
    const auto flatMesh = [](float half) {
        Mesh mesh = wallMesh();
        for (Vertex& vertex : mesh.vertices) {
            vertex.position = {vertex.position.x * 2 * half, vertex.position.z * 2 * half, 0};
            vertex.normal = {0, 0, 1};
        }
        return mesh;
    };
    const ModelId floor = renderer.addMesh(flatMesh(20), "floor"), plate = renderer.addMesh(flatMesh(1), "plate");
    RenderSettings settings = exactSettings();
    settings.has_shadows = true;
    renderer.setSettings(settings);
    Camera camera = squareCamera();
    camera.eye = {500, 300, 30};
    camera.forward = {0, 0, -1};
    camera.up = {0, 1, 0};
    Light lamp;
    lamp.position = {500, 300, 10};
    lamp.direction = {0, 0, -1};
    lamp.angle = 50;
    lamp.pool = {.ahead = 0, .half_width = 9, .half_length = 9, .strength = 0.6f, .height = 10};
    const auto draw = [&](std::vector<Vec3d> plates, std::vector<Light> lamps) {
        Scene scene = plainScene();
        scene.sunlight.direct = {0, 0, 0, 1};
        scene.sunlight.around = {0.2f, 0.2f, 0.2f, 1};
        scene.instances = {at(floor, {500, 300, 0}, WHITE)};
        for (const Vec3d& place : plates) {
            scene.instances.push_back(at(plate, place, WHITE));
        }
        scene.lights = std::move(lamps);
        return canvas.draw(scene, camera);
    };
    const auto brightness = [&](const Picture& picture, double x, double y) { return pixelOf(picture, SIZE / 2 + static_cast<int>(x * METRE), SIZE / 2 - static_cast<int>(y * METRE))[0]; };
    const Picture free = draw({}, {lamp}), dark = draw({}, {}), shaded = draw({{500, 300, 5}}, {lamp});
    expect(brightness(free, 1.6, 0) > brightness(dark, 1.6, 0) + 40, "the lamp lights the ground");
    bool is_shaded = true, is_lit = true;
    for (const auto& [x, y] : {std::pair{1.7, 0.0}, {-1.7, 0.0}, {0.0, 1.7}, {0.0, -1.7}, {1.7, 1.7}}) {
        is_shaded &= brightness(shaded, x, y) == brightness(dark, x, y);
        is_lit &= brightness(shaded, x * 1.4, y * 1.4) == brightness(free, x * 1.4, y * 1.4);
    }
    expect(is_shaded, "a plate halfway down throws a shadow of twice its size");
    expect(is_lit, "and none beside it");
    expect(brightness(draw({{500, 300, 9.5}}, {lamp}), 4, 0) == brightness(free, 4, 0), "what a lamp is on throws no shadow in its light");
    // More lamps than there are parts of the map: those far away go without, and nothing breaks.
    std::vector<Light> many;
    for (int i = 0; i < 64; i++) {
        many.push_back(lamp);
        many.back().position.x += i * 0.05;
        many.back().pool.strength = 0.01f;
    }
    draw({{500, 300, 5}}, many);
    settings.has_shadows = false;
    renderer.setSettings(settings);
    const Picture switched_off = draw({{500, 300, 5}}, {lamp});
    expect(brightness(switched_off, 1.7, 0) == brightness(switched_off, -1.7, 0) && brightness(switched_off, 1.7, 0) > brightness(shaded, 1.7, 0), "without shadows there is none");
    renderer.setSettings(exactSettings());
    renderer.remove(floor);
    renderer.remove(plate);
}

void testSprites(Renderer& renderer) {
    Canvas canvas(renderer, 240, 240);
    const ModelId wall = renderer.addMesh(wallMesh(), "wall");
    const TextureId halves = renderer.addTexture(plainTexture(2, 1, {0, 0, 0, 255, 255, 255, 255, 255}), "halves");
    RenderSettings settings = exactSettings();
    settings.texture_filter = TextureFilter::SHARP;
    renderer.setSettings(settings);
    Scene scene = plainScene();
    Sprite sprite;
    sprite.texture = halves;
    sprite.unit = SpriteUnit::SCREEN;
    sprite.width = 20;
    sprite.height = 10;
    sprite.colors = PictureColors::TWO_COLORS;
    sprite.color = RED;
    sprite.second_color = BLUE;
    bool is_right = true;
    for (const double distance : {5.0, 500.0}) {
        sprite.position = {0, distance, 0};
        scene.sprites = {sprite};
        const Picture picture = canvas.draw(scene, squareCamera());
        is_right &= isPixel(picture, 111, 120, pixelOf(BLUE)) && isPixel(picture, 128, 120, pixelOf(RED)) && isPixel(picture, 108, 120, pixelOf(GREY)) &&
                    isPixel(picture, 131, 120, pixelOf(GREY)) && isPixel(picture, 120, 116, pixelOf(RED)) && isPixel(picture, 120, 113, pixelOf(GREY));
    }
    expect(is_right, "a sprite in screen pixels has the same size at any distance");

    sprite.unit = SpriteUnit::METRES;
    sprite.position = {0, 20, 0};
    sprite.width = 4;
    sprite.height = 2;
    sprite.mirror_x = true;
    scene.sprites = {sprite};
    const Picture picture = canvas.draw(scene, squareCamera());
    expect(isPixel(picture, 110, 120, pixelOf(RED)) && isPixel(picture, 130, 120, pixelOf(BLUE)) && isPixel(picture, 106, 120, pixelOf(GREY)),
           "one in metres, mirrored");

    scene.instances = {at(wall, {0, 10, 0}, GREEN, 5)};
    expect(isPixel(canvas.draw(scene, squareCamera()), 110, 120, pixelOf(GREEN)), "it is hidden by what is nearer");
    scene.sprites[0].hidden_by_nearer = false;
    expect(isPixel(canvas.draw(scene, squareCamera()), 110, 120, pixelOf(RED)), "or seen through everything");
    renderer.setSettings(exactSettings());
    renderer.remove(wall);
    renderer.remove(halves);
}

void testPanorama(Renderer& renderer) {
    Canvas canvas(renderer, 320, 240);
    std::vector<TextureId> strips;
    for (int i = 0; i < 16; i++) {
        const auto shade = static_cast<std::uint8_t>(i * 16);
        Texture strip = plainTexture(1, 1, {shade, 255, 0, 255});
        strip.repeats = false;
        strips.push_back(renderer.addTexture(strip, "strip"));
    }
    Scene scene = plainScene();
    scene.background.panorama.strips = renderer.addTextureSet(strips);
    // From a scene of the original: heading 162 degrees, looking 10.35 degrees down. Its first sprite is
    // strip 0 with its middle at 53, -15, and four more follow at distances of 80.
    Camera camera;
    camera.far_limit = 0;
    camera.eye = {2205.11523, 3108.76172, 33.0295677};
    lookAt(camera, {2194.01343, 3112.36646, 30.8977928});
    const Picture picture = canvas.draw(scene, camera);
    const auto strip = [&](int x) { return pixelOf(picture, x, 40)[0] / 16; };
    expect(strip(5) == 15 && strip(53) == 0 && strip(133) == 1 && strip(213) == 2 && strip(293) == 3, "the sky's strips are where the original has them");
    expect(isPixel(picture, 100, 80, {pixelOf(picture, 100, 40)[0], 255, 0}) && isPixel(picture, 100, 90, pixelOf(GREY)), "and at its height");

    // The right half of a sky twice as wide, of a camera that looks one strip further to the left.
    const Picture part = canvas.draw({View{.scene = &scene, .camera = camera, .sky = SkyPart{162 + 22.5f, 0, 2, 0.5f, 1}}});
    const auto partStrip = [&](int x) { return pixelOf(part, x, 100)[0] / 16; };
    // Its middle, where this view begins, is what the first camera has one strip to the left of its own middle.
    expect(partStrip(5) == strip(85) && partStrip(100) == strip(180) && partStrip(200) == strip(280), "a view can show a part of another camera's sky");

    // However far away something is, it hides the sky.
    const ModelId wall = renderer.addMesh(wallMesh(), "wall");
    Camera level = camera;
    level.forward = {0, 1, 0};
    scene.instances = {at(wall, {camera.eye.x, camera.eye.y + 5'000'000, camera.eye.z}, RED, 2'000'000)};
    const Picture far_away = canvas.draw(scene, level);
    expect(isPixel(far_away, 160, 100, pixelOf(RED)) && pixelOf(far_away, 160, 20)[1] == 255, "it is behind a wall 5000 km away");
    renderer.remove(wall);
    for (const TextureId id : strips) {
        renderer.remove(id);
    }
    renderer.remove(scene.background.panorama.strips);
}

void testOverlay(Renderer& renderer) {
    Canvas canvas(renderer, 640, 480);  // two pixels for each unit
    const TextureId letters = renderer.addTexture(plainTexture(2, 1, {255, 255, 255, 255, 255, 255, 255, 0}, DrawMode::CUT_OUT), "letters");
    RenderSettings settings = exactSettings();
    settings.texture_filter = TextureFilter::SHARP;
    renderer.setSettings(settings);
    BitmapFont font;
    font.letters[U'A'] = {letters, 0, 0, 0.5f, 1, 8, 10, 1, 2, 10};
    font.letters[U'\u00c4'] = {letters, 0, 0, 0.5f, 1, 4, 10, 0, 2, 5};
    font.letters[U'?'] = {letters, 0.5f, 0, 1, 1, 8, 10, 0, 0, 7};
    Overlay overlay;
    overlay.addRectangle(10, 20, 30, 40, RED);
    overlay.clipTo(0, 0, 160, 240);
    overlay.addRectangle(150, 100, 50, 10, GREEN);
    overlay.clipToAll();
    overlay.addText(font, "A\u00c4\nA", 100, 200, 1, BLUE);
    const Picture picture = canvas.draw({}, &overlay);
    const Pixel black = {0, 0, 0};
    expect(isPixel(picture, 20, 40, pixelOf(RED)) && isPixel(picture, 79, 119, pixelOf(RED)) && isPixel(picture, 19, 40, black) && isPixel(picture, 80, 119, black),
           "a rectangle of the overlay is exactly in its place");
    expect(isPixel(picture, 319, 210, pixelOf(GREEN)) && isPixel(picture, 320, 210, black), "the clip rectangle cuts it off");
    expect(isPixel(picture, 210, 410, pixelOf(BLUE)) && isPixel(picture, 222, 410, pixelOf(BLUE)) && isPixel(picture, 229, 410, black) &&
               isPixel(picture, 210, 440, pixelOf(BLUE)) && isPixel(picture, 222, 440, black),
           "text, with an umlaut and a second line");
    expect(textWidth(font, "A\u00c4\nA\u20ac", 2) == 34, "the width of text, with a letter that isn't there");
    renderer.setSettings(exactSettings());
    renderer.remove(letters);
}

void testAnimation(Renderer& renderer) {
    Canvas canvas(renderer, 8, 8);
    Texture texture = plainTexture(1, 1, {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255});
    texture.frame_count = 3;
    texture.frame_seconds = 0.1f;
    const TextureId id = renderer.addTexture(texture, "lights");
    const ModelId wall = renderer.addMesh(wallMesh(id), "wall");
    Scene scene = plainScene();
    scene.instances = {at(wall, {0, 2, 0}, WHITE, 10)};
    const Rgba wanted[4] = {RED, GREEN, BLUE, RED};
    bool is_right = true;
    for (int i = 0; i < 4; i++) {
        scene.seconds = i * 0.1 + 0.05;
        is_right &= isPixel(canvas.draw(scene, squareCamera()), 4, 4, pixelOf(wanted[i]));
    }
    expect(is_right, "an animated texture shows its pictures in turn");
    scene.instances[0].textures_stand_still = true;
    scene.seconds = 0.15;
    expect(isPixel(canvas.draw(scene, squareCamera()), 4, 4, pixelOf(RED)), "or only the first one, if it shall stand still");
    renderer.remove(wall);
    renderer.remove(id);
}

void testGrowth(Renderer& renderer) {
    constexpr int SIDE = 317;  // 100489 instances
    Canvas canvas(renderer, SIDE * 2, SIDE * 2);
    const ModelId wall = renderer.addMesh(wallMesh(), "wall");
    Scene scene = plainScene();
    const auto colorOf = [](int i) { return Rgba{static_cast<float>(i % 7) / 7, static_cast<float>(i % 11) / 11, static_cast<float>(i % 13) / 13, 1}; };
    const auto placeOf = [&](int i) {
        const double step = 2.0 / SIDE;
        return Vec3d{(i % SIDE + 0.5) * step * 10 - 10, 10, 10 - (i / SIDE + 0.5) * step * 10};
    };
    for (int i = 0; i < SIDE * SIDE; i++) {
        scene.instances.push_back(at(wall, placeOf(i), colorOf(i), 0.07f));
    }
    const auto isRight = [&](const Picture& picture, auto color_of) {
        int wrong = 0;
        for (int i = 0; i < SIDE * SIDE; i++) {
            wrong += !isNear(pixelOf(picture, i % SIDE * 2 + 1, i / SIDE * 2 + 1), pixelOf(color_of(i)), 1);
        }
        return wrong == 0;
    };
    expect(isRight(canvas.draw(scene, squareCamera()), colorOf), "100489 instances, each in its place and color");
    std::printf("      %.1f ms on the CPU\n", renderer.stats().cpu_ms);

    scene.instances.clear();
    for (int i = 0; i < SIDE * SIDE; i++) {
        Sprite sprite;
        sprite.position = placeOf(i);
        sprite.width = sprite.height = 0.07f;
        sprite.color = colorOf(i);
        scene.sprites.push_back(sprite);
    }
    expect(isRight(canvas.draw(scene, squareCamera()), colorOf), "100489 sprites");
    std::printf("      %.1f ms on the CPU\n", renderer.stats().cpu_ms);
    scene.sprites.clear();

    // Each with a mesh and a texture of its own. The numbers of the first ones must stay right.
    constexpr int COUNT = 20'000;
    std::vector<TextureId> textures;
    std::vector<ModelId> models;
    const auto textureColor = [](int i) { return Rgba{static_cast<float>(i & 255) / 255, static_cast<float>(i >> 8) / 255, 1, 1}; };
    for (int i = 0; i < COUNT; i++) {
        textures.push_back(renderer.addTexture(plainTexture(1, 1, {static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i >> 8), 255, 255}), "one of many"));
        models.push_back(renderer.addMesh(wallMesh(textures.back()), "one of many"));
        scene.instances.push_back(at(models.back(), placeOf(i), WHITE, 0.07f));
    }
    const Picture many = canvas.draw(scene, squareCamera());
    int wrong = 0;
    for (int i = 0; i < COUNT; i++) {
        wrong += !isNear(pixelOf(many, i % SIDE * 2 + 1, i / SIDE * 2 + 1), pixelOf(textureColor(i)), 0);
    }
    expect(wrong == 0, "20000 textures on 20000 meshes");
    std::printf("      %.1f ms on the CPU, %.0f MB on the card\n", renderer.stats().cpu_ms, static_cast<double>(renderer.stats().memory_used) / 1e6);
    for (int i = 0; i < COUNT; i++) {
        renderer.remove(textures[i]);
        renderer.remove(models[i]);
    }
    renderer.remove(wall);
}

void testFreeing(Renderer& renderer) {
    Canvas canvas(renderer, 64, 64);
    renderer.waitUntilIdle();
    const Texture texture = plainTexture(64, 64, randomPixels(64 * 64, 5));
    std::uint64_t first_use = 0;
    bool is_right = true;
    for (int i = 0; i < 400; i++) {
        const auto shade = static_cast<std::uint8_t>(i);
        const TextureId plain = renderer.addTexture(plainTexture(1, 1, {shade, 255, 0, 255}), "short-lived");
        const TextureId noise = renderer.addTexture(texture, "short-lived");
        const ModelId wall = renderer.addMesh(wallMesh(plain), "short-lived");
        const ModelId behind = renderer.addMesh(wallMesh(noise), "short-lived");
        Scene scene = plainScene();
        scene.instances = {at(wall, {0, 2, 0}, WHITE, 2), at(behind, {0, 3, 0}, WHITE, 5)};
        const View view = {&scene, nullptr, squareCamera()};
        const Frame frame = {{}, canvas.id(), {view}, nullptr};
        is_right &= renderer.draw({&frame, 1}) == DrawResult::DRAWN;
        // The card is still drawing with them.
        renderer.remove(wall);
        renderer.remove(behind);
        renderer.remove(plain);
        renderer.remove(noise);
        if (i % 50 == 49) {
            is_right &= isPixel(renderer.readImage(canvas.id()), 32, 32, {shade, 255, 0});
            renderer.waitUntilIdle();
            const Frame empty = {{}, canvas.id(), {}, nullptr};
            renderer.draw({&empty, 1});
            first_use = first_use == 0 ? renderer.stats().memory_used : first_use;
        }
    }
    expect(is_right, "things can be removed while the card still draws them");
    expect(renderer.stats().memory_used <= first_use, "and their memory is used again");
}

void testMistakes(Renderer& renderer, LogWatch& log) {
    Canvas canvas(renderer, 16, 16);
    log.takeProblems();
    std::printf("      now some mistakes on purpose:\n");
    const TextureId texture = renderer.addTexture(plainTexture(4, 4, {1, 2, 3}), "too short");
    Mesh broken = wallMesh();
    broken.indices[3] = 99;
    const ModelId mesh = renderer.addMesh(broken, "broken");
    const ModelId wall = renderer.addMesh(wallMesh(), "wall");
    renderer.remove(wall);
    Scene scene = plainScene();
    scene.instances = {at(wall, {0, 2, 0}, WHITE, 10)};
    const Picture picture = canvas.draw(scene, squareCamera());
    expect(!texture && !mesh && isPixel(picture, 8, 8, pixelOf(GREY)) && log.takeProblems() == 3, "damaged or missing things are logged and left out");
}

// A PC without Vulkan, and one without a card that will do, must get a reason and not a crash.
void testWithoutVulkan(LogWatch& log) {
    std::printf("      now without Vulkan, on purpose:\n");
    SDL_SetHint(SDL_HINT_VULKAN_LIBRARY, "there_is_no_vulkan_here.dll");
    const RendererStart no_library = Renderer::create({});
    expect(!no_library.renderer && no_library.problem_key == "render.no_vulkan" && !no_library.reason.empty(), "without Vulkan it says so");
    SDL_ResetHint(SDL_HINT_VULKAN_LIBRARY);
    // Vulkan's loader then finds no card at all.
    SDL_setenv_unsafe("VK_LOADER_DRIVERS_DISABLE", "*", 1);
    const RendererStart no_card = Renderer::create({});
    expect(!no_card.renderer && !no_card.problem_key.empty(), "without a card too");
    SDL_unsetenv_unsafe("VK_LOADER_DRIVERS_DISABLE");
    log.takeProblems();
}

}  // namespace

int main() {
    LogWatch log;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return 1;
    }
    testWithoutVulkan(log);
    const std::unique_ptr<Renderer> renderer = startRenderer();
    renderer->setSettings(exactSettings());
    testTriangles(*renderer);
    testDepth(*renderer);
    testFarFromOrigin(*renderer);
    testDecals(*renderer);
    testFog(*renderer);
    testFilter(*renderer);
    testAlpha(*renderer);
    testSplitScreen(*renderer);
    testShape(*renderer);
    testSkeleton(*renderer);
    testFacing(*renderer);
    testLampShadows(*renderer);
    testSprites(*renderer);
    testPanorama(*renderer);
    testOverlay(*renderer);
    testAnimation(*renderer);
    testGrowth(*renderer);
    testFreeing(*renderer);
    const int validation_messages = renderer->stats().validation_messages;
    expect(log.problems() == 0 && validation_messages == 0, "no warning, no error and nothing from Vulkan's validation");
    testMistakes(*renderer, log);
    expect(renderer->stats().validation_messages == 0, "nor after those");
    return finishTest("render_image_test");
}
