// The port's program: the launcher and the race, both in the same window.
//
// In builds with developer tools, --viewer goes straight to the viewer.

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "animation_maker/animation_maker.hpp"
#include "core/lang.hpp"
#include "debug/log.hpp"
#include "debug/watchdog.hpp"
#include "discord/discord.hpp"
#include "game/race/race_content.hpp"
#include "launcher/launcher.hpp"
#include "mods/mod_content.hpp"
#include "mods/mod_saves.hpp"
#include "program/crash_message.hpp"
#include "program/drawing.hpp"
#include "program/game_sound.hpp"
#include "program/languages.hpp"
#include "program/object_files.hpp"
#include "race_screen/object_editor.hpp"
#include "race_screen/net_race.hpp"
#include "race_screen/race_screen.hpp"
#include "race_sound/page_sounds.hpp"
#include "updates/updates.hpp"
#include "world_editor/world_editor.hpp"
#if OR64_DEV_TOOLS
#include "viewer/viewer.hpp"
#endif

namespace {

constexpr int WINDOW_WIDTH = 1280;
constexpr int WINDOW_HEIGHT = 720;
constexpr const char* VERSION = "Open Road 64 " OR64_VERSION;
constexpr double FROZEN_SECONDS = 5.0;

// What the launcher says after others have drawn.
std::string problemText(bool has_no_window, bool is_lost) {
    return has_no_window ? langText("startup.no_window") : is_lost ? langText("render.failed", {{"reason", "VK_ERROR_DEVICE_LOST"}}) : "";
}

// The race draws in the launcher's window with Vulkan. Windows shows no picture of one graphics system after that of another
// reliably, so the launcher uses Vulkan too. On a PC without it the launcher still opens, and says so when a race is to start.
SDL_Renderer* makeRenderer(SDL_Window* window) {
    if ((SDL_GetWindowFlags(window) & SDL_WINDOW_VULKAN) != 0) {
        if (SDL_Renderer* const renderer = SDL_CreateRenderer(window, "vulkan")) {
            return renderer;
        }
        LOG_WARNING("screen", "the launcher can't draw with Vulkan: {}", SDL_GetError());
    }
    return SDL_CreateRenderer(window, nullptr);
}

SDL_Window* makeWindow() {
    constexpr SDL_WindowFlags FLAGS = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    SDL_Window* const window = SDL_CreateWindow("Open Road 64", WINDOW_WIDTH, WINDOW_HEIGHT, FLAGS | SDL_WINDOW_VULKAN);
    return window != nullptr ? window : SDL_CreateWindow("Open Road 64", WINDOW_WIDTH, WINDOW_HEIGHT, FLAGS);
}

// What was meant for others isn't for the launcher.
void forgetInput() { SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_MOUSE_WHEEL); }

// Loads what others need to draw, unless it is there already. That takes a second or two. `tells`: with a line that says so.
void loadDrawing(Launcher& launcher, SDL_Renderer* renderer, std::unique_ptr<Drawing>& drawing, std::string& problem, bool tells = true) {
    if (drawing && drawing->graphics_style != launcher.settings().graphics_style) {
        drawing.reset();  // it has the other pictures
    }
    if (!drawing) {
        if (tells) {
            launcher.showMessage(langText("race.loading"));
        }
        launcher.draw(SDL_GetTicks() / 1000.0f);
        SDL_RenderPresent(renderer);
        drawing = startDrawing(launcher.settings(), problem);
    } else {
        updateSky(*drawing, launcher.settings());
    }
}

// Before others draw in the launcher's window.
void lendWindow(Launcher& launcher, SDL_Renderer*& renderer) {
    launcher.dropRenderer();
    SDL_DestroyRenderer(renderer);
    renderer = nullptr;
}

// And afterwards. Returns false if that doesn't work.
bool takeWindowBack(Launcher& launcher, SDL_Window* window, SDL_Renderer*& renderer, const std::string& problem) {
    if (renderer == nullptr) {
        renderer = makeRenderer(window);
        if (renderer == nullptr) {
            LOG_ERROR("screen", "the launcher can't draw any more: {}", SDL_GetError());
            return false;
        }
        launcher.useRenderer(renderer);
    }
    launcher.showMessage(problem);
    forgetInput();
    return true;
}

