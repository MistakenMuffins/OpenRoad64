#include "game_ui.hpp"

#include <algorithm>
#include <iterator>
#include <string>
#include <utility>

#include "debug/log.hpp"
#include "menu_style.hpp"
#include "mods/mod_lang.hpp"
#include "online/online_ui.hpp"

namespace {

constexpr const char* BASE_MOD = "base";

std::filesystem::path programFolder() {
    const char* const folder = SDL_GetBasePath();
    const std::string text = folder != nullptr ? folder : "";
    return std::u8string(text.begin(), text.end());
}

}  // namespace

GameUi::GameUi(const Settings& settings, std::filesystem::path folder)
    : m_settings(settings), m_folder(folder.empty() ? programFolder() : std::move(folder)), m_scripts(makeUiScripts()) {
    useKnowledge(*m_launcher_knowledge);
    m_scripts->addFunction({"settings", "hud", UiUse::QUESTION, [this](const UiArgs&) { return UiValue(scriptText(static_cast<HudStyle>(m_settings.hud))); }});
    m_scripts->addFunction({"settings", "showsPolicePlace", UiUse::QUESTION,
                            [this](const UiArgs&) { return UiValue(m_settings.bugs.has(OriginalBug::POLICE_HAVE_A_PLACE)); }});
    m_scripts->addFunction({"settings", "hasNewGraphics", UiUse::QUESTION,
                            [this](const UiArgs&) { return UiValue(static_cast<GraphicsStyle>(m_settings.graphics_style) == GraphicsStyle::NEW); }});
    addRaceFunctions();
    addLobbyFunctions(*m_scripts, [this] { return m_online_game ? m_online_game() : nullptr; });
}

void GameUi::addRaceFunctions() {
    const auto add = [this](const char* module, const char* name, UiUse use, auto run) {
        m_scripts->addFunction({module, name, use, [this, run](const UiArgs& args) {
            if (m_race_actions == nullptr) {
                args.fail("this only works during a race");
            }
            return run(*m_race_actions, args);
        }});
    };
    const auto addAction = [&add](const char* module, const char* name, std::function<void()> RaceActions::*action) {
        add(module, name, UiUse::COMMAND, [action](const RaceActions& actions, const UiArgs&) {
            (actions.*action)();
            return UiValue();
        });
    };
    const auto addTurn = [&add](const char* name, std::function<void(int)> RaceActions::*action) {
        add("camera", name, UiUse::COMMAND, [action](const RaceActions& actions, const UiArgs& args) {
            (actions.*action)(args.whole(0, -1, 1));
            return UiValue();
        });
    };
    addAction("game", "resume", &RaceActions::resume);
    addAction("game", "restart", &RaceActions::restart);
    addAction("game", "leave", &RaceActions::leave);
    addAction("game", "openDebug", &RaceActions::open_debug);
    addAction("game", "watchCrashes", &RaceActions::watch_crashes);
    m_scripts->addFunction({"game", "openSettings", UiUse::COMMAND, [this](const UiArgs& args) {
        if (m_race_actions == nullptr && !m_open_settings) {
            args.fail("there are no settings here");
        }
        m_race_actions != nullptr ? m_race_actions->open_settings() : m_open_settings();
        return UiValue();
    }});
    m_scripts->addFunction({"game", "quit", UiUse::COMMAND, [this](const UiArgs& args) {
        if (m_race_actions == nullptr && !m_quit) {
            args.fail("the program can't be ended here");
        }
        m_race_actions != nullptr ? m_race_actions->quit() : m_quit();
        return UiValue();
    }});
    const auto addEditor = [this](const char* name, const std::function<void()>& open) {
        m_scripts->addFunction({"game", name, UiUse::COMMAND, [this, &open](const UiArgs& args) {
            if (m_race_actions != nullptr || !open) {
                args.fail("this doesn't work during a race");
            }
            open();
            return UiValue();
        }});
    };
    addEditor("openObjectEditor", m_open_object_editor);
    addEditor("openWorldEditor", m_open_world_editor);
    addEditor("openAnimationMaker", m_open_animation_maker);
    m_scripts->addFunction({"game", "showsEditor", UiUse::QUESTION, [this](const UiArgs& args) {
        const std::string editor = args.text();
        if (editor != "world" && editor != "object" && editor != "animation") {
            args.fail("needs \"world\", \"object\" or \"animation\"");
        }
        return UiValue(editor == "world" ? m_settings.shows_world_editor : editor == "object" ? m_settings.shows_object_editor : m_settings.shows_animation_maker);
    }});
    add("game", "canStop", UiUse::QUESTION, [](const RaceActions& actions, const UiArgs&) { return UiValue(actions.can_stop); });
    add("game", "canRestart", UiUse::QUESTION, [](const RaceActions& actions, const UiArgs&) { return UiValue(actions.can_restart); });
    add("game", "hasDebugPanel", UiUse::QUESTION, [](const RaceActions& actions, const UiArgs&) { return UiValue(actions.has_debug_panel); });
    add("game", "isBigGame", UiUse::QUESTION, [](const RaceActions& actions, const UiArgs&) { return UiValue(actions.is_big_game); });
    add("game", "player", UiUse::QUESTION, [](const RaceActions& actions, const UiArgs&) { return UiValue(actions.player); });
    addTurn("tilt", &RaceActions::tilt_camera);
    addTurn("zoom", &RaceActions::zoom_camera);
    addAction("camera", "reset", &RaceActions::reset_camera);
}

void GameUi::load() {
    if (m_is_loaded) {
        return;
    }
    m_is_loaded = true;
    m_read_problems.clear();
    m_all_mods = arrangeMods(readMods(m_folder / "mods", m_read_problems), m_settings.mods);
    chooseOwnMods();
    for (const std::string& problem : m_problems) {
        LOG_ERROR("mods", "{}", problem);
    }
    reload();
}

