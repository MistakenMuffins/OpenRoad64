// Every word the player sees comes from here, by its key:
//
//     langText("menu.start")
//     langText("hud.place", {{"place", "3"}, {"count", "14"}})      "Place {place} of {count}"
//
// The words are in lang/<code>.json, such as lang/en.json; mods bring their own files. A key that
// the chosen language doesn't have is shown in English, and if that is missing too, the key itself.
// Use all of this on the main thread only.
#pragma once

#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

struct LangArg {
    std::string_view name;
    std::string_view value;
};

struct Language {
    std::string code;  // "en", "de", "pt_br": the file's name
    std::string name;  // in the language itself, from its key "language.name"
};

std::string langText(std::string_view key, std::initializer_list<LangArg> args = {});

// Adds the texts of one JSON file. Later files win, so mods can change words. False if the file is
// broken; `error` says why, and nothing of it is used.
bool addLangFile(std::string_view code, std::string_view json_text, std::string& error);

// Forgets every text, before loading them all again.
void clearLanguages();

// Works at once, also while the game runs. False if there is no such language; then nothing changes.
bool chooseLanguage(std::string_view code);
const std::string& currentLanguage();
std::vector<Language> languages();
