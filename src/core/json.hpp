// Reads and writes JSON: language files, mod descriptions, settings and saved games. Safe with files from strangers.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

struct Json {
    using List = std::vector<Json>;
    using Object = std::vector<std::pair<std::string, Json>>;  // in the file's order

    std::variant<std::nullptr_t, bool, double, std::string, List, Object> value;

    // The value if it is of that type, else null: json.as<std::string>().
    template <typename T>
    const T* as() const {
        return std::get_if<T>(&value);
    }
    // The member of an object, or null.
    const Json* find(std::string_view name) const;
};

// Null if it isn't valid; `error` then says what is wrong and in which line. The text is UTF-8. The
// same name twice in an object is an error too, because one of the two would silently be lost.
std::optional<Json> parseJson(std::string_view text, std::string& error);

// With a line for each member. parseJson() gives the same value again.
std::string writeJson(const Json& json);