void GameUi::chooseOwnMods() {
    m_problems = m_read_problems;
    m_own_mods = chooseMods(m_all_mods, m_settings.mods, m_problems);
}

std::vector<GameUi::UsedMod> GameUi::usedMods(std::span<const Mod> mods) {
    std::vector<UsedMod> used;
    std::ranges::transform(mods, std::back_inserter(used), [](const Mod& mod) { return UsedMod{mod.info, mod.chosen}; });
    return used;
}

void GameUi::usePersonalOptions() {
    std::map<TextId, OptionValue> values;
    const auto add = [&](std::vector<Mod> mods) {
        for (Mod& mod : mods) {
            takeOptions(mod, m_settings.mods, true);
            for (const ModOption& option : mod.options) {
                if (isPersonal(mod, option)) {
                    values[*TextId::parse(mod.info.id + ":" + option.id)] = valueOf(mod, option);
                }
            }
        }
    };
    add(m_own_mods);
    add(m_host_mods.value_or(std::vector<Mod>()));
    m_scripts->changeOptions(values);
}

void GameUi::useModSettings() {
    std::vector<std::string> problems = m_read_problems;
    std::vector<Mod> wanted = chooseMods(m_all_mods, m_settings.mods, problems);
    if (!m_is_loaded || usedMods(wanted) == usedMods(m_own_mods)) {
        return;
    }
    m_problems = std::move(problems);
    m_own_mods = std::move(wanted);
    reload();
    if (m_mods_have_changed) {
        m_mods_have_changed();
    }
}

std::vector<Mod> GameUi::modsOnlyOfHost() const {
    std::vector<Mod> mods = m_host_mods.value_or(std::vector<Mod>());
    std::erase_if(mods, [this](const Mod& mod) { return mod.info.id == BASE_MOD || std::ranges::any_of(m_all_mods, [&mod](const Mod& own) { return own.info.id == mod.info.id; }); });
    return mods;
}

void GameUi::noteProblem(const std::string& problem) {
    if (!problem.empty() && std::ranges::find(m_problems, problem) == m_problems.end()) {
        m_problems.push_back(problem);
    }
}

void GameUi::readModsAgain() {
    m_is_loaded = false;
    load();
}

void GameUi::takeNewMods() {
    readModsAgain();
    if (m_mods_have_changed) {
        m_mods_have_changed();
    }
}

void GameUi::useHostMods(std::vector<Mod> mods) {
    load();
    m_host_mods = std::move(mods);
    reload();
}

void GameUi::useOwnMods() {
    if (m_host_mods) {
        m_host_mods.reset();
        reload();
    }
}

std::vector<Mod> GameUi::modsInUse() const {
    std::vector<std::string> problems;
    return modsInUse(problems);
}

std::vector<Mod> GameUi::modsInUse(std::vector<std::string>& problems) const {
    std::vector<Mod> used = m_own_mods;
    if (m_host_mods) {
        std::vector<Mod> all = withOwnVisuals(*m_host_mods, used);
        std::erase_if(all, [](const Mod& mod) { return mod.info.id == BASE_MOD; });
        std::ranges::copy_if(used, std::back_inserter(all), [](const Mod& mod) { return mod.info.id == BASE_MOD; });
        std::vector<std::string> order;
        std::ranges::transform(all, std::back_inserter(order), [](const Mod& mod) { return mod.info.id; });
        used = orderMods(std::move(all), problems, order);
        std::ranges::for_each(used, [this](Mod& mod) { takeOptions(mod, m_settings.mods, true); });
    }
    return used;
}

// Does nothing if they are the same mods as before, so that the scripts keep what they remember.
void GameUi::reload() {
    m_load_number++;
    std::vector<std::string> problems;
    const std::vector<Mod> used = modsInUse(problems);
    std::vector<UsedMod> now = usedMods(used);
    if (now == m_used && !now.empty()) {
        return;
    }
    m_used = std::move(now);
    addModLanguages(used, problems);
    for (const std::string& problem : problems) {
        LOG_ERROR("mods", "{}", problem);
    }
    problems.clear();
    m_scripts->load(used, problems);  // logs them itself
    std::ranges::for_each(problems, [this](const std::string& problem) { noteProblem(problem); });
    LOG_INFO("mods", "{} mods, {} pieces of the HUD", used.size(), m_scripts->hudNames().size());
}

void GameUi::drawHud(MenuPainter& painter, UiView view, const SDL_FRect& area, bool is_whole_window) {
    view.width = area.w * VIEW_HEIGHT / area.h;
    view.pixel = SCREEN_HEIGHT / area.h;
    painter.drawList(m_scripts->drawHud(view, is_whole_window), area);
}

void GameUi::setLauncherKnowledge(const DrawKnowledge& knowledge) {
    m_launcher_knowledge = &knowledge;
    if (!m_is_in_race) {
        useKnowledge(*m_launcher_knowledge);
    }
}

void GameUi::useKnowledge(const DrawKnowledge& knowledge) {
    m_knowledge = &knowledge;
    m_scripts->setKnowledge(m_knowledge);
}

void GameUi::enterRace(const DrawKnowledge& knowledge) {
    load();
    m_is_in_race = true;
    useKnowledge(knowledge);
    m_menus_before = std::exchange(m_scripts->openMenus(), {});
}

void GameUi::leaveRace() {
    m_is_in_race = false;
    m_race_actions = nullptr;
    m_scripts->openMenus() = std::move(m_menus_before);
    m_scripts->setRace(nullptr, {});
    useKnowledge(*m_launcher_knowledge);
    useModSettings();  // options that were set during the race
}
