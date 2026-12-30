// Draws the whole world of the player's ROM without a limit: nothing may flicker, shake or be cut off,
// however far away it is. Also measures how long it takes. render_world_test [ROM [FOLDER for pictures]]
#include <algorithm>
#include <chrono>

#include "real_assets.hpp"
#include "render_test_tools.hpp"

#ifndef TEST_ROM
#define TEST_ROM ""
#endif

namespace {

constexpr int WIDTH = 960;
constexpr int HEIGHT = 540;
constexpr int FINER = 4;  // the pictures to compare with are drawn this much larger, with 8 samples a pixel
constexpr int FRAMES = 64;

constexpr int VISIBLE_CHANGE = 24;  // of 255

struct Place {
    const char* name;
    Vec3d eye;
    Vec3d target;
    Vec3d step;  // how far the camera moves with each frame
};

Camera cameraAt(const Place& place, double steps) {
    Camera camera;
    camera.stretch = 1;
    camera.far_limit = 900;
    const Vec3d moved = {place.step.x * steps, place.step.y * steps, place.step.z * steps};
    camera.eye = {place.eye.x + moved.x, place.eye.y + moved.y, place.eye.z + moved.z};
    // The target moves less, so it also turns.
    lookAt(camera, {place.target.x + moved.x / 2, place.target.y + moved.y / 2, place.target.z + moved.z / 2});
    return camera;
}

Picture averaged(const Picture& large) {
    Picture small = {large.width / FINER, large.height / FINER, {}};
    small.pixels.resize(std::size_t(4) * small.width * small.height);
    for (int y = 0; y < small.height; y++) {
        for (int x = 0; x < small.width; x++) {
            for (int c = 0; c < 4; c++) {
                int sum = 0;
                for (int i = 0; i < FINER * FINER; i++) {
                    sum += large.pixels[(std::size_t(y * FINER + i / FINER) * large.width + x * FINER + i % FINER) * 4 + c];
                }
                small.pixels[(std::size_t(y) * small.width + x) * 4 + c] = static_cast<std::uint8_t>((sum + FINER * FINER / 2) / (FINER * FINER));
            }
        }
    }
    return small;
}

int brightness(const Picture& picture, std::size_t pixel) {
    const std::uint8_t* const p = &picture.pixels[pixel * 4];
    return (p[0] * 2 + p[1] * 5 + p[2]) / 8;
}

// How many of a million pixels go up and down again, or down and up, within three frames.
double shimmer(const std::vector<Picture>& frames) {
    std::uint64_t count = 0;
    const std::size_t pixels = frames[0].pixels.size() / 4;
    for (std::size_t i = 1; i + 1 < frames.size(); i++) {
        for (std::size_t pixel = 0; pixel < pixels; pixel++) {
            const int before = brightness(frames[i], pixel) - brightness(frames[i - 1], pixel);
            const int after = brightness(frames[i + 1], pixel) - brightness(frames[i], pixel);
            count += before * after < 0 && std::min(std::abs(before), std::abs(after)) > VISIBLE_CHANGE;
        }
    }
    return static_cast<double>(count) * 1e6 / static_cast<double>(pixels) / static_cast<double>(frames.size() - 2);
}

// The ground's height at its corner nearest to a place. Good enough to put a camera above it.
float groundHeight(const WorldMap& world, double x, double y) {
    float height = 0;
    float nearest = 1e9f;
    for (const WorldCell& cell : world.cells) {
        for (const Vertex& vertex : cell.mesh.vertices) {
            const auto away = static_cast<float>(std::hypot(cell.middle.x + vertex.position.x - x, cell.middle.y + vertex.position.y - y));
            if (away < nearest) {
                nearest = away;
                height = cell.middle.z + vertex.position.z;
            }
        }
    }
    return height;
}

// Watches pixels while the camera moves on by tiny steps. An edge that passes changes them in one
// direction. What goes back was decided by a rounding error.
class PixelWatch {
public:
    explicit PixelWatch(Picture first) : m_last(std::move(first)), m_direction(m_last.pixels.size() / 4), m_goes_back(m_direction.size()) {}

