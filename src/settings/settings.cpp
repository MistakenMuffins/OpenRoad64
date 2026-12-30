#include "settings.hpp"

#include <SDL3/SDL.h>

#include <charconv>
#include <format>
#include <map>
#include <optional>
#include <sstream>

#include "debug/log.hpp"

namespace {

struct TextSetting {
    const char* name;
    std::string Settings::*value;
};
constexpr TextSetting TEXTS[] = {
    {"rom", &Settings::rom_path},
    {"speakers", &Settings::speakers},
    {"language", &Settings::language},
    {"join_address", &Settings::join_address},
};

struct SwitchSetting {
    const char* name;
    bool Settings::*value;
};
constexpr SwitchSetting SWITCHES[] = {
    {"open_launcher", &Settings::open_launcher},
    {"background_input", &Settings::background_input},
    {"skip_intro", &Settings::skip_intro},
    {"check_updates", &Settings::check_updates},
    {"discord_presence", &Settings::discord_presence},
    {"fullscreen", &Settings::fullscreen},
    {"vsync", &Settings::vsync},
    {"show_frame_rate", &Settings::show_frame_rate},
    {"smooth_distance", &Settings::smooth_distance},
    {"new_clouds", &Settings::has_new_clouds},
    {"sky_turns", &Settings::sky_turns},
    {"sunlight", &Settings::has_sunlight},
    {"shadows", &Settings::has_shadows},
    {"always_show_cars", &Settings::always_show_cars},
    {"halos", &Settings::has_halos},
    {"background_sound", &Settings::background_sound},
    {"other_engines", &Settings::other_engines},
    {"vary_sounds", &Settings::vary_sounds},
    {"host_for_network", &Settings::host_for_network},
    {"allow_mod_downloads", &Settings::allow_mod_downloads},
    {"world_editor", &Settings::shows_world_editor},
    {"object_editor", &Settings::shows_object_editor},
    {"animation_maker", &Settings::shows_animation_maker},
    {"debug_panel", &Settings::has_debug_panel},
    {"lights_key", &Settings::has_lights_key},
    {"asset_viewer", &Settings::shows_viewer},
};

struct NumberSetting {
    const char* name;
    int Settings::*value;
    int lowest;
    int highest;
};
constexpr NumberSetting NUMBERS[] = {
    {"save_slots", &Settings::save_slots, 1, SAVE_SLOTS_MAX},
    {"hud", &Settings::hud, 0, 1},
    {"graphics_style", &Settings::graphics_style, 0, GRAPHICS_STYLE_COUNT - 1},
    {"window_width", &Settings::window_width, 640, 16384},
    {"window_height", &Settings::window_height, 480, 16384},
    {"internal_resolution", &Settings::internal_resolution, 0, 8},
    {"anti_aliasing", &Settings::anti_aliasing, 0, 8},
    {"aspect_ratio", &Settings::aspect_ratio, 0, ASPECT_COUNT - 1},
    {"texture_filter", &Settings::texture_filter, 0, 2},
    {"draw_distance", &Settings::draw_distance, 0, 2},
    {"detail_distance", &Settings::detail_distance, 0, 2},
    {"anisotropy", &Settings::anisotropy, 1, 16},
    {"volume", &Settings::volume, 0, VOLUME_MAX},
    {"music_volume_race", &Settings::music_volume_race, 0, VOLUME_MAX},
    {"music_volume_menu", &Settings::music_volume_menu, 0, VOLUME_MAX},
    {"songs", &Settings::songs, 0, SONG_CHOICE_COUNT - 1},
    {"speaker_setup", &Settings::speaker_setup, 0, SPEAKER_SETUP_COUNT - 1},
    {"host_port", &Settings::host_port, 1, 65535},
};

constexpr std::string_view BUG_PREFIX = "bug_";  // "bug_rear_ground_test=1"
constexpr const char* PLAYER_COUNT = "player_count";

// Nothing if it isn't just a number, or one that makes no sense.
std::optional<int> numberIn(const std::string& text, int lowest, int highest) {
    int number = 0;
    const char* const end = text.data() + text.size();
    const auto [rest, error] = std::from_chars(text.data(), end, number);
    const bool is_right = error == std::errc() && rest == end && number >= lowest && number <= highest;
    return is_right ? std::optional(number) : std::nullopt;
}

std::string deviceName(std::size_t player) { return "device" + std::to_string(player + 1); }  // "device1=0"
// "player_name", "player_name2": the first one has no number, as in files from when there was only one.
std::string playerNameName(std::size_t player) { return player == 0 ? "player_name" : "player_name" + std::to_string(player + 1); }

void readPlayers(Settings& settings, const std::string& name, const std::string& value) {
    if (name == PLAYER_COUNT) {
        settings.player_count = numberIn(value, 1, MAX_SCREEN_PLAYERS).value_or(settings.player_count);
    }
    for (std::size_t i = 0; i < settings.devices.size(); i++) {
        if (name == playerNameName(i)) {
            settings.player_names[i] = value;
        }
        if (name == deviceName(i)) {
            settings.devices[i] = numberIn(value, DEVICE_AUTOMATIC, DEVICE_COUNT - 1).value_or(settings.devices[i]);
        }
    }
}

void readSetting(Settings& settings, const std::string& name, const std::string& value) {
    for (const TextSetting& text : TEXTS) {
        if (name == text.name) {
            settings.*text.value = value;
        }
    }
    for (const SwitchSetting& on_off : SWITCHES) {
        if (name == on_off.name) {
            settings.*on_off.value = value == "1";
        }
    }
    for (const NumberSetting& number : NUMBERS) {
        if (name == number.name) {
            settings.*number.value = SDL_clamp(SDL_atoi(value.c_str()), number.lowest, number.highest);
        }
    }
    if (name.starts_with(BUG_PREFIX)) {
        if (const std::optional<OriginalBug> bug = findBug(std::string_view(name).substr(BUG_PREFIX.size()))) {
            settings.bugs.set(*bug, value == "1");
        }
    }
    readPlayers(settings, name, value);
    readControl(settings.controls, name, value);
}

using Lines = std::map<std::string, std::string>;  // by name

// What this program last read from the file or wrote to it.
std::map<std::string, Lines>& knownLines() {
    static std::map<std::string, Lines> s_known;
    return s_known;
}

std::map<std::string, ModSettings>& savedMods() {
    static std::map<std::string, ModSettings> s_saved;
    return s_saved;
}

Lines linesOf(const std::string& text) {
    Lines result;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (const size_t equals = line.find('='); equals != std::string::npos) {
            result[line.substr(0, equals)] = line.substr(equals + 1);
        }
    }
    return result;
}

