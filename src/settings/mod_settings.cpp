#include "settings/mod_settings.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include "core/json.hpp"
#include "core/text_id.hpp"
#include "debug/log.hpp"

namespace fs = std::filesystem;

namespace {

fs::path pathOf(const std::string& text) { return std::u8string(text.begin(), text.end()); }

std::vector<std::string> readNames(const Json* json) {
    std::vector<std::string> names;
    if (const Json::List* const list = json != nullptr ? json->as<Json::List>() : nullptr) {
        for (const Json& entry : *list) {
            const std::string* const name = entry.as<std::string>();
            if (name != nullptr && isSafeName(*name) && std::ranges::find(names, *name) == names.end()) {
                names.push_back(*name);
            }
        }
    }
    return names;
}

Json writeNames(const std::vector<std::string>& names) {
    Json::List list;
    std::ranges::transform(names, std::back_inserter(list), [](const std::string& name) { return Json{name}; });
    return {list};
}

const Json::Object& membersOf(const Json* json) {
    static const Json::Object s_none;
    const Json::Object* const object = json != nullptr ? json->as<Json::Object>() : nullptr;
    return object != nullptr ? *object : s_none;
}

ModButton readButton(const Json& json) {
    ModButton button;
    if (const Json* const key = json.find("key"); key != nullptr && key->as<std::string>() != nullptr) {
        button.key = SDL_GetScancodeFromName(key->as<std::string>()->c_str());
    }
    if (const Json* const pad = json.find("gamepad"); pad != nullptr && pad->as<std::string>() != nullptr) {
        button.pad = padFromText(*pad->as<std::string>());
    }
    return button;
}

}  // namespace

bool ModSettings::isOn(const std::string& mod) const { return mod == "base" || std::ranges::find(off, mod) == off.end(); }

void ModSettings::switchMod(const std::string& mod, bool is_on) {
    std::erase(off, mod);
    if (!is_on) {
        off.push_back(mod);
    }
}

std::string modSettingsPath(const std::string& settings_path) {
    const std::u8string path = pathOf(settings_path).replace_filename("mod_settings.json").generic_u8string();
    return {path.begin(), path.end()};
}

ModSettings loadModSettings(const std::string& path) {
    ModSettings settings;
    std::ifstream file(pathOf(path), std::ios::binary);
    if (!file) {
        return settings;
    }
    std::ostringstream text;
    text << file.rdbuf();
    std::string error;
    const std::optional<Json> json = parseJson(text.str(), error);
    if (!json) {
        LOG_WARNING("settings", "mod_settings.json isn't used: {}", error);
        return settings;
    }
    settings.order = readNames(json->find("order"));
    settings.off = readNames(json->find("off"));
    for (const auto& [name, value] : membersOf(json->find("options"))) {
        if (value.as<std::string>() != nullptr && TextId::parse(name)) {
            settings.options[name] = *value.as<std::string>();
        }
    }
    const Json* const players = json->find("buttons");
    const Json::List* const list = players != nullptr ? players->as<Json::List>() : nullptr;
    for (std::size_t player = 0; list != nullptr && player < std::min(list->size(), settings.buttons.size()); player++) {
        for (const auto& [name, value] : membersOf(&(*list)[player])) {
            if (TextId::parse(name)) {
                settings.buttons[player][name] = readButton(value);
            }
        }
    }
    return settings;
}

bool saveModSettings(const std::string& path, const ModSettings& settings) {
    Json::Object options;
    for (const auto& [name, value] : settings.options) {
        options.emplace_back(name, Json{value});
    }
    Json::List players;
    for (const auto& buttons : settings.buttons) {
        Json::Object entry;
        for (const auto& [name, button] : buttons) {
            entry.emplace_back(name, Json{Json::Object{{"key", {std::string(SDL_GetScancodeName(button.key))}}, {"gamepad", {padToText(button.pad)}}}});
        }
        players.push_back({entry});
    }
    const std::string text = writeJson({Json::Object{{"order", writeNames(settings.order)}, {"off", writeNames(settings.off)}, {"options", {options}}, {"buttons", {players}}}});
    // Under another name first, so that it is never there only in part.
    const fs::path place = pathOf(path);
    fs::path unfinished = place;
    unfinished += ".part";
    std::ofstream file(unfinished, std::ios::binary);
    file << text;
    file.close();
    std::error_code error;
    if (file) {
        fs::rename(unfinished, place, error);
    }
    if (!file || error) {
        LOG_WARNING("settings", "couldn't save mod_settings.json");
        return false;
    }
    return true;
}

std::vector<Mod> arrangeMods(std::vector<Mod> mods, const ModSettings& settings) {
    std::vector<std::string> ignored;
    std::vector<Mod> ordered = orderMods(mods, ignored, settings.order);
    std::vector<std::string> done = idsOf(ordered);
    for (const std::string& id : settings.order) {
        const auto mod = std::ranges::find(mods, id, [](const Mod& known) { return known.info.id; });
        if (mod != mods.end() && std::ranges::find(done, id) == done.end()) {
            ordered.push_back(*mod);
            done.push_back(id);
        }
    }
    std::ranges::copy_if(mods, std::back_inserter(ordered), [&done](const Mod& mod) { return std::ranges::find(done, mod.info.id) == done.end(); });
    return ordered;
}

std::vector<Mod> chooseMods(std::vector<Mod> mods, const ModSettings& settings, std::vector<std::string>& problems) {
    std::erase_if(mods, [&settings](const Mod& mod) { return !settings.isOn(mod.info.id); });
    mods = orderMods(std::move(mods), problems, settings.order);
    std::ranges::for_each(mods, [&settings](Mod& mod) { takeOptions(mod, settings, false); });
    return mods;
}

void takeOptions(Mod& mod, const ModSettings& settings, bool only_personal) {
    for (const ModOption& option : mod.options) {
        if (only_personal && !isPersonal(mod, option)) {
            continue;
        }
        const auto chosen = settings.options.find(mod.info.id + ":" + option.id);
        if (chosen != settings.options.end()) {
            mod.chosen[option.id] = chosen->second;
        } else {
            mod.chosen.erase(option.id);
        }
    }
}

ModButton buttonOf(const ModSettings& settings, int player, const std::string& mod, const ModInput& input) {
    const auto& own = settings.buttons[static_cast<std::size_t>(player)];
    if (const auto found = own.find(mod + ":" + input.id); found != own.end()) {
        return found->second;
    }
    ModButton button;
    if (player == 0 && !input.key.empty()) {
        button.key = SDL_GetScancodeFromName(input.key.c_str());
        button.key = isReserved(button.key) ? SDL_SCANCODE_UNKNOWN : button.key;
    }
    button.pad = padFromText(input.pad);
    return button;
}
