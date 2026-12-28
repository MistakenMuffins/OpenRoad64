// Languages: finding texts, filling them in, broken files; and that the source and lang/en.json
// have the same keys.
#include "core/lang.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "../check_test.hpp"
#include "core/json.hpp"
#include "debug/log.hpp"
#include "game/original_bugs.hpp"

namespace {

std::vector<std::string> s_warnings;

bool isRefused(const char* json_text, const char* reason) {
    std::string error;
    const bool added = addLangFile("en", json_text, error);
    std::printf("      %s\n", error.c_str());
    return !added && error.find(reason) != std::string::npos;
}

void testTexts() {
    std::string error;
    expect(currentLanguage() == "en" && languages().size() == 1, "English is there from the start");
    expect(langText("a.b") == "a.b", "without any file a text is its key");
    addLangFile("en", R"({"language.name": "English", "hi": "Hi", "only": "Only here", "place": "{n} of {all}"})",
                error);
    expect(addLangFile("de", R"({"language.name": "Deutsch", "hi": "Hallo", "place": "Von {all} der {n}."})", error),
           "a good file is taken");
    addLangFile("cs", R"({"language.name": "Cestina"})", error);

    const std::vector<Language> all = languages();
    expect(all.size() == 3 && all[0].code == "en" && all[1].name == "Cestina" && all[2].name == "Deutsch",
           "English comes first, then by name");
    expect(langText("hi") == "Hi" && chooseLanguage("de") && langText("hi") == "Hallo", "the language changes at once");
    expect(langText("place", {{"n", "3"}, {"all", "14"}}) == "Von 14 der 3.", "placeholders can be in any order");
    expect(!chooseLanguage("xx") && currentLanguage() == "de", "an unknown language changes nothing");

    s_warnings.clear();
    expect(langText("only") == "Only here" && langText("only") == "Only here", "what is missing is in English");
    expect(langText("nowhere") == "nowhere" && langText("nowhere") == "nowhere", "or else it is the key");
    expect(s_warnings.size() == 2, "each missing text is logged once");

    addLangFile("de", R"({"hi": "Moin"})", error);
    expect(langText("hi") == "Moin" && langText("language.name") == "Deutsch", "a later file wins, the rest stays");
    clearLanguages();
    expect(langText("hi") == "hi" && languages().size() == 1, "clearLanguages() forgets the texts");
    expect(currentLanguage() == "de", "but not the choice, for loading them again");
    chooseLanguage("en");
}

void testPlaceholders() {
    std::string error;
    clearLanguages();
    addLangFile("en", R"({"a": "x {nope} y", "b": "x {n", "c": "}{}{{n}}", "d": "{n}{n}", "e": "{", "f": "{x {n}!"})",
                error);
    expect(langText("a", {{"n", "1"}}) == "x {nope} y", "an unknown placeholder stays");
    expect(langText("b", {{"n", "1"}}) == "x {n", "an unclosed one too");
    expect(langText("c", {{"n", "1"}}) == "}{}{1}", "odd braces lose nothing");
    expect(langText("d", {{"n", "{n}"}}) == "{n}{n}", "a value isn't filled in again");
    expect(langText("e") == "{" && langText("f", {{"n", "1"}}) == "{x 1!", "an open brace doesn't eat the next one");
}

void testBrokenFiles() {
    std::string error;
    clearLanguages();
    addLangFile("en", R"({"hi": "Hi"})", error);
    expect(isRefused("{\n\"hi\": \"New\",\n\"b\": \"B\"\n\"c\": \"C\"}", "line 4"), "a missing comma, with its line");
    expect(isRefused("{\"hi\": \"New\",\n\n\"b\": 5}", "line 3: "), "a number as a text, with its line");
    expect(isRefused("{\"hi\": \"New\",\n\"hi\": \"Two\"}", "line 2"), "the same key twice");
    expect(isRefused("[]", "line 1") && isRefused("", "line 1"), "a list, and an empty file");
    expect(langText("hi") == "Hi", "nothing of a broken file is used");
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

struct Literal {
    std::string text;
    bool in_lang_text;  // it is the first thing in langText(...)
};

// The strings in C++ or Lua source, without those in comments and includes. Raw strings, R"(...)", are skipped.
std::vector<Literal> findLiterals(const std::string& source, std::string_view comment) {
    std::vector<Literal> found;
    std::size_t at = 0;
    const auto skipPast = [&](const char* end, std::size_t from) {
        const std::size_t place = source.find(end, from);
        at = place == std::string::npos ? source.size() : place + std::string_view(end).size();
    };
    while (at < source.size()) {
        const std::string_view rest = std::string_view(source).substr(at);
        if (rest.starts_with(comment) || rest.starts_with("#include")) {
            skipPast("\n", at);
        } else if (rest.starts_with("/*")) {
            skipPast("*/", at + 2);
        } else if (rest.starts_with("R\"(")) {
            skipPast(")\"", at);
        } else if (rest.starts_with("'\"'") || rest.starts_with("'\\\"'")) {
            skipPast("\"'", at);
        } else if (rest[0] == '"') {
            std::size_t end = at + 1;
            while (end < source.size() && source[end] != '"') {
                end += source[end] == '\\' ? 2 : 1;
            }
            const bool in_lang_text = std::string_view(source).substr(0, at).ends_with("langText(");
            found.push_back({source.substr(at + 1, end - at - 1), in_lang_text});
            at = end + 1;
        } else {
            at++;
        }
    }
    return found;
}

// Keys have to be whole in the source, not put together from parts: then this test sees them, and
// a search for a key finds where it is used.
void testKeysInSource() {
    constexpr const char* KEY_LETTERS = "abcdefghijklmnopqrstuvwxyz0123456789_.";
    const std::filesystem::path port = PORT_FOLDER;
    std::string error;
    const std::optional<Json> json = parseJson(readFile(port / "lang/en.json"), error);
    const Json::Object* const members = json ? json->as<Json::Object>() : nullptr;
    expect(members != nullptr, "lang/en.json can be read");
    if (members == nullptr) {
        return;
    }
    std::map<std::string, bool> used;  // by key
    std::set<std::string> groups;      // "settings." of "settings.on"
    for (const auto& [key, text] : *members) {
        used[key] = false;
        groups.insert(key.substr(0, key.find('.') + 1));
    }

    // The names and helps of the original's bugs are the only keys that are put together, from the list itself.
    constexpr const char* BUG_KEYS = "bugs.";
    bool all_there = true;
    for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
        const std::string name = BUG_KEYS + settingName(info.bug);
        for (const std::string& key : {name, name + ".help"}) {
            if (const auto place = used.find(key); place != used.end()) {
                place->second = true;
            } else {
                std::printf("      \"%s\" isn't in lang/en.json\n", key.c_str());
                all_there = false;
            }
        }
    }
    expect(all_there, "every bug has a name and a help");

    std::vector<std::filesystem::path> files;
    for (const char* const folder : {"src", "mods/base"}) {
        for (const auto& entry : std::filesystem::recursive_directory_iterator(port / folder)) {
            files.push_back(entry.path());
        }
    }
    for (const std::filesystem::path& path : files) {
        const std::string type = path.extension().string();
        if (type != ".cpp" && type != ".hpp" && type != ".lua") {
            continue;
        }
        for (const Literal& literal : findLiterals(readFile(path), type == ".lua" ? "--" : "//")) {
            const std::string& text = literal.text;
            const std::size_t dot = text.find('.');
            const bool looks_like_key = dot != std::string::npos && groups.contains(text.substr(0, dot + 1)) &&
                                        text.find_first_not_of(KEY_LETTERS) == std::string::npos &&
                                        text != "settings.txt" && text != "world.json" && !text.ends_with(".lua") && text != BUG_KEYS;
            if (const auto key = used.find(text); key != used.end()) {
                key->second = true;
            } else if (looks_like_key || (literal.in_lang_text && !text.empty())) {
                const std::string file = path.filename().string();
                std::printf("      %s: \"%s\" isn't in lang/en.json\n", file.c_str(), text.c_str());
                all_there = false;
            }
        }
    }
    expect(all_there, "every key in the source is in lang/en.json");

    bool all_used = true;
    for (const auto& [key, is_used] : used) {
        if (!is_used) {
            std::printf("      \"%s\" is used nowhere\n", key.c_str());
            all_used = false;
        }
    }
    expect(all_used, "every key in lang/en.json is used");
    std::printf("      %d texts\n", static_cast<int>(used.size()));
}

}  // namespace

int main() {
    addLogListener([](const LogRecord& record) { s_warnings.emplace_back(record.message); });
    testTexts();
    testPlaceholders();
    testBrokenFiles();
    testKeysInSource();
    return finishTest("lang_test");
}
