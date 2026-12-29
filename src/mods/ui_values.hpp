// Functions that the program gives to ui.lua, such as setup.setTrack() of the race's page. They get and give plain values,
// so whoever writes one needs nothing of Lua:
//
//     ui.addFunction({"setup", "setPlayerCount", UiUse::COMMAND, [this](const UiArgs& args) {
//         setPlayerCount(args.whole(0, 1, MAX_SCREEN_PLAYERS));
//         return UiValue();
//     }});
#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <variant>
#include <vector>

class UiValue {
public:
    using List = std::vector<UiValue>;             // { 1, 2, 3 }
    using Fields = std::map<std::string, UiValue>;  // { name = "Axle" }

    UiValue() = default;  // nil
    UiValue(bool value) : m_value(value) {}
    UiValue(int value) : m_value(static_cast<double>(value)) {}
    UiValue(float value) : m_value(static_cast<double>(value)) {}
    UiValue(double value) : m_value(value) {}
    UiValue(const char* value) : m_value(std::string(value)) {}
    UiValue(std::string value) : m_value(std::move(value)) {}
    UiValue(List value) : m_value(std::move(value)) {}
    UiValue(Fields value) : m_value(std::move(value)) {}

    bool isNil() const { return std::holds_alternative<std::monostate>(m_value); }
    template <typename T>
    const T* get() const { return std::get_if<T>(&m_value); }

private:
    std::variant<std::monostate, bool, double, std::string, List, Fields> m_value;
};

// What a script gave to a function. A wrong value becomes an error in the script, with its file and line. Numbers count
// from 0.
class UiArgs {
public:
    UiArgs(std::string function, std::vector<UiValue> values) : m_function(std::move(function)), m_values(std::move(values)) {}

    std::size_t count() const { return m_values.size(); }
    bool isNil(std::size_t number = 0) const { return number >= m_values.size() || m_values[number].isNil(); }
    UiValue value(std::size_t number) const { return isNil(number) ? UiValue() : m_values[number]; }  // as it is
    std::string text(std::size_t number = 0) const;
    bool boolean(std::size_t number = 0) const;
    double number(std::size_t number = 0) const;
    int whole(std::size_t number, int least, int most) const;
    // The table { name = value } at `number`, which may only have `known` names.
    UiArgs fields(std::size_t number, const std::vector<std::string>& known) const;
    // One of its values, or nil.
    UiArgs field(const std::string& name) const;

    [[noreturn]] void fail(const std::string& problem) const;  // "setup.setTrack: <problem>"

private:
    [[noreturn]] void failNeeds(const std::string& what, std::size_t number) const;

    std::string m_function;
    std::vector<UiValue> m_values;
};

enum class UiUse {
    QUESTION,  // changes nothing: works at any time
    CHANGE,    // changes something, but works at any time too: also in an event of ui.lua
    COMMAND,   // only when the player does something in a menu, never while a picture is made
};

struct UiFunction {
    std::string module;
    std::string name;
    UiUse use = UiUse::QUESTION;
    std::function<UiValue(const UiArgs&)> run;
};
