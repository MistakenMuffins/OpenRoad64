// Opens, resizes, minimises and closes several windows in random order while drawing to them.
//
// The windows are never shown, unless it is started with "shown": use that only on a desktop nobody
// looks at. Only there can they be minimised or fill the screen.
#include <algorithm>
#include <chrono>
#include <cstring>
#include <random>

#include "render_test_tools.hpp"

namespace {

using Clock = std::chrono::steady_clock;

struct TestWindow {
    SDL_Window* sdl = nullptr;
    WindowId id;
    bool vsync = true;
};

class Windows {
public:
    Windows(Renderer& renderer, bool shown) : m_renderer(renderer), m_shown(shown) {}
    ~Windows() {
        while (!all.empty()) {
            close(0);
        }
    }

    bool open(int width, int height, bool vsync) {
        SDL_Window* const sdl =
            SDL_CreateWindow("Open Road 64 test", width, height, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | (m_shown ? 0 : SDL_WINDOW_HIDDEN));
        if (sdl == nullptr) {
            std::printf("      no window: %s\n", SDL_GetError());
            return false;
        }
        all.push_back({sdl, m_renderer.addWindow(sdl, vsync), vsync});
        return static_cast<bool>(all.back().id);
    }
    void close(std::size_t number) {
        m_renderer.remove(all[number].id);
        SDL_DestroyWindow(all[number].sdl);
        all.erase(all.begin() + static_cast<std::ptrdiff_t>(number));
    }

    // Everything into every window.
    DrawResult draw(const std::vector<View>& views, const Overlay* overlay) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
        }
        std::vector<Frame> frames;
        for (const TestWindow& window : all) {
            frames.push_back({window.id, {}, views, overlay});
        }
        return m_renderer.draw(frames);
    }

    std::vector<TestWindow> all;

private:
    Renderer& m_renderer;
    bool m_shown;
};

struct Content {
    Scene scene;
    Overlay overlay;
    std::vector<View> views;
    ModelId wall;

    explicit Content(Renderer& renderer) : wall(renderer.addMesh(wallMesh(), "wall")) {
        for (int i = 0; i < 500; i++) {
            Instance instance;
            instance.model = wall;
            instance.position = {i % 25 - 12.0, 10.0 + i / 25, i / 25 - 10.0};
            instance.light = {static_cast<float>(i % 5) / 5, static_cast<float>(i % 3) / 3, 1, 1};
            scene.instances.push_back(instance);
        }
        overlay.addRectangle(10, 10, 50, 20, {1, 0, 0, 0.5f});
        views = {{&scene, nullptr, squareCamera(), 0, 0, 1, 0.5f}, {&scene, nullptr, squareCamera(), 0, 0.5f, 1, 1}};
    }
};

