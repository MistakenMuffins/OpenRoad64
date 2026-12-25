#include "settings.hpp"

#include <SDL3/SDL.h>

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
};

struct SwitchSetting {
    const char* name;
    bool Settings::*value;
};
constexpr SwitchSetting SWITCHES[] = {
    {"open_launcher", &Settings::open_launcher},
    {"background_input", &Settings::background_input},
    {"skip_intro", &Settings::skip_intro},
    {"fullscreen", &Settings::fullscreen},
    {"vsync", &Settings::vsync},
    {"show_frame_rate", &Settings::show_frame_rate},
    {"smooth_distance", &Settings::smooth_distance},
    {"rumble", &Settings::rumble},
    {"background_sound", &Settings::background_sound},
};

struct NumberSetting {
    const char* name;
    int Settings::*value;
    int lowest;
    int highest;
};
constexpr NumberSetting NUMBERS[] = {
    {"save_slots", &Settings::save_slots, 1, SAVE_SLOTS_MAX},
    {"window_width", &Settings::window_width, 640, 16384},
    {"window_height", &Settings::window_height, 480, 16384},
    {"internal_resolution", &Settings::internal_resolution, 0, 8},
    {"anti_aliasing", &Settings::anti_aliasing, 0, 8},
    {"aspect_ratio", &Settings::aspect_ratio, 0, 1},
    {"texture_filter", &Settings::texture_filter, 0, 2},
    {"draw_distance", &Settings::draw_distance, 0, 2},
    {"detail_distance", &Settings::detail_distance, 0, 2},
    {"anisotropy", &Settings::anisotropy, 1, 16},
    {"volume", &Settings::volume, 0, VOLUME_MAX},
};

constexpr std::string_view BUG_PREFIX = "bug_";  // "bug_rear_ground_test=1"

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
    readControl(settings.controls, name, value);
}

}  // namespace

Settings loadSettings(const std::string& file_path) {
    Settings settings;
    size_t size = 0;
    char* text = static_cast<char*>(SDL_LoadFile(file_path.c_str(), &size));
    if (text == nullptr) {
        return settings;
    }
    std::istringstream lines(std::string(text, size));
    SDL_free(text);

    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const size_t equals = line.find('=');
        if (equals != std::string::npos) {
            readSetting(settings, line.substr(0, equals), line.substr(equals + 1));
        }
    }
    return settings;
}

bool saveSettings(const std::string& file_path, const Settings& settings) {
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
    lines << writeControls(settings.controls);
    const std::string text = lines.str();
    if (!SDL_SaveFile(file_path.c_str(), text.data(), text.size())) {
        // The reason names the whole path, which can hold the player's name.
        std::string reason = SDL_GetError();
        const size_t path = reason.find(file_path);
        if (path != std::string::npos) {
            reason.replace(path, file_path.size(), "settings.txt");
        }
        LOG_WARNING("settings", "couldn't save the settings: {}", reason);
        return false;
    }
    return true;
}
