// The port's program: first the launcher, then the race in windows of its own.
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
#include "drawing.hpp"
#include "launcher.hpp"
#include "race_screen/net_race.hpp"
#include "race_screen/race_screen.hpp"
#if OR64_DEV_TOOLS
#include <string_view>

#include "viewer/viewer.hpp"
#endif

namespace {

constexpr int WINDOW_WIDTH = 1280;
constexpr int WINDOW_HEIGHT = 720;
constexpr const char* VERSION = "Open Road 64 " OR64_VERSION;
constexpr double FROZEN_SECONDS = 5.0;

// What the launcher says after its own window was hidden for others.
std::string problemText(bool has_no_window, bool is_lost) {
    return has_no_window ? langText("startup.no_window") : is_lost ? langText("render.failed", {{"reason", "VK_ERROR_DEVICE_LOST"}}) : "";
}

void showLauncher(Launcher& launcher, SDL_Window* window) {
    launcher.settingsChanged();
    SDL_ShowWindow(window);
    SDL_RaiseWindow(window);
    // What was meant for the other windows isn't for the launcher.
    SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_MOUSE_WHEEL);
}

// The race has windows of its own, drawn with Vulkan; the launcher's is hidden meanwhile. Returns false if the whole
// program is to end.
// `drawing` may be there already; what remains of it is for the next race.
bool runRaceWindows(Launcher& launcher, SDL_Window* window, const std::string& settings_path, std::unique_ptr<Drawing>& drawing) {
    std::string problem;
    if (!drawing) {
        drawing = startDrawing(launcher.settings(), problem);
    }
    RaceEnd end = RaceEnd::LEFT;
    if (drawing) {
        std::unique_ptr<RaceDriver> race;
        if (OnlineGame* const online = launcher.racePage().online()) {
            race = std::make_unique<NetRace>(*online);
        } else {
            race = std::make_unique<LocalRace>(drawing->assets, launcher.raceChoices(), launcher.settings().bugs);
        }
        if (race->ownRiders().empty()) {
            problem = langText("race.cant_start");
        } else {
            SDL_HideWindow(window);
            end = runRace(*drawing, *race, launcher.settings(), settings_path, launcher.raceChoices(), window);
            problem = problemText(end == RaceEnd::NO_WINDOW, end == RaceEnd::LOST);
        }
        launcher.racePage().raceLeft();
        if (end == RaceEnd::LOST) {
            drawing.reset();
        }
    }
    launcher.showMessage(problem);
    if (end != RaceEnd::QUIT) {
        showLauncher(launcher, window);
    }
    return end != RaceEnd::QUIT;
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
    if (problem.empty()) {
        problem = problemText(end == ViewerEnd::NO_WINDOW, end == ViewerEnd::LOST);
    }
    launcher.showMessage(problem);
    if (end != ViewerEnd::QUIT) {
        showLauncher(launcher, window);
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
        std::unique_ptr<Drawing> drawing;
        while (launcher.result() != LauncherResult::EXIT) {
            reportAlive();
            // Loading takes a second or two, and an online race doesn't wait. So whoever waits for one has it ready.
            const OnlineGame* const online = launcher.racePage().online();
            if (online == nullptr) {
                drawing.reset();
            } else if (!drawing && online->isConnected()) {
                std::string problem;
                drawing = startDrawing(launcher.settings(), problem);
                if (!drawing) {
                    launcher.racePage().leaveOnline();
                    launcher.showMessage(problem);
                }
            }
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                launcher.handleEvent(event);
            }
            if (launcher.result() == LauncherResult::START_GAME) {
                launcher.reopen();
                if (!runRaceWindows(launcher, window, settings_path, drawing)) {
                    break;
                }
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