void testRandomly(Renderer& renderer, const Content& content, bool shown) {
    std::mt19937 random(2024);
    Windows windows(renderer, shown);
    int drawn = 0;
    int counts[7] = {};
    bool is_right = true;
    double longest = 0;
    for (int step = 0; step < 500; step++) {
        const unsigned action = random() % 7;
        const std::size_t number = windows.all.empty() ? 0 : random() % windows.all.size();
        SDL_Window* const window = windows.all.empty() ? nullptr : windows.all[number].sdl;
        if (windows.all.size() < 3 && (action == 0 || windows.all.empty())) {
            is_right &= windows.open(64 + static_cast<int>(random() % 900), 48 + static_cast<int>(random() % 700), random() % 2 == 0);
            counts[0]++;
        } else if (action == 1 && random() % 3 == 0) {
            windows.close(number);
            counts[1]++;
        } else if (action == 2 || action == 3) {
            SDL_SetWindowSize(window, 1 + static_cast<int>(random() % 1200), 1 + static_cast<int>(random() % 900));
            counts[2]++;
        } else if (action == 4) {
            windows.all[number].vsync = !windows.all[number].vsync;
            renderer.setVsync(windows.all[number].id, windows.all[number].vsync);
            counts[3]++;
        } else if (action == 5 && shown) {
            if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) {
                SDL_RestoreWindow(window);
            } else {
                SDL_MinimizeWindow(window);
            }
            counts[4]++;
        } else if (action == 6 && shown) {
            SDL_SetWindowFullscreen(window, (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) == 0);
            counts[5]++;
        }
        if (step % 40 == 0) {
            // As when the player changes the settings during a race.
            RenderSettings settings;
            settings.anti_aliasing = 1 << random() % 4;
            settings.aspect_ratio = random() % 2 == 0 ? FILLS_WINDOW : ORIGINAL_ASPECT;
            settings.internal_resolution = static_cast<int>(random() % 4);
            renderer.setSettings(settings);
        }
        const Clock::time_point start = Clock::now();
        const DrawResult result = windows.draw(content.views, &content.overlay);
        longest = std::max(longest, std::chrono::duration<double, std::milli>(Clock::now() - start).count());
        is_right &= result != DrawResult::LOST;
        drawn += renderer.stats().windows_drawn;
    }
    std::printf("      %d opened, %d closed, %d resized, %d vsync, %d minimised or restored, %d full screen; %d pictures shown; longest frame %.0f ms\n",
                counts[0], counts[1], counts[2], counts[3], counts[4], counts[5], drawn, longest);
    expect(is_right && drawn > 400, "up to three windows, 500 random steps");
}

// How many pictures a second each window gets.
void measure(Renderer& renderer, const Content& content, bool shown, const std::vector<bool>& vsyncs, const char* name) {
    Windows windows(renderer, shown);
    for (std::size_t i = 0; i < vsyncs.size(); i++) {
        windows.open(640, 480, vsyncs[i]);
        SDL_SetWindowPosition(windows.all.back().sdl, 100 + static_cast<int>(i) * 700, 100);
    }
    for (int i = 0; i < 20; i++) {
        windows.draw(content.views, nullptr);
    }
    constexpr double SECONDS = 1.5;
    const Clock::time_point start = Clock::now();
    double passed = 0;
    int pictures = 0;
    int draws = 0;
    int all_together = 0;
    double waited = 0;
    while (passed < SECONDS) {
        windows.draw(content.views, nullptr);
        pictures += renderer.stats().windows_drawn;
        all_together += renderer.stats().windows_drawn == static_cast<int>(vsyncs.size());
        waited += renderer.stats().wait_ms;
        draws++;
        passed = std::chrono::duration<double>(Clock::now() - start).count();
    }
    std::printf("      %-34s %7.1f draws/s, %7.1f pictures/s in all, %3d%% of draws to all windows, %5.2f ms waiting each\n", name, draws / passed,
                pictures / passed, 100 * all_together / draws, waited / draws);
}

}  // namespace

int main(int argc, char** argv) {
    // Started on another desktop, it has no console.
    bool shown = false;
    std::FILE* ignored = nullptr;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "shown") == 0) {
            shown = true;
        } else if (freopen_s(&ignored, argv[i], "w", stdout) != 0) {
            return 1;
        }
    }
    LogWatch log;
    {
        const std::unique_ptr<Renderer> renderer = startRenderer();
        const Content content(*renderer);
        testRandomly(*renderer, content, shown);
        renderer->setSettings({});
        measure(*renderer, content, shown, {true}, "one window, vsync");
        measure(*renderer, content, shown, {true, true}, "two windows, vsync");
        measure(*renderer, content, shown, {true, true, true, true}, "four windows, vsync");
        measure(*renderer, content, shown, {false}, "one window, no vsync");
        measure(*renderer, content, shown, {true, false}, "two windows, only one with vsync");
        const int validation_messages = renderer->stats().validation_messages;
        expect(log.problems() == 0 && validation_messages == 0, "no warning, no error and nothing from Vulkan's validation");
    }
    expect(log.problems() == 0, "nor when the renderer ends");
    SDL_Quit();
    return finishTest("render_window_test");
}
