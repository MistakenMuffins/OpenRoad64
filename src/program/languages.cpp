#include "languages.hpp"

#include <SDL3/SDL.h>

#include "core/lang.hpp"
#include "crash_message.hpp"
#include "debug/log.hpp"

namespace {

// Only what has to be readable when lang/en.json itself is missing or broken; the file wins. Anything
// else then shows as its key. The crash message has its own, as it must work even before this.
constexpr const char* BUILT_IN_ENGLISH = R"({
    "language.name": "English",
    "startup.failed": "Couldn't start",
    "startup.no_window": "Couldn't open a window",
    "startup.bad_language_file": "Couldn't read {file}. The log says why."
})";

bool loadLanguage(const std::string& path, const std::string& code) {
    std::string error;
    size_t size = 0;
    char* const text = static_cast<char*>(SDL_LoadFile(path.c_str(), &size));
    const bool loaded = text != nullptr && addLangFile(code, {text, size}, error);
    if (text == nullptr) {
        error = "the file can't be read";
    }
    SDL_free(text);
    if (!loaded) {
        LOG_ERROR("lang", "lang/{}.json: {}", code, error);
    }
    return loaded;
}

}  // namespace

std::string loadLanguages(const std::string& folder) {
    std::string error;
    clearLanguages();
    addLangFile("en", BUILT_IN_ENGLISH, error);

    // English by name, so that it is missed if it isn't there.
    std::string broken = loadLanguage(folder + "/en.json", "en") ? "" : "lang/en.json";
    int count = 0;
    char** const names = SDL_GlobDirectory(folder.c_str(), "*.json", 0, &count);
    for (int i = 0; i < count; i++) {
        const std::string name = names[i];
        const std::string code = name.substr(0, name.size() - 5);
        if (code != "en" && !loadLanguage(folder + "/" + name, code) && broken.empty()) {
            broken = "lang/" + name;
        }
    }
    SDL_free(names);
    return broken.empty() ? "" : langText("startup.bad_language_file", {{"file", broken}});
}

void useLanguage(const std::string& code) {
    if (!chooseLanguage(code)) {
        LOG_WARNING("lang", "there is no language {}", code);
        chooseLanguage("en");
    }
    LOG_INFO("lang", "language: {}", currentLanguage());
    translateCrashMessage();
}
