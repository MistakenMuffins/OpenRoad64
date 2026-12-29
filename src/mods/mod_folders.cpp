#include "mods/mod_folders.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>

#include "core/json.hpp"
#include "debug/log.hpp"
#include "mods/mod.hpp"

namespace fs = std::filesystem;

std::string readModFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// First beside it, so that a full disk doesn't cost what was there.
bool writeModFile(const fs::path& path, const std::string& text) {
    fs::path unfinished = path;
    unfinished += ".new";
    std::ofstream file(unfinished, std::ios::binary);
    file << text;
    file.close();
    std::error_code error;
    if (file) {
        fs::rename(unfinished, path, error);
    }
    return file && !error;
}

bool hasPackedMods(const fs::path& mods) {
    std::error_code error;
    return std::ranges::any_of(fs::directory_iterator(mods, error), [](const fs::directory_entry& entry) { return entry.path().extension() == PACKED_MOD_ENDING; });
}

std::vector<ModFolder> writableMods(const fs::path& mods, const std::string& new_name) {
    std::vector<fs::path> folders;
    std::error_code error;
    for (fs::directory_iterator entry(mods, error); !error && entry != fs::directory_iterator(); entry.increment(error)) {
        if (entry->symlink_status(error).type() == fs::file_type::directory) {
            folders.push_back(entry->path());
        }
    }
    std::ranges::sort(folders);
    std::vector<ModFolder> found;
    std::set<std::string> taken;
    for (const fs::path& folder : folders) {
        std::string problem;
        const std::optional<Json> json = parseJson(readModFile(folder / "mod.json"), problem);
        const Json* const id = json ? json->find("id") : nullptr;
        const Json* const kind = json ? json->find("kind") : nullptr;
        if (id == nullptr || id->as<std::string>() == nullptr) {
            continue;
        }
        taken.insert(*id->as<std::string>());
        const bool is_gameplay = kind == nullptr || kind->as<std::string>() == nullptr || *kind->as<std::string>() == "gameplay";
        if (is_gameplay && *id->as<std::string>() != "base") {
            found.push_back({*id->as<std::string>(), folder});
        }
    }
    if (hasPackedMods(mods)) {
        std::vector<std::string> problems;
        for (const Mod& mod : readMods(mods, problems)) {
            taken.insert(mod.info.id);
        }
    }
    std::string name = new_name;
    for (int number = 2; taken.contains(name) || fs::exists(mods / name, error); number++) {
        name = new_name + "_" + std::to_string(number);
    }
    found.push_back({name, mods / name, true});
    return found;
}

bool makeMod(const ModFolder& mod) {
    std::error_code error;
    fs::create_directories(mod.folder, error);
    const Json description = {Json::Object{{"id", Json{mod.id}}, {"version", Json{1.0}}, {"name", Json{mod.id}}, {"kind", Json{std::string("gameplay")}}}};
    if (error || !writeModFile(mod.folder / "mod.json", writeJson(description))) {
        LOG_ERROR("mods", "can't write the mod {}: {}", mod.id, error.message());
        return false;
    }
    return true;
}
