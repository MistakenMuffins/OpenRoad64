// What a mod says about itself in its mod.json: who it is, which mods it goes with, and the options and buttons that the launcher
// shows for it. The same text describes it when it is sent to another PC.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

struct Mod;

enum class OptionKind { SWITCH, CHOICE, NUMBER, TEXT };

// A switch is a bool, a number a double, a choice and a text a string.
using OptionValue = std::variant<bool, double, std::string>;

struct OptionChoice {
    std::string value;
    std::string label_key;
    bool operator==(const OptionChoice&) const = default;
};

// Something that the player can set.
struct ModOption {
    std::string id = {};  // a safe name: "my_mod:laps" is its full one
    std::string label_key = {}, help_key = {};  // the words are in the mod's lang files
    OptionKind kind = OptionKind::SWITCH;
    OptionValue usual = false;          // "default"
    std::vector<OptionChoice> choices = {};  // of a CHOICE
    double min = 0, max = 1, step = 1;  // of a NUMBER
    bool is_personal = false;           // changes only what this player sees; else everybody in a race has the host's value
    bool operator==(const ModOption&) const = default;
};

// A button of the mod's own, for each player.
struct ModInput {
    std::string id;  // "my_mod:horn" is its full name
    std::string label_key;
    std::string key, pad;  // what it is at first, as in the settings: "H", "left_stick". Empty: nothing
    bool operator==(const ModInput&) const = default;
};

constexpr std::size_t MAX_OPTION_TEXT = 200;            // bytes
constexpr std::size_t MAX_DESCRIPTION_BYTES = 1024 * 1024;

// Empty if all is well, else what is wrong.
std::string readDescription(std::string_view text, Mod& mod);
std::string findDescriptionProblem(const Mod& mod);
// Always in the same way, so that the same mod is the same bytes on every PC.
std::string writeDescription(const Mod& mod);

// The value as this option can have it; nothing if it can't. A number goes to the nearest step.
std::optional<OptionValue> fitOption(const ModOption& option, const OptionValue& value);
// For files: "on", "3.5", "Bo". Nothing if it is no value of that option.
std::string optionToText(const OptionValue& value);
std::optional<OptionValue> optionFromText(const ModOption& option, std::string_view text);