Lines readLines(const std::string& file_path) {
    size_t size = 0;
    char* const text = static_cast<char*>(SDL_LoadFile(file_path.c_str(), &size));
    if (text == nullptr) {
        return {};
    }
    const Lines lines = linesOf(std::string(text, size));
    SDL_free(text);
    return lines;
}

std::string textOf(const Settings& settings) {
    std::ostringstream lines;
    for (const TextSetting& text : TEXTS) {
        lines << text.name << '=' << settings.*text.value << '\n';
    }
    for (const SwitchSetting& on_off : SWITCHES) {
        lines << on_off.name << '=' << (settings.*on_off.value ? 1 : 0) << '\n';
    }
    for (const NumberSetting& number : NUMBERS) {
        lines << number.name << '=' << settings.*number.value << '\n';
    }
    for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
        lines << BUG_PREFIX << settingName(info.bug) << '=' << (settings.bugs.has(info.bug) ? 1 : 0) << '\n';
    }
    lines << PLAYER_COUNT << '=' << settings.player_count << '\n';
    for (std::size_t i = 0; i < settings.devices.size(); i++) {
        lines << deviceName(i) << '=' << settings.devices[i] << '\n';
        lines << playerNameName(i) << '=' << settings.player_names[i] << '\n';
    }
    lines << writeControls(settings.controls);
    return lines.str();
}

// Under another name first, so that nobody ever reads half a file.
bool replaceFile(const std::string& file_path, const std::string& text) {
    const std::string unfinished = std::format("{}.{:x}.new", file_path, SDL_GetPerformanceCounter());
    if (SDL_SaveFile(unfinished.c_str(), text.data(), text.size()) && SDL_RenamePath(unfinished.c_str(), file_path.c_str())) {
        return true;
    }
    std::string reason = SDL_GetError();
    if (const size_t path = reason.find(unfinished); path != std::string::npos) {
        reason.replace(path, unfinished.size(), file_path);
    }
    SDL_RemovePath(unfinished.c_str());
    SDL_SetError("%s", reason.c_str());
    return false;
}

}  // namespace

Settings loadSettings(const std::string& file_path) {
    Settings settings;
    const Lines lines = readLines(file_path);
    for (const auto& [name, value] : lines) {
        readOldControl(settings.controls, name, value);
    }
    for (const auto& [name, value] : lines) {
        readSetting(settings, name, value);
    }
    leaveTakenDefaults(settings.controls, [&](const std::string& name) { return lines.contains(name); });
    knownLines()[file_path] = lines;
    settings.mods = savedMods()[file_path] = loadModSettings(modSettingsPath(file_path));
    return settings;
}

bool saveSettings(const std::string& file_path, const Settings& settings) {
    const std::string wanted = textOf(settings);
    const Lines own = linesOf(wanted);
    const Lines in_file = readLines(file_path);
    Lines& known = knownLines()[file_path];
    std::string text;
    std::istringstream order(wanted);
    for (std::string line; std::getline(order, line);) {
        const std::string name = line.substr(0, line.find('='));
        const auto before = known.find(name);
        const auto there = in_file.find(name);
        const bool is_changed = before == known.end() || before->second != own.at(name);
        text += name + '=' + (is_changed || there == in_file.end() ? own.at(name) : there->second) + '\n';
    }
    if (!replaceFile(file_path, text)) {
        // The reason names the whole path, which can hold the player's name.
        std::string reason = SDL_GetError();
        for (size_t path = reason.find(file_path); path != std::string::npos; path = reason.find(file_path)) {
            reason.replace(path, file_path.size(), "the file");
        }
        LOG_WARNING("settings", "couldn't save the settings: {}", reason);
        return false;
    }
    known = own;
    ModSettings& saved = savedMods()[file_path];
    if (settings.mods == saved) {
        return true;
    }
    saved = settings.mods;
    return saveModSettings(modSettingsPath(file_path), settings.mods);
}
