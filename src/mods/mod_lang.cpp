#include "mods/mod_lang.hpp"

#include <atomic>
#include <thread>

#include "core/lang.hpp"
#include "core/text_id.hpp"

namespace {

constexpr std::string_view FOLDER = "lang/";
constexpr std::string_view ENDING = ".json";

std::atomic<std::thread::id> s_language_thread;

}  // namespace

void addModLanguages(const std::vector<Mod>& mods, std::vector<std::string>& problems) {
    s_language_thread = std::this_thread::get_id();
    for (const Mod& mod : mods) {
        for (const auto& [path, contents] : mod.files) {
            if (!path.starts_with(FOLDER) || !path.ends_with(ENDING)) {
                continue;
            }
            const std::string code = path.substr(FOLDER.size(), path.size() - FOLDER.size() - ENDING.size());
            std::string error = "the file's name must be a language, such as en.json";
            if (!isSafeName(code) || !addLangFile(code, contents, error)) {
                problems.push_back(mod.info.id + "/" + path + ": " + error);
            }
        }
    }
}

bool isLanguageThread() {
    return s_language_thread.load() == std::this_thread::get_id();
}
