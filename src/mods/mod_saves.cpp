#include "mods/mod_saves.hpp"

#include <chrono>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <system_error>

#include "debug/log.hpp"

namespace fs = std::filesystem;

namespace {

using Clock = std::chrono::steady_clock;
constexpr std::chrono::seconds BETWEEN_WRITES{5};

struct Entry {
    Json value;
    std::size_t size = 0;  // of its text in the file, about
};
struct ModSave {
    std::map<std::string, Entry> entries;
    std::size_t size = 0;
    bool has_changed = false;
    std::optional<Clock::time_point> last_write;
};
struct ModSaves {
    std::mutex mutex;
    fs::path folder;
    std::map<std::string, ModSave> of_mods;  // those that somebody has asked for
};
ModSaves& allSaves() {
    static ModSaves s_saves;
    return s_saves;
}

// "mod_" also because Windows can't have a file called con.json.
fs::path pathOf(const fs::path& folder, const std::string& mod, const char* ending) { return folder / ("mod_" + mod + ending); }

Entry entryOf(const std::string& key, const Json& value) { return {value, key.size() + writeJson(value).size()}; }

// Nothing if there is no such file; an error if it can't be used.
std::optional<Json> readFile(const fs::path& path, std::string& error) {
    std::error_code problem;
    const std::uintmax_t size = fs::file_size(path, problem);
    if (problem) {
        return std::nullopt;
    }
    if (size > 2 * MAX_MOD_SAVE) {  // with its spaces it is a little longer than counted
        error = "it is too large";
        return std::nullopt;
    }
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    std::optional<Json> json = parseJson(text.str(), error);
    if (json && json->as<Json::Object>() == nullptr) {
        error = "it is no list of names and values";
        return std::nullopt;
    }
    return json;
}

ModSave readSave(const fs::path& folder, const std::string& mod) {
    ModSave save;
    if (folder.empty()) {
        return save;
    }
    std::string error;
    const std::optional<Json> json = readFile(pathOf(folder, mod, ".json"), error);
    if (!error.empty()) {
        // Put aside, so that the next one doesn't take its place.
        std::error_code problem;
        fs::rename(pathOf(folder, mod, ".json"), pathOf(folder, mod, ".damaged.json"), problem);
        LOG_WARNING("mods", "what {} has saved can't be read and is now in mod_{}.damaged.json: {}", mod, mod, error);
    }
    if (!json) {
        return save;
    }
    for (const auto& [key, value] : *json->as<Json::Object>()) {
        Entry entry = entryOf(key, value);
        if (!key.empty() && key.size() <= MAX_SAVE_KEY && save.size + entry.size <= MAX_MOD_SAVE) {
            save.size += entry.size;
            save.entries.emplace(key, std::move(entry));
        }
    }
    return save;
}

ModSave& saveOf(ModSaves& saves, const std::string& mod) {
    const auto known = saves.of_mods.find(mod);
    return known != saves.of_mods.end() ? known->second : saves.of_mods.emplace(mod, readSave(saves.folder, mod)).first->second;
}

bool writeFile(const fs::path& folder, const std::string& mod, const ModSave& save) {
    Json::Object object;
    for (const auto& [key, entry] : save.entries) {
        object.emplace_back(key, entry.value);
    }
    std::error_code problem;
    fs::create_directories(folder, problem);
    // Under another name first, so that it is never there only in part.
    const fs::path unfinished = pathOf(folder, mod, ".new");
    std::ofstream file(unfinished, std::ios::binary | std::ios::trunc);
    file << writeJson({std::move(object)});
    file.close();
    if (!file) {
        fs::remove(unfinished, problem);
        return false;
    }
    fs::rename(unfinished, pathOf(folder, mod, ".json"), problem);
    return !problem;
}

void writeChanged(ModSaves& saves, bool now) {
    const Clock::time_point time = Clock::now();
    for (auto& [mod, save] : saves.of_mods) {
        if (!save.has_changed || saves.folder.empty() || (!now && save.last_write && time - *save.last_write < BETWEEN_WRITES)) {
            continue;
        }
        save.last_write = time;
        save.has_changed = false;  // also if it fails: the next change tries it again
        if (!writeFile(saves.folder, mod, save)) {
            LOG_WARNING("mods", "couldn't write what {} saves", mod);
        }
    }
}

}  // namespace

void useModSaveFolder(const fs::path& folder) {
    ModSaves& saves = allSaves();
    const std::lock_guard lock(saves.mutex);
    writeChanged(saves, true);
    saves.folder = folder;
    saves.of_mods.clear();
}

std::optional<Json> savedValue(const std::string& mod, const std::string& key) {
    ModSaves& saves = allSaves();
    const std::lock_guard lock(saves.mutex);
    const ModSave& save = saveOf(saves, mod);
    const auto found = save.entries.find(key);
    return found != save.entries.end() ? std::optional(found->second.value) : std::nullopt;
}

std::vector<std::string> savedKeys(const std::string& mod) {
    ModSaves& saves = allSaves();
    const std::lock_guard lock(saves.mutex);
    std::vector<std::string> keys;
    for (const auto& [key, entry] : saveOf(saves, mod).entries) {
        keys.push_back(key);
    }
    return keys;
}

bool saveValue(const std::string& mod, const std::string& key, const std::optional<Json>& value) {
    ModSaves& saves = allSaves();
    const std::lock_guard lock(saves.mutex);
    ModSave& save = saveOf(saves, mod);
    const auto before = save.entries.find(key);
    const std::size_t others = save.size - (before != save.entries.end() ? before->second.size : 0);
    if (!value) {
        if (before != save.entries.end()) {
            save.entries.erase(before);
            save.size = others;
            save.has_changed = true;
        }
        return true;
    }
    Entry entry = entryOf(key, *value);
    if (others + entry.size > MAX_MOD_SAVE) {
        return false;
    }
    save.size = others + entry.size;
    save.entries.insert_or_assign(key, std::move(entry));
    save.has_changed = true;
    return true;
}

void writeModSaves(bool now) {
    ModSaves& saves = allSaves();
    const std::lock_guard lock(saves.mutex);
    writeChanged(saves, now);
}
