// Reads the members of an object in a file that people edit: what is missing gets the usual value, and what is wrong or unknown is
// told as well. Each member that is asked for counts as known.
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "core/text_id.hpp"

class JsonFields {
public:
    // `where` is for the problems: "level_1.json, race 2".
    JsonFields(const Json* json, std::string where, std::vector<std::string>& problems) : m_where(std::move(where)), m_problems(problems) {
        m_object = json != nullptr ? json->as<Json::Object>() : nullptr;
        if (json != nullptr && m_object == nullptr) {
            tell("should be { \"name\": value }");
        }
    }

    const Json* child(std::string_view name) {
        m_known.emplace_back(name);
        if (m_object == nullptr) {
            return nullptr;
        }
        const auto found = std::ranges::find_if(*m_object, [name](const auto& member) { return member.first == name; });
        return found == m_object->end() ? nullptr : &found->second;
    }
    JsonFields fields(std::string_view name) { return {child(name), m_where + ", " + std::string(name), m_problems}; }
    // Empty if it isn't there.
    const Json::List& list(std::string_view name) {
        static const Json::List NOTHING;
        const Json* const json = child(name);
        const Json::List* const list = json != nullptr ? json->as<Json::List>() : nullptr;
        if (json != nullptr && list == nullptr) {
            tell(std::string(name) + " should be a list: [ ... ]");
        }
        return list != nullptr ? *list : NOTHING;
    }
    double number(std::string_view name, double usual, double least, double most) {
        const Json* const json = child(name);
        const double* const number = json != nullptr ? json->as<double>() : nullptr;
        if (number != nullptr && *number >= least && *number <= most) {
            return *number;
        }
        if (json != nullptr) {
            tell(std::string(name) + " should be a number from " + writtenNumber(least) + " to " + writtenNumber(most));
        }
        return usual;
    }
    long long whole(std::string_view name, long long usual, long long least, long long most) {
        return std::llround(number(name, static_cast<double>(usual), static_cast<double>(least), static_cast<double>(most)));
    }
    std::string text(std::string_view name) {
        const Json* const json = child(name);
        const std::string* const text = json != nullptr ? json->as<std::string>() : nullptr;
        if (json != nullptr && text == nullptr) {
            tell(std::string(name) + " should be a text in quotes");
        }
        return text != nullptr ? *text : "";
    }
    // Empty if there is none.
    TextId id(std::string_view name) {
        const std::string written = text(name);
        const std::optional<TextId> id = TextId::parse(written);
        if (!written.empty() && !id) {
            tell(std::string(name) + " should be a name like base:" + std::string(name) + "_something");
        }
        return id.value_or(TextId());
    }

    // After all were asked for: names nobody knows, such as misspelled ones.
    void tellUnknown() {
        for (std::size_t i = 0; m_object != nullptr && i < m_object->size(); i++) {
            const std::string& name = (*m_object)[i].first;
            if (std::ranges::find(m_known, name) == m_known.end()) {
                tell("there is no setting '" + name.substr(0, 50) + "'");
            }
        }
    }
    void tell(const std::string& problem) { m_problems.push_back(m_where + ": " + problem); }

private:
    static std::string writtenNumber(double number) {
        std::string text = writeJson({number});
        text.pop_back();  // the end of the line
        return text;
    }

    const Json::Object* m_object = nullptr;
    std::string m_where;
    std::vector<std::string>& m_problems;
    std::vector<std::string> m_known;
};