    void add(Picture next) {
        for (std::size_t pixel = 0; pixel < m_direction.size(); pixel++) {
            const int change = brightness(next, pixel) - brightness(m_last, pixel);
            if (std::abs(change) > VISIBLE_CHANGE) {
                const int direction = change > 0 ? 1 : -1;
                m_goes_back[pixel] |= m_direction[pixel] == -direction;
                m_direction[pixel] = direction;
            }
        }
        m_last = std::move(next);
    }
    int changed() const { return static_cast<int>(std::ranges::count_if(m_direction, [](int d) { return d != 0; })); }
    int wentBack() const { return static_cast<int>(std::ranges::count(m_goes_back, 1)); }

private:
    Picture m_last;
    std::vector<int> m_direction;
    std::vector<int> m_goes_back;
};

class WorldTest {
public:
    WorldTest(Renderer& renderer, Scene& scene, std::string folder) : m_renderer(renderer), m_scene(scene), m_folder(std::move(folder)) {}

    // Nothing in the picture moves by a visible amount for a millimetre. What changes all the same was
    // decided by a rounding error: two surfaces that fight, or something that shakes.
    void testSteady(Place place, int samples) {
        const double length = std::hypot(place.step.x, place.step.y, place.step.z);
        place.step = {place.step.x / length * 0.001, place.step.y / length * 0.001, place.step.z / length * 0.001};
        setSamples(samples);
        Canvas canvas(m_renderer, WIDTH, HEIGHT);
        PixelWatch watch(canvas.draw(m_scene, cameraAt(place, 0)));
        for (int i = 1; i < FRAMES; i++) {
            watch.add(canvas.draw(m_scene, cameraAt(place, i)));
        }
        std::printf("      %-10s %d steps of 1 mm, %d samples: of %d pixels %d change, %d go back again\n", place.name, FRAMES, samples,
                    WIDTH * HEIGHT, watch.changed(), watch.wentBack());
        // Cards move corners to the nearest 1/256 of a pixel, each at another step. So a pixel whose middle
        // is as near as that to a long edge may change a few times, on a few places along the outlines.
        // Fighting surfaces would be whole areas, and as many with anti-aliasing.
        expect(watch.wentBack() <= WIDTH * HEIGHT / (samples > 0 ? 100'000 : 10'000), "no surfaces fight and nothing shakes");
    }

    // The same in short for many places: how many pixels of a million go back.
    double unsteadyAt(const Place& place) {
        constexpr int STEPS = 16;
        Canvas& canvas = *m_canvas;
        PixelWatch watch(canvas.draw(m_scene, cameraAt(place, 0)));
        for (int i = 1; i < STEPS; i++) {
            watch.add(canvas.draw(m_scene, cameraAt(place, i)));
        }
        return watch.wentBack() * 1e6 / (WIDTH * HEIGHT);
    }

    void testAllRoads(const Assets& assets) {
        setSamples(4);
        m_canvas = std::make_unique<Canvas>(m_renderer, WIDTH, HEIGHT);
        double worst = 0;
        double sum = 0;
        int count = 0;
        std::string worst_name;
        for (const auto& [id, track] : assets.tracks) {
            for (const TrackPlace& at : {track.start, track.finish}) {
                const double height = groundHeight(assets.world, at.x, at.y);
                const Vec3d ahead = {std::cos(at.heading), std::sin(at.heading), 0};
                const Place place = {"", {at.x, at.y, height + 3}, {at.x + ahead.x * 100, at.y + ahead.y * 100, height + 2}, {ahead.x * 0.001, ahead.y * 0.001, 0}};
                const double unsteady = unsteadyAt(place);
                sum += unsteady;
                count++;
                if (unsteady > 20) {
                    std::printf("      %s, %s: %.0f of a million pixels\n", id.text().c_str(), &at == &track.start ? "start" : "finish", unsteady);
                }
                if (unsteady > worst) {
                    worst = unsteady;
                    worst_name = id.text();
                }
            }
        }
        m_canvas.reset();
        std::printf("      %d places on roads: %.1f pixels of a million go back, at worst %.0f (%s)\n", count, sum / count, worst, worst_name.c_str());
        expect(worst < 20, "nothing fights or shakes at the start and finish of any track");
    }