// A replay in the same window, in which the launcher doesn't draw now.
RaceEnd showReplay(Launcher& launcher, SDL_Window* window, const std::string& settings_path, Drawing& drawing, GameSound& sound, const std::shared_ptr<const Replay>& kept,
                   ReplayPart part, std::string& problem) {
    // Online the next race doesn't wait for anybody.
    const auto goes_on = [&launcher](Uint64 now_ns) {
        OnlineGame* const online = launcher.racePage().online();
        if (online == nullptr) {
            return true;
        }
        online->update(now_ns);
        return !online->isOver() && !online->wantsRace() && !online->lobby().is_picking;
    };
    std::shared_ptr<const Replay> replay = kept;
    if (std::ranges::any_of(kept->mods, [](const Mod& mod) { return !mod.is_shared; })) {
        const auto whole = std::make_shared<Replay>(*kept);
        if (const std::string missing = whole->takeOwnMods(launcher.ui().allMods()); !missing.empty()) {
            problem = langText("replay.needs_mod", {{"mod", missing}});
            return RaceEnd::LEFT;
        }
        replay = whole;
    }
    const std::vector<ModMap> maps = mapsWith(replay->mods, replay->track);
    if (!useWorlds(drawing, worldsOf(replay->mods), mapOfTrack(maps, replay->track))) {
        problem = langText("replay.cant_show");
        return RaceEnd::LEFT;
    }
    // Those of his own that only change what he sees count too.
    useReplacements(drawing, withOwnVisuals(replay->mods, launcher.ui().ownMods()));
    const std::unique_ptr<ReplayRace> race = ReplayRace::open(drawing.assets, replay, part, goes_on, problem);
    if (!race) {
        return RaceEnd::LEFT;
    }
    const RaceEnd end = runRace(drawing, *race, launcher.ui(), launcher.settings(), settings_path, launcher.raceChoices(), window, sound);
    problem = problemText(end == RaceEnd::NO_WINDOW, end == RaceEnd::LOST);
    return end;
}

// A race until the player leaves it. From its end he can watch its best crashes, as often as he likes.
RaceEnd showRace(Launcher& launcher, SDL_Window* window, const std::string& settings_path, Drawing& drawing, GameSound& sound, RaceDriver& race, std::string& problem) {
    std::shared_ptr<const Replay> kept;
    RaceFinale finale;
    finale.keep = [&](Replay replay) {
        kept = std::make_shared<const Replay>(std::move(replay));
        launcher.racePage().keepReplay(kept);
    };
    RaceEnd end = RaceEnd::CRASHES;
    while (end == RaceEnd::CRASHES) {
        end = runRace(drawing, race, launcher.ui(), launcher.settings(), settings_path, launcher.raceChoices(), window, sound, &finale);
        problem = problemText(end == RaceEnd::NO_WINDOW, end == RaceEnd::LOST);
        if (end != RaceEnd::CRASHES) {
            break;
        }
        const RaceEnd replay_end = showReplay(launcher, window, settings_path, drawing, sound, kept, ReplayPart::CRASHES, problem);
        useReplacements(drawing, launcher.ui().modsInUse());  // the race goes on
        end = replay_end == RaceEnd::QUIT || replay_end == RaceEnd::LOST ? replay_end : race.isOver() ? RaceEnd::ENDED : end;  // online the host may have ended it
    }
    if (std::optional<Replay> replay = race.takeReplay()) {  // he has left it before its end
        finale.keep(std::move(*replay));
    }
    return end;
}

// What the player has chosen on the page for replays. As runRaceInWindow().
bool runReplayInWindow(Launcher& launcher, SDL_Window* window, SDL_Renderer*& renderer, const std::string& settings_path, std::unique_ptr<Drawing>& drawing, GameSound& sound) {
    const RacePage::WantedReplay wanted = launcher.racePage().takeReplay();
    std::string problem;
    loadDrawing(launcher, renderer, drawing, problem);
    RaceEnd end = RaceEnd::LEFT;
    if (drawing) {
        lendWindow(launcher, renderer);
        end = showReplay(launcher, window, settings_path, *drawing, sound, wanted.replay, wanted.is_only_crashes ? ReplayPart::CRASHES : ReplayPart::WHOLE_RACE, problem);
        if (end == RaceEnd::LOST) {
            drawing.reset();
        }
    }
    return end != RaceEnd::QUIT && takeWindowBack(launcher, window, renderer, problem);
}

