#include "lang.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <utility>

#include "../debug/log.hpp"
#include "json.hpp"

namespace {

constexpr std::string_view ENGLISH = "en";  // always there, as every other language falls back on it

using Texts = std::map<std::string, std::string, std::less<>>;

std::map<std::string, Texts, std::less<>> s_languages;
std::string s_current(ENGLISH);
std::set<std::string> s_reported;  // problems already in the log; the texts are asked for every frame

void warnOnce(std::string problem) {
    const auto [place, is_new] = s_reported.insert(std::move(problem));
    if (is_new) {
        LOG_WARNING("lang", "{}", *place);
    }
}

// "thrash.race" is one. "Hollow loop", the name of a mod's track, is itself what is shown.
bool isKey(std::string_view text) { return text.find(' ') == std::string_view::npos; }

const std::string* findText(std::string_view code, std::string_view key) {
    const auto language = s_languages.find(code);
    if (language == s_languages.end()) {
        return nullptr;
    }
    const auto text = language->second.find(key);
    return text != language->second.end() ? &text->second : nullptr;
}

// Puts the values in. What isn't a placeholder we have a value for stays as it is.
std::string fillIn(std::string_view key, std::string_view text, std::initializer_list<LangArg> args) {
    std::string result;
    while (!text.empty()) {
        const std::size_t open = text.find('{');
        result += text.substr(0, open);
        if (open == std::string_view::npos) {
            break;
        }
        text.remove_prefix(open);
        const std::size_t close = text.find('}');
        const std::string_view name = close != std::string_view::npos ? text.substr(1, close - 1) : "";
        const auto arg = std::find_if(args.begin(), args.end(), [name](const LangArg& a) { return a.name == name; });
        if (close != std::string_view::npos && arg != args.end()) {
            result += arg->value;
            text.remove_prefix(close + 1);
        } else {
            warnOnce(std::format("the text {} has a placeholder that is unknown or not closed: {}", key, text));
            result += '{';
            text.remove_prefix(1);
        }
    }
    return result;
}

// "line 12: " for the place that gives the key its value, if it is found.
std::string lineOfKey(std::string_view json_text, std::string_view key) {
    const std::string quoted = '"' + std::string(key) + '"';
    for (std::size_t at = json_text.find(quoted); at != std::string_view::npos; at = json_text.find(quoted, at + 1)) {
        const std::size_t after = json_text.find_first_not_of(" \t\r\n", at + quoted.size());
        if (after != std::string_view::npos && json_text[after] == ':') {
            const std::string_view before = json_text.substr(0, at);
            return std::format("line {}: ", 1 + std::count(before.begin(), before.end(), '\n'));
        }
    }
    return "";
}

}  // namespace

std::string langText(std::string_view key, std::initializer_list<LangArg> args) {
    const std::string* text = findText(s_current, key);
    if (text == nullptr) {
        if (isKey(key)) {
            warnOnce(std::format("the language {} has no text {}", s_current, key));
        }
        text = findText(ENGLISH, key);
    }
    return text != nullptr ? fillIn(key, *text, args) : std::string(key);
}

bool addLangFile(std::string_view code, std::string_view json_text, std::string& error) {
    const std::optional<Json> json = parseJson(json_text, error);
    if (!json) {
        return false;
    }
    const auto* members = json->as<Json::Object>();
    if (members == nullptr) {
        error = "line 1: a language file is an object: { \"key\": \"text\" }";
        return false;
    }
    Texts texts;
    for (const auto& [key, value] : *members) {
        const auto* text = value.as<std::string>();
        if (text == nullptr) {
            error = std::format("{}the text of \"{}\" has to be in quotes", lineOfKey(json_text, key), key);
            return false;
        }
        texts.emplace(key, *text);
    }
    texts.merge(s_languages[std::string(code)]);  // keeps the new text where both have one
    s_languages[std::string(code)] = std::move(texts);
    return true;
}

// Keeps the choice, so that after loading again the player still has the same language.
void clearLanguages() {
    s_languages.clear();
    s_reported.clear();
}

bool chooseLanguage(std::string_view code) {
    if (code != ENGLISH && !s_languages.contains(code)) {
        return false;
    }
    s_current = code;
    return true;
}

const std::string& currentLanguage() {
    return s_current;
}

// English first, then in the order of their names.
std::vector<Language> languages() {
    std::vector<Language> found = {{std::string(ENGLISH), "English"}};
    for (const auto& [code, texts] : s_languages) {
        const std::string* const name = findText(code, "language.name");
        if (code != ENGLISH) {
            found.push_back({code, name != nullptr ? *name : code});
        } else if (name != nullptr) {
            found[0].name = *name;
        }
    }
    std::sort(found.begin() + 1, found.end(), [](const Language& a, const Language& b) { return a.name < b.name; });
    return found;
}