    void testShimmer(const Place& place) {
        struct Way {
            const char* name;
            int samples;
            bool smooth_distance;
        };
        std::vector<Picture> exact;
        {
            setSamples(8);
            Canvas canvas(m_renderer, WIDTH * FINER, HEIGHT * FINER);
            for (int i = 0; i < FRAMES; i++) {
                exact.push_back(averaged(canvas.draw(m_scene, cameraAt(place, i))));
            }
        }
        save(exact[0], place, "exact");
        const double exact_shimmer = shimmer(exact);
        std::printf("      %-10s pixels of a million that go up and down again, each frame: %.0f if drawn with %d samples\n", place.name,
                    exact_shimmer, FINER * FINER * 8);
        double worst = 0;
        double best = 0;
        for (const Way& way : {Way{"no smoothing at all", 0, false}, Way{"4 samples", 4, false}, Way{"4 samples, smooth distance", 4, true},
                               Way{"8 samples, smooth distance", 8, true}}) {
            setSamples(way.samples, way.smooth_distance);
            Canvas canvas(m_renderer, WIDTH, HEIGHT);
            std::vector<Picture> frames;
            double difference = 0;
            for (int i = 0; i < FRAMES; i++) {
                frames.push_back(canvas.draw(m_scene, cameraAt(place, i)));
                for (std::size_t pixel = 0; pixel < frames[0].pixels.size() / 4; pixel++) {
                    difference += std::abs(brightness(frames.back(), pixel) - brightness(exact[i], pixel));
                }
            }
            const double shimmers = shimmer(frames);
            std::printf("      %-10s   %-28s %6.0f   mean difference from the exact picture %.2f of 255\n", place.name, way.name, shimmers,
                        difference / FRAMES / WIDTH / HEIGHT);
            save(frames[0], place, way.samples == 0 ? "rough" : way.smooth_distance ? "smooth" : "samples");
            worst = way.samples == 0 ? shimmers : worst;
            best = way.samples == 4 && way.smooth_distance ? shimmers : best;
        }
        expect(best < 100 || best < worst / 5, "with the normal settings little shimmers");
    }

    // From so high that all of it must be in the picture, right up to the other side.
    void testNothingCut(double half_size, std::uint64_t all_draws) {
        setSamples(4);
        Camera camera;
        camera.stretch = 1;
        camera.eye = {0, 0, half_size * 4};
        camera.forward = {0, 0, -1};
        camera.up = {0, 1, 0};
        Canvas canvas(m_renderer, 1000, 1000);
        const Picture picture = canvas.draw(m_scene, camera);
        const std::uint64_t drawn = m_renderer.stats().instances_drawn;
        std::printf("      %zu things, drawn as %llu of %llu\n", m_scene.instances.size(), static_cast<unsigned long long>(drawn),
                    static_cast<unsigned long long>(all_draws));
        expect(drawn == all_draws, "from high above, all of the world is there");
        if (!m_folder.empty()) {
            savePicture(picture, m_folder + "/world_from_above.ppm");
        }
    }

    void measure(const Place& place, DrawDistance distance, const char* name) {
        for (const auto& [width, height] : {std::pair{1920, 1080}, {3840, 2160}}) {
            for (const int view_count : {1, 2, 4}) {
                setSamples(4);
                RenderSettings settings = m_renderer.settings();
                settings.draw_distance = distance;
                m_renderer.setSettings(settings);
                const ImageId image = m_renderer.addImage(width, height);
                std::vector<double> cpu;
                std::vector<double> gpu;
                for (int i = 0; i < 60; i++) {
                    std::vector<View> views;
                    for (int v = 0; v < view_count; v++) {
                        const float left = view_count == 4 ? static_cast<float>(v % 2) / 2 : 0;
                        const float top = view_count == 4 ? static_cast<float>(v / 2) / 2 : static_cast<float>(v) / static_cast<float>(view_count);
                        views.push_back({&m_scene, nullptr, cameraAt(place, i + v * 40), left, top, left + (view_count == 4 ? 0.5f : 1.0f),
                                         top + (view_count == 1 ? 1.0f : 0.5f)});
                    }
                    const Frame frame = {{}, image, views, nullptr};
                    m_renderer.draw({&frame, 1});
                    if (i >= 10) {
                        cpu.push_back(m_renderer.stats().cpu_ms);
                        double sum = 0;
                        for (const RenderStats::Pass& pass : m_renderer.stats().passes) {
                            sum += pass.gpu_ms;
                        }
                        gpu.push_back(sum);
                    }
                }
                std::ranges::sort(cpu);
                std::ranges::sort(gpu);
                const RenderStats& stats = m_renderer.stats();
                std::printf("      %-26s %dx%d, %d view(s): CPU %5.2f ms, GPU %5.2f ms, %6llu things, %7llu triangles, %4.0f MB\n", name, width, height,
                            view_count, cpu[cpu.size() / 2], gpu[gpu.size() / 2], static_cast<unsigned long long>(stats.instances_drawn),
                            static_cast<unsigned long long>(stats.triangles_drawn), static_cast<double>(stats.memory_used) / 1e6);
                m_renderer.remove(image);
            }
        }
    }

private:
    void setSamples(int samples, bool smooth_distance = true) {
        RenderSettings settings;
        settings.anti_aliasing = samples;
        settings.smooth_distance = smooth_distance;
        settings.aspect_ratio = FILLS_WINDOW;
        settings.draw_distance = DrawDistance::NO_LIMIT;
        m_renderer.setSettings(settings);
    }
    void save(const Picture& picture, const Place& place, const char* what) const {
        if (!m_folder.empty()) {
            savePicture(picture, std::format("{}/far_{}_{}.ppm", m_folder, place.name, what));
        }
    }