void present(SDL_Window* window, SDL_Renderer* renderer) {
    if (!SDL_RenderPresent(renderer) || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) {
        SDL_Delay(16);  // nothing to wait for, so don't spin
    }
}

// What friends see on Discord while no race goes on.
DiscordActivity menuActivity(Launcher& launcher) {
    const OnlineGame* const online = launcher.racePage().online();
    return {langText(online != nullptr && online->isConnected() ? "discord.lobby" : "discord.menus"), ""};
}

DiscordActivity editorActivity(const char* editor_key) { return {langText("discord.editor", {{"editor", langText(editor_key)}}), ""}; }

void showLauncher(Launcher& launcher, SDL_Window* window, SDL_Renderer* renderer) {
    launcher.draw(SDL_GetTicks() / 1000.0f);
    present(window, renderer);
}

// The first screen is silent, as it isn't the game's. The music begins with the game's own menus.
void hearLauncher(Launcher& launcher, GameSound& sound) {
    if (launcher.romStatus() == RomStatus::READY) {
        sound.load(launcher.settings().rom_path);
    }
    const std::string menu = launcher.racePage().isOpen() ? launcher.racePage().openId() : "";
    constexpr std::string_view INTRO_MENUS[] = {"base:intro", "base:title", "base:main", "base:options", "base:credits", "base:big_game_won"};
    const bool is_intro = std::ranges::find(INTRO_MENUS, menu) != std::end(INTRO_MENUS);
    const bool is_silent = menu.empty() || menu == "base:wrecked" || menu == "base:busted";  // as in the original
    const bool is_rap_sheet = menu == "base:statistics";  // a voice reads it out
    const MusicLevel level = is_silent || is_rap_sheet ? MusicLevel::OFF : is_intro ? MusicLevel::INTRO : MusicLevel::MENU;
    sound.setMusicLevel(level);
    if (is_rap_sheet) {  // at once, as the first line comes soon. After the page it fades in again
        sound.muteMusic();
        sound.fadeInMusic();
    }
    // Whoever chooses how loud it is in a race hears that.
    std::optional<MusicLevel> tried = launcher.settingsMenu().musicToHear(level == MusicLevel::OFF ? MusicLevel::MENU : level);
    if (!launcher.settingsMenu().isOpen() && menu == "base:options" && launcher.racePage().selectedKey() == "music_race") {
        tried = MusicLevel::RACE;
    }
    sound.tryMusic(tried);
    if (sound.modsLoadNumber() != launcher.ui().loadNumber()) {
        sound.useMods(launcher.ui().modsInUse(), launcher.ui().loadNumber());
    }
    const Cues cues = launcher.ui().scripts().takeCues();
    sound.ownCues().tell(cues, {});
    sound.chooseSong(cues.song);
    if (menu == "base:main") {
        sound.shuffleMusic();
    }
    sound.update(launcher.settings(), SDL_GetTicksNS());
}

// The page that has covered the loading, until the player has read it. Returns false if the whole program is to end.
bool waitUntilRead(Launcher& launcher, SDL_Window* window, SDL_Renderer* renderer, GameSound& sound) {
    launcher.racePage().endLoading();
    while (launcher.racePage().isLoadingShown()) {
        reportAlive();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            launcher.handleEvent(event);
        }
        if (launcher.result() == LauncherResult::EXIT) {
            return false;
        }
        hearLauncher(launcher, sound);
        launcher.draw(SDL_GetTicks() / 1000.0f);
        if (!launcher.racePage().isLoadingShown()) {
            break;  // that picture is of the page below, which nobody should see for a moment before the race
        }
        present(window, renderer);
    }
    return true;
}

