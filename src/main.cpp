// The port's program: one window, first the launcher, then the game.
//
// In builds with developer tools, --viewer goes straight to the viewer.

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <filesystem>
#include <string>

#include "core/lang.hpp"
#include "crash_message.hpp"
#include "debug/log.hpp"
#include "debug/watchdog.hpp"
#include "languages.hpp"
#include "launcher.hpp"
#if OR64_DEV_TOOLS
#include <string_view>

#include "drawing.hpp"
#include "viewer/viewer.hpp"
#endif

namespace {

constexpr int WINDOW_WIDTH = 1280;
constexpr int WINDOW_HEIGHT = 720;
constexpr const char* VERSION = "Open Road 64 " OR64_VERSION;
constexpr double FROZEN_SECONDS = 5.0;

// The game goes here once the decomp's code runs on PC: it gets the launcher's
// window, and returns when the player leaves the game.
void runGame(Launcher& launcher) {
    launcher.showMessage(langText("launcher.start.no_game_yet"));
}

#if OR64_DEV_TOOLS
// The viewer has windows of its own, drawn with Vulkan; the launcher's is hidden meanwhile. All that
// it needs is loaded for it and gone afterwards. Returns false if the whole program is to end.
bool runViewerWindows(Launcher& launcher, SDL_Window* window, const std::filesystem::path& folder) {
    std::string problem;
    std::unique_ptr<Drawing> drawing = startDrawing(launcher.settings(), problem);
    ViewerEnd end = ViewerEnd::CLOSED;
    if (drawing) {
        SDL_HideWindow(window);
        end = runViewer(*drawing, launcher.settings(), {OR64_SOURCE_FOLDER, folder / "asset_names.txt"});
        drawing.reset();
    }
    if (end == ViewerEnd::NO_WINDOW) {
        problem = langText("startup.no_window");
    } else if (end == ViewerEnd::LOST) {
        problem = langText("render.failed", {{"reason", "VK_ERROR_DEVICE_LOST"}});
    }
    launcher.showMessage(problem);
    if (end != ViewerEnd::QUIT) {
        SDL_ShowWindow(window);
        SDL_RaiseWindow(window);
        // What was meant for the viewer isn't for the launcher.
        SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_MOUSE_WHEEL);
    }
    return end != ViewerEnd::QUIT;
}
#endif

int fail(const std::string& what) {
    LOG_ERROR("main", "{}: {}", what, SDL_GetError());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, what.c_str(), SDL_GetError(), nullptr);
    SDL_Quit();
    stopLog();
    return 1;
}

// While the player drags or resizes the window, Windows keeps the main loop waiting. SDL asks for a
// redraw all that time, so the program isn't frozen.
bool SDLCALL onAnyEvent(void*, SDL_Event* event) {
    if (event->type == SDL_EVENT_WINDOW_EXPOSED) {
        reportAlive();
    }
    return true;
}

void logScreen(SDL_Window* window, SDL_Renderer* renderer) {
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window, &width, &height);
    const char* const drawn_by = SDL_GetRendererName(renderer);
    LOG_INFO("screen", "window {}x{}, drawn with {}", width, height, drawn_by != nullptr ? drawn_by : "nothing");
    const SDL_DisplayMode* const mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(window));
    if (mode != nullptr) {
        LOG_INFO("screen", "screen {}x{}, {:.0f} Hz, scaled {:.2f} times", mode->w, mode->h, mode->refresh_rate,
                 SDL_GetWindowDisplayScale(window));
    }
}

}  // namespace

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
    // Everything lives beside the program, so the whole folder can be moved.
    const char* const base_path = SDL_GetBasePath();
    const std::string folder = base_path != nullptr ? base_path : "";
    const std::filesystem::path folder_path(std::u8string(folder.begin(), folder.end()));
    installCrashReports(folder_path / "crashes", VERSION);
    nameThisThread("main");
    startLog({folder_path / "logs"});
    LOG_INFO("main", "{} starts, on {}", VERSION, SDL_GetPlatform());

    const std::string settings_path = folder + "settings.txt";
    const std::string language_problem = loadLanguages(folder + "lang");
    useLanguage(loadSettings(settings_path).language);  // before anything can fail with a message

    SDL_SetAppMetadata("Open Road 64", nullptr, nullptr);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        return fail(langText("startup.failed"));
    }
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Open Road 64", WINDOW_WIDTH, WINDOW_HEIGHT,
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN,
                                     &window, &renderer)) {
        return fail(langText("startup.no_window"));
    }
    SDL_SetWindowMinimumSize(window, 640, 480);

    {
        Launcher launcher(window, renderer, settings_path, folder + "art");
        if (!language_problem.empty()) {
            launcher.showMessage(language_problem);
        }
        SDL_ShowWindow(window);  // now that it has the size the player chose
#if OR64_DEV_TOOLS
        for (int i = 1; i < argc; i++) {
            if (std::string_view(argv[i]) == "--viewer") {
                launcher.openViewer();
            }
        }
#endif
        logScreen(window, renderer);
        SDL_AddEventWatch(onAnyEvent, nullptr);
        startWatchdog(FROZEN_SECONDS);
        while (launcher.result() != LauncherResult::EXIT) {
            reportAlive();
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                launcher.handleEvent(event);
            }
            if (launcher.result() == LauncherResult::START_GAME) {
                launcher.reopen();
                runGame(launcher);
            }
#if OR64_DEV_TOOLS
            if (launcher.result() == LauncherResult::OPEN_VIEWER) {
                launcher.reopen();
                if (!runViewerWindows(launcher, window, folder_path)) {
                    break;
                }
            }
#endif
            launcher.draw(SDL_GetTicks() / 1000.0f);
            if (!SDL_RenderPresent(renderer) || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) {
                SDL_Delay(16);  // nothing to wait for, so don't spin
            } else if (!launcher.settings().vsync) {
                SDL_Delay(4);
            }
        }
        stopWatchdog();
        SDL_RemoveEventWatch(onAnyEvent, nullptr);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    LOG_INFO("main", "ends normally");
    stopLog();
    return 0;
}