    Renderer& m_renderer;
    Scene& m_scene;
    std::string m_folder;
    std::unique_ptr<Canvas> m_canvas;
};

// The renderer counts something twice if it is partly see-through.
std::uint64_t countDraws(const Assets& assets) {
    const auto count = [&](const auto& parts) {
        bool is_solid = false;
        bool is_see_through = false;
        for (const auto& part : parts) {
            const Texture* const texture = assets.textures.find(part.texture);
            const bool shines_through = texture != nullptr && texture->draw_mode == DrawMode::SEE_THROUGH;
            is_see_through |= shines_through;
            is_solid |= !shines_through;
        }
        return is_solid + is_see_through;
    };
    std::uint64_t sum = 0;
    for (const WorldCell& cell : assets.world.cells) {
        sum += cell.exists ? count(cell.mesh.parts) : 0;
        for (const SceneryItem& item : cell.scenery) {
            sum += item.is_here ? count(assets.models.find(item.model)->levels.back().parts) : 0;
        }
    }
    return sum;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string rom_path = argc > 1 ? argv[1] : TEST_ROM;
    if (rom_path.empty()) {
        std::printf("skipped: no ROM\n");
        return 0;
    }
    LogWatch log;
    const std::optional<Assets> assets = loadAssets(readWholeFile(rom_path));
    if (!assets) {
        std::printf("this isn't the right ROM\n");
        return 1;
    }
    const std::unique_ptr<Renderer> renderer = startRenderer();
    const auto start = std::chrono::steady_clock::now();
    const UploadedAssets uploaded = uploadAssets(*renderer, *assets);
    renderer->waitUntilIdle();
    std::printf("      all assets given to the card in %.0f ms\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    Scene scene = worldScene(*assets, uploaded);
    scene.fog.is_on = false;

    const double half_size = assets->world.width * assets->world.cell_size / 2.0 / GROUND_UNITS_PER_METRE;
    WorldTest test(*renderer, scene, argc > 2 ? argv[2] : "");
    test.testNothingCut(half_size, countDraws(*assets));

    // On the road of track 1, and looking over all of the world from its corner.
    const Track& track = assets->tracks[0].value;
    const double height = groundHeight(assets->world, track.start.x, track.start.y);
    const Vec3d ahead = {std::cos(track.start.heading), std::sin(track.start.heading), 0};
    const Place places[] = {
        {"edge", {-half_size, -half_size, 1500}, {0, 0, 0}, {0.6, -0.35, 0.1}},
        {"road", {track.start.x, track.start.y, height + 2.2}, {track.start.x + ahead.x * 100, track.start.y + ahead.y * 100, height + 2},
         {ahead.x * 0.11, ahead.y * 0.11, 0.002}},
    };
    for (const Place& place : places) {
        test.testSteady(place, 0);
        test.testSteady(place, 4);
        test.testShimmer(place);
    }
    test.testAllRoads(*assets);
    test.measure(places[0], DrawDistance::NO_LIMIT, "from the edge, no limit");
    test.measure(places[1], DrawDistance::NO_LIMIT, "on a road, no limit");
    test.measure(places[1], DrawDistance::N64, "on a road, as on the N64");
    const int validation_messages = renderer->stats().validation_messages;
    expect(log.problems() == 0 && validation_messages == 0, "no warning, no error and nothing from Vulkan's validation");
    return finishTest("render_world_test");
}