// The race takes over the launcher's window, and gives it back at the end. Returns false if the whole program is to end.
// `drawing` may be there already; what remains of it is for the next race. `renderer` is another one afterwards.
bool runRaceInWindow(Launcher& launcher, SDL_Window* window, SDL_Renderer*& renderer, const std::string& settings_path, std::unique_ptr<Drawing>& drawing, GameSound& sound) {
    std::string problem;
    OnlineGame* const online = launcher.racePage().online();
    const bool has_page = online == nullptr && !launcher.raceChoices().demo;  // online the race doesn't wait
    if (has_page) {
        launcher.racePage().beginLoading();
        showLauncher(launcher, window, renderer);
    }
    loadDrawing(launcher, renderer, drawing, problem, !has_page);
    RaceEnd end = RaceEnd::LEFT;
    if (drawing) {
        std::unique_ptr<RaceDriver> race;
        if (online != nullptr) {
            useWorlds(*drawing, worldsOf(online->client().mods()));
            useReplacements(*drawing, launcher.ui().modsInUse());
            race = std::make_unique<NetRace>(*online);
        } else {
            const std::vector<Mod>& mods = launcher.ui().ownMods();
            const std::vector<ModMap> maps = mapsWith(mods, launcher.raceChoices().track);
            useWorlds(*drawing, worldsOf(mods), mapOfTrack(maps, launcher.raceChoices().track));  // without its map the race doesn't start
            useReplacements(*drawing, mods);
            auto local = std::make_unique<LocalRace>(drawing->assets, launcher.raceChoices(), launcher.settings().bugs, std::nullopt, mods);
            problem = local->problem();
            race = std::move(local);
        }
        if (race->ownRiders().empty()) {
            problem = problem.empty() ? langText("race.cant_start") : problem;
        } else if (!waitUntilRead(launcher, window, renderer, sound)) {
            return false;
        } else {
            lendWindow(launcher, renderer);
            end = showRace(launcher, window, settings_path, *drawing, sound, *race, problem);
        }
        launcher.racePage().closeLoading();
        const bool has_given_up = (end == RaceEnd::LEFT || end == RaceEnd::QUIT) && race->world().race.phase != RacePhase::COUNTDOWN;  // not when the graphics card failed
        launcher.racePage().raceLeft(race->ownRiders().empty() ? nullptr : race->world().riders.find(race->ownRiders().front()), end == RaceEnd::ENDED, has_given_up);
        if (end == RaceEnd::LOST) {
            drawing.reset();
        }
    } else {
        launcher.racePage().closeLoading();
        launcher.racePage().raceLeft(nullptr);
    }
    if (end == RaceEnd::QUIT) {
        return false;
    }
    return takeWindowBack(launcher, window, renderer, problem);
}

// The same for one of the editors.
bool runEditorInWindow(Launcher& launcher, SDL_Window* window, SDL_Renderer*& renderer, std::unique_ptr<Drawing>& drawing, const std::function<RaceEnd(Drawing&)>& run) {
    std::string problem;
    loadDrawing(launcher, renderer, drawing, problem);
    RaceEnd end = RaceEnd::LEFT;
    if (drawing) {
        lendWindow(launcher, renderer);
        if (drawing->original) {
            useWorlds(*drawing, {});  // the editors know only the original's map
        }
        end = run(*drawing);
        problem = problemText(end == RaceEnd::NO_WINDOW, end == RaceEnd::LOST);
        if (end == RaceEnd::LOST) {
            drawing.reset();
        }
    }
    return end != RaceEnd::QUIT && takeWindowBack(launcher, window, renderer, problem);
}

RaceEnd showWorldEditor(Launcher& launcher, SDL_Window* window, const std::filesystem::path& folder, Drawing& drawing) {
    showOnDiscord(editorActivity("main.world_editor"));
    useReplacements(drawing, launcher.ui().ownMods());
    const RaceEnd end = runWorldEditor(drawing, launcher.settings(), folder / "mods", window);
    // The menus get to know the new races.
    launcher.ui().readModsAgain();
    useWorlds(drawing, worldsOf(launcher.ui().ownMods()));
    Content content = raceContent(drawing.assets);
    launcher.ui().noteProblem(addModContent(launcher.ui().ownMods(), content));
    launcher.racePage().worldHasChanged(content);
    return end;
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
        SDL_ShowWindow(window);
        SDL_RaiseWindow(window);
        forgetInput();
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

// Loading takes a second or two, and an online race doesn't wait. So whoever waits for one has it ready.
void prepareOnlineRace(Launcher& launcher, std::unique_ptr<Drawing>& drawing) {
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
}

// What the player has chosen to open instead of the launcher, if anything. Returns false if the whole program is to end.
bool openChosen(Launcher& launcher, SDL_Window* window, SDL_Renderer*& renderer, const std::filesystem::path& folder, const std::string& settings_path,
                std::unique_ptr<Drawing>& drawing, GameSound& sound) {
    if (launcher.result() == LauncherResult::START_GAME) {
        launcher.reopen();
        const auto run = launcher.racePage().wantsReplay() ? runReplayInWindow : runRaceInWindow;
        if (!run(launcher, window, renderer, settings_path, drawing, sound)) {
            return false;
        }
    }
    if (launcher.result() == LauncherResult::OPEN_OBJECT_EDITOR) {
        launcher.reopen();
        if (!runEditorInWindow(launcher, window, renderer, drawing, [&](Drawing& with) {
                showOnDiscord(editorActivity("main.object_editor"));
                useReplacements(with, {});  // it is about the game's own things
                return runObjectEditor(with, launcher.settings(), objectFolder(), window);
            })) {
            return false;
        }
    }
    if (launcher.result() == LauncherResult::OPEN_WORLD_EDITOR) {
        launcher.reopen();
        if (!runEditorInWindow(launcher, window, renderer, drawing, [&](Drawing& with) { return showWorldEditor(launcher, window, folder, with); })) {
            return false;
        }
    }
    if (launcher.result() == LauncherResult::OPEN_ANIMATION_MAKER) {
        launcher.reopen();
        if (!runEditorInWindow(launcher, window, renderer, drawing, [&](Drawing& with) {
                showOnDiscord(editorActivity("main.animation_maker"));
                useReplacements(with, {});  // one starts from the game's own movements
                const RaceEnd end = runAnimationMaker(with, launcher.settings(), folder / "mods", window);
                launcher.ui().readModsAgain();
                return end;
            })) {
            return false;
        }
    }
#if OR64_DEV_TOOLS
    if (launcher.result() == LauncherResult::OPEN_VIEWER) {
        launcher.reopen();
        return runViewerWindows(launcher, window, folder);
    }
#endif
    return true;
}

// Until the player leaves the program. `renderer` may be another one afterwards.
void runLauncher(Launcher& launcher, SDL_Window* window, SDL_Renderer*& renderer, const std::filesystem::path& folder, const std::string& settings_path) {
    SDL_AddEventWatch(onAnyEvent, nullptr);
    startWatchdog(FROZEN_SECONDS);
    startDiscord(DISCORD_APP_ID);
    UpdateCheck updates;
    std::unique_ptr<Drawing> drawing;
    GameSound sound(SoundDevice::REAL);
    const std::filesystem::path music_folder = folder / "music";
    std::error_code no_folder;  // then there are only the game's songs
    std::filesystem::create_directory(music_folder, no_folder);
    sound.useMusicFolder(music_folder);
    launcher.settingsMenu().setMusicPlayer(sound.player());
    RaceSfx page_sounds(sound, static_cast<std::uint32_t>(SDL_GetPerformanceCounter()));
    launcher.ui().scripts().setSound(
        [&](const std::string& name) {
            page_sounds.varies = launcher.settings().vary_sounds;
            return playPageSound(page_sounds, name);
        },
        [&sound] { return sound.song().text(); }, [&sound] { sound.nextSong(); });
    while (launcher.result() != LauncherResult::EXIT) {
        reportAlive();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            launcher.handleEvent(event);
        }
        if (!openChosen(launcher, window, renderer, folder, settings_path, drawing, sound)) {
            break;
        }
        prepareOnlineRace(launcher, drawing);  // now, so that the first page after a race doesn't stand still
        hearLauncher(launcher, sound);
        if (isDiscordDue(launcher.settings().discord_presence)) {
            showOnDiscord(menuActivity(launcher));
        }
        const bool asks = launcher.settings().check_updates;
        if (asks) {
            updates.start(OR64_VERSION);
        }
        launcher.setNewerVersion(asks ? updates.newerVersion() : "");
        showLauncher(launcher, window, renderer);
    }
    launcher.ui().scripts().setSound({}, {}, {});
    stopDiscord();
    stopWatchdog();
    SDL_RemoveEventWatch(onAnyEvent, nullptr);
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

    useModSaveFolder(folder_path / "saves");

    SDL_SetAppMetadata("Open Road 64", nullptr, nullptr);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        return fail(langText("startup.failed"));
    }
    SDL_Window* const window = makeWindow();
    SDL_Renderer* renderer = window != nullptr ? makeRenderer(window) : nullptr;
    if (renderer == nullptr) {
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
        runLauncher(launcher, window, renderer, folder_path, settings_path);
    }

    writeModSaves(true);

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    LOG_INFO("main", "ends normally");
    stopLog();
    return 0;
}
