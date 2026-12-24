#include "mods/mod.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <fstream>
#include <set>
#include <stdexcept>
#include <system_error>

#include "core/json.hpp"
#include "core/text_id.hpp"
#include "debug/log.hpp"
#include "mods/mod_files.hpp"
#include "mods/sha256.hpp"

namespace fs = std::filesystem;

namespace {

constexpr std::string_view DESCRIPTION_FILE = "mod.json";
constexpr std::string_view BASE_MOD = "base";
constexpr std::string_view PACK_START = "OR64MOD1";  // change the number when the packed form changes
constexpr std::size_t MAX_PATH_LENGTH = 200;
constexpr std::size_t MAX_FILES = 10'000;  // each costs memory, even an empty one
constexpr std::size_t MAX_NEEDS = 256;
constexpr std::size_t MAX_MOD_NAME_BYTES = 100;
constexpr std::uintmax_t MAX_DESCRIPTION_BYTES = 64 * 1024;

struct FileKind {
    std::string_view ending;
    std::string_view start;  // the first bytes of every such file; empty for text
};
constexpr FileKind FILE_KINDS[] = {
    {".lua", ""},     {".json", ""},         {".txt", ""},     {".md", ""},     {".png", "\x89PNG"},
    {".jpg", "\xFF\xD8\xFF"}, {".ogg", "OggS"}, {".wav", "RIFF"}, {".glb", "glTF"},
};

// Names that Windows takes for devices, whatever comes after a dot.
bool isDeviceName(std::string_view name) {
    const std::string_view stem = name.substr(0, name.find('.'));
    if (stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt"))) {
        return stem[3] >= '0' && stem[3] <= '9';
    }
    return stem == "con" || stem == "prn" || stem == "aux" || stem == "nul";
}

bool isSafePart(std::string_view part, bool is_file) {
    if (part.empty() || part.front() == '.' || part.back() == '.' || part.find("..") != std::string_view::npos || isDeviceName(part)) {
        return false;
    }
    return std::all_of(part.begin(), part.end(), [is_file](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || (c == '.' && is_file);
    });
}

const FileKind* fileKind(std::string_view path) {
    const auto found = std::find_if(std::begin(FILE_KINDS), std::end(FILE_KINDS),
                                    [path](const FileKind& kind) { return path.ends_with(kind.ending); });
    return found != std::end(FILE_KINDS) ? found : nullptr;
}

// What must be true of every mod, wherever it comes from. Empty if all is well.
std::string findModProblem(const Mod& mod) {
    if (!isSafeName(mod.info.id)) {
        return "\"id\" must be 1 to 32 small letters, digits and '_'";
    }
    if (mod.info.version == 0) {
        return "\"version\" must be a whole number from 1";
    }
    if (mod.name.empty() || mod.name.size() > MAX_MOD_NAME_BYTES || !isPlainText(mod.name)) {
        return "\"name\" must be a text of 1 to 100 bytes";
    }
    if (mod.needs.size() > MAX_NEEDS) {
        return "\"needs\" has too many mods";
    }
    std::set<std::string_view> needs;
    for (const std::string& need : mod.needs) {
        if (!isSafeName(need) || !needs.insert(need).second) {
            return "\"needs\" must be a list of mod IDs, each once";
        }
    }
    if (mod.files.size() > MAX_FILES) {
        return "more than 10000 files";
    }
    for (const auto& [path, contents] : mod.files) {
        if (const std::string problem = findFileProblem(path, contents); !problem.empty()) {
            return path + " " + problem;
        }
    }
    return "";
}

// --- mod.json ---

std::string readDescription(std::string_view text, Mod& mod) {
    std::string error;
    const std::optional<Json> json = parseJson(text, error);
    if (!json) {
        return error;
    }
    const auto* members = json->as<Json::Object>();
    if (members == nullptr) {
        return "must be an object: { \"id\": \"my_mod\", ... }";
    }
    for (const auto& [key, value] : *members) {
        const auto* string = value.as<std::string>();
        if (key == "id" && string != nullptr) {
            mod.info.id = *string;
        } else if (key == "name" && string != nullptr) {
            mod.name = *string;
        } else if (key == "version" && value.as<double>() != nullptr) {
            const double version = *value.as<double>();
            if (version >= 1 && version <= UINT32_MAX && version == std::floor(version)) {
                mod.info.version = static_cast<std::uint32_t>(version);
            }
        } else if (key == "kind" && string != nullptr && (*string == "gameplay" || *string == "visual")) {
            mod.info.kind = *string == "visual" ? ModKind::VISUAL : ModKind::GAMEPLAY;
        } else if (key == "kind") {
            return "\"kind\" must be \"gameplay\" or \"visual\"";
        } else if (key == "needs" && value.as<Json::List>() != nullptr) {
            for (const Json& need : *value.as<Json::List>()) {
                const auto* id = need.as<std::string>();
                mod.needs.push_back(id != nullptr ? *id : "");  // an empty one is refused below
            }
        } else if (key != "id" && key != "name" && key != "version" && key != "needs") {
            return "has an unknown entry \"" + key + "\"";
        }
    }
    return "";
}

// --- A mod's folder ---

std::string readFile(const fs::path& path, std::uintmax_t size) {
    std::string contents(static_cast<std::size_t>(size), '\0');
    std::ifstream file(path, std::ios::binary);
    if (!file.read(contents.data(), static_cast<std::streamsize>(size)) && size > 0) {
        throw std::runtime_error("can't be read");
    }
    return contents;
}

std::string toUtf8(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return {text.begin(), text.end()};
}

class FolderReader {
public:
    FolderReader(const fs::path& root, Mod& mod, std::vector<std::string>& problems)
        : m_root(root), m_mod(mod), m_problems(problems) {}

    // Goes into real folders only: a link could lead anywhere on this PC, and the mod is sent to others.
    void read(const fs::path& folder) {
        for (const fs::directory_entry& entry : fs::directory_iterator(folder)) {
            const std::string path = toUtf8(entry.path().lexically_relative(m_root));
            const fs::file_type type = entry.symlink_status().type();
            if (type != fs::file_type::directory && type != fs::file_type::regular) {
                leaveOut(path, "is a link");
            } else if (type == fs::file_type::directory) {
                if (isSafeModPath(path + "/x")) {
                    read(entry.path());
                } else {
                    leaveOut(path, "needs a name of small letters, digits, '_' and '-'");
                }
            } else {
                addFile(entry.path(), path);
            }
        }
    }

private:
    void leaveOut(const std::string& path, const std::string& why) {
        m_problems.push_back(toUtf8(m_root.filename()) + "/" + path + " is left out: it " + why);
    }

    void addFile(const fs::path& file, const std::string& path) {
        if (path == DESCRIPTION_FILE) {
            return;  // read already
        }
        if (!isSafeModPath(path) || fileKind(path) == nullptr) {
            leaveOut(path, findFileProblem(path, ""));  // before reading it
            return;
        }
        const std::uintmax_t size = fs::file_size(file);
        m_bytes += size;
        if (m_bytes > UINT32_MAX / 2 || m_mod.files.size() == MAX_FILES) {
            throw std::runtime_error("the mod is too large");
        }
        std::string contents = readFile(file, size);
        if (const std::string problem = findFileProblem(path, contents); !problem.empty()) {
            leaveOut(path, problem);
            return;
        }
        m_mod.files.emplace(path, std::move(contents));
    }

    fs::path m_root;
    Mod& m_mod;
    std::vector<std::string>& m_problems;
    std::uintmax_t m_bytes = 0;
};

// Throws if it can't be read.
std::string readMod(const fs::path& folder, Mod& mod, std::vector<std::string>& problems) {
    const fs::path description = folder / DESCRIPTION_FILE;
    if (fs::symlink_status(description).type() != fs::file_type::regular) {
        return "has no mod.json";
    }
    const std::uintmax_t size = fs::file_size(description);
    if (size > MAX_DESCRIPTION_BYTES) {
        return "mod.json is too large";
    }
    if (const std::string problem = readDescription(readFile(description, size), mod); !problem.empty()) {
        return "mod.json " + problem;
    }
    if (const std::string problem = findModProblem(mod); !problem.empty()) {
        return "mod.json: " + problem;
    }
    FolderReader(folder, mod, problems).read(folder);
    return "";
}

// --- The packed form: lengths and numbers are 4 bytes, lowest first ---

void addNumber(std::string& out, std::size_t number) {
    for (int shift = 0; shift < 32; shift += 8) {
        out += static_cast<char>(number >> shift);
    }
}

void addText(std::string& out, std::string_view text) {
    addNumber(out, text.size());
    out += text;
}

// Every read checks what is left, and nothing is made larger than what really came.
class Unpacker {
public:
    explicit Unpacker(std::string_view data) : m_data(data) {}

    std::uint32_t number() {
        std::uint32_t result = 0;
        const std::string_view bytes = take(4);
        for (std::size_t i = 0; i < bytes.size(); i++) {
            result |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[i])) << (8 * i);
        }
        return result;
    }
    std::string_view text() { return take(number()); }
    std::string_view take(std::size_t size) {
        if (size > m_data.size()) {
            m_good = false;
            m_data = {};
            return {};
        }
        const std::string_view taken = m_data.substr(0, size);
        m_data.remove_prefix(size);
        return taken;
    }
    bool isGood() const { return m_good; }
    bool isAtEnd() const { return m_good && m_data.empty(); }

private:
    std::string_view m_data;
    bool m_good = true;
};

void setSizeAndHash(Mod& mod, std::string_view packed) {
    mod.info.size = static_cast<std::uint32_t>(packed.size());
    mod.info.hash = sha256(packed);
}

fs::path sentModFile(const fs::path& folder, const ModHash& hash) {
    std::string name;
    for (const std::uint8_t byte : hash) {
        name += std::format("{:02x}", byte);
    }
    return folder / (name + ".mod");
}

// "a > b > a", for a mod whose needs lead back to itself; else empty.
std::string findLoop(const std::map<std::string, Mod>& mods, const std::string& start) {
    std::map<std::string, std::string> needed_by;  // each mod reached from the start, and from where
    std::vector<std::string> waiting = {start};
    while (!waiting.empty()) {
        const std::string id = waiting.back();
        waiting.pop_back();
        for (const std::string& need : mods.at(id).needs) {
            if (need == start) {
                std::string loop = start;
                for (std::string at = id; at != start; at = needed_by.at(at)) {
                    loop = at + " > " + loop;
                }
                return start + " > " + loop;
            }
            if (mods.contains(need) && needed_by.emplace(need, id).second) {
                waiting.push_back(need);
            }
        }
    }
    return "";
}

}  // namespace

bool isPlainText(std::string_view text) {
    for (std::size_t i = 0; i < text.size(); i++) {
        const auto byte = static_cast<std::uint8_t>(text[i]);
        if (byte < 0x80) {
            if (byte == 0x7F || (byte < 0x20 && byte != '\n' && byte != '\r' && byte != '\t')) {
                return false;
            }
            continue;
        }
        const int more = byte >= 0xC2 && byte < 0xE0 ? 1 : byte >= 0xE0 && byte < 0xF0 ? 2 : byte >= 0xF0 && byte < 0xF5 ? 3 : 0;
        std::uint32_t code = byte & (0x3F >> more);
        for (int j = 0; j < more; j++) {
            i++;
            if (i == text.size() || (static_cast<std::uint8_t>(text[i]) & 0xC0) != 0x80) {
                return false;
            }
            code = code << 6 | (static_cast<std::uint8_t>(text[i]) & 0x3F);
        }
        constexpr std::uint32_t SMALLEST[] = {0x110000, 0x80, 0x800, 0x10000};
        if (code < SMALLEST[more] || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000)) {
            return false;
        }
    }
    return true;
}

bool isSafeModPath(std::string_view path) {
    if (path.empty() || path.size() > MAX_PATH_LENGTH) {
        return false;
    }
    for (std::size_t slash = path.find('/'); slash != std::string_view::npos; slash = path.find('/')) {
        if (!isSafePart(path.substr(0, slash), false)) {
            return false;
        }
        path.remove_prefix(slash + 1);
    }
    return isSafePart(path, true);
}

std::string findFileProblem(std::string_view path, std::string_view contents) {
    if (!isSafeModPath(path)) {
        return "needs a name of small letters, digits, '_' and '-'";
    }
    const FileKind* const kind = fileKind(path);
    if (kind == nullptr) {
        return "is of a kind that mods can't have";
    }
    if (kind->start.empty() ? !isPlainText(contents) : !contents.starts_with(kind->start)) {
        return kind->start.empty() ? "isn't text in UTF-8" : "isn't what its ending says";
    }
    return "";
}

std::vector<Mod> readMods(const fs::path& folder, std::vector<std::string>& problems) {
    std::vector<fs::path> folders;
    std::error_code error;
    for (fs::directory_iterator entry(folder, error); !error && entry != fs::directory_iterator(); entry.increment(error)) {
        const fs::file_type type = entry->symlink_status(error).type();
        if (type == fs::file_type::directory) {
            folders.push_back(entry->path());
        } else if (type != fs::file_type::regular) {
            problems.push_back("a link in the mods folder is left out; copy the mod there instead");
        }
    }
    if (error) {
        problems.push_back("the mods folder can't be read: " + error.message());
    }
    std::sort(folders.begin(), folders.end());  // so the same one of two with the same ID is taken every time

    std::vector<Mod> mods;
    std::map<std::string, std::string> folder_of;
    for (const fs::path& mod_folder : folders) {
        std::string name = "a folder";
        std::string problem;
        Mod mod;
        try {
            name = toUtf8(mod_folder.filename());
            problem = readMod(mod_folder, mod, problems);
        } catch (const std::exception& reason) {
            problem = reason.what();
        }
        if (problem.empty() && folder_of.contains(mod.info.id)) {
            problem = "has the same ID as " + folder_of.at(mod.info.id) + ": " + mod.info.id;
        }
        if (!problem.empty()) {
            problems.push_back(name + ": " + problem);
            continue;
        }
        folder_of.emplace(mod.info.id, name);
        setSizeAndHash(mod, packMod(mod));
        mods.push_back(std::move(mod));
    }
    return mods;
}

std::vector<Mod> orderMods(std::vector<Mod> mods, std::vector<std::string>& problems) {
    std::map<std::string, Mod> waiting;
    for (Mod& mod : mods) {
        const std::string id = mod.info.id;
        if (!waiting.emplace(id, std::move(mod)).second) {
            problems.push_back(id + " is there twice; only the first one is used");
        }
    }
    // Leaving one out can take away what another needs, so again until nothing changes.
    for (bool changed = true; changed;) {
        changed = false;
        for (auto at = waiting.begin(); at != waiting.end();) {
            const auto& [id, mod] = *at;
            std::string problem;
            for (const std::string& need : mod.needs) {
                const auto needed = waiting.find(need);
                if (needed == waiting.end()) {
                    problem = "needs " + need + ", which isn't there or can't be used";
                } else if (mod.info.kind == ModKind::GAMEPLAY && needed->second.info.kind == ModKind::VISUAL) {
                    // Other players may not have it, and everyone in a race must load the same.
                    problem = "changes the race, so it can't need " + need + ", which is only visual";
                }
            }
            if (id == BASE_MOD && !mod.needs.empty()) {
                problem = "comes before all others, so it can't need any";
            }
            if (problem.empty()) {
                const std::string loop = findLoop(waiting, id);
                problem = loop.empty() ? "" : "needs itself: " + loop;
            }
            if (problem.empty()) {
                ++at;
                continue;
            }
            problems.push_back(id + " " + problem);
            at = waiting.erase(at);
            changed = true;
        }
    }

    std::vector<Mod> ordered;
    std::set<std::string> done;
    while (!waiting.empty()) {
        auto next = waiting.find(std::string(BASE_MOD));
        if (next == waiting.end()) {
            next = std::find_if(waiting.begin(), waiting.end(), [&done](const auto& entry) {
                const std::vector<std::string>& needs = entry.second.needs;
                return std::all_of(needs.begin(), needs.end(), [&done](const std::string& need) { return done.contains(need); });
            });
        }
        done.insert(next->first);
        ordered.push_back(std::move(next->second));
        waiting.erase(next);
    }
    return ordered;
}

std::string packMod(const Mod& mod) {
    std::string out(PACK_START);
    addText(out, mod.info.id);
    addNumber(out, mod.info.version);
    addNumber(out, static_cast<std::size_t>(mod.info.kind));
    addText(out, mod.name);
    addNumber(out, mod.needs.size());
    for (const std::string& need : mod.needs) {
        addText(out, need);
    }
    addNumber(out, mod.files.size());
    for (const auto& [path, contents] : mod.files) {
        addText(out, path);
        addText(out, contents);
    }
    return out;
}

std::optional<Mod> unpackMod(std::string_view packed) {
    if (packed.size() > MAX_SENT_MOD_BYTES) {
        return std::nullopt;
    }
    Unpacker data(packed);
    if (data.take(PACK_START.size()) != PACK_START) {
        return std::nullopt;
    }
    Mod mod;
    mod.info.id = data.text();
    mod.info.version = data.number();
    const std::uint32_t kind = data.number();
    if (kind > static_cast<std::uint32_t>(ModKind::VISUAL)) {
        return std::nullopt;
    }
    mod.info.kind = static_cast<ModKind>(kind);
    mod.name = data.text();
    const std::uint32_t need_count = data.number();
    if (need_count > MAX_NEEDS) {
        return std::nullopt;
    }
    for (std::uint32_t i = 0; i < need_count && data.isGood(); i++) {
        mod.needs.emplace_back(data.text());
    }
    const std::uint32_t file_count = data.number();
    if (file_count > MAX_FILES) {
        return std::nullopt;
    }
    for (std::uint32_t i = 0; i < file_count && data.isGood(); i++) {
        std::string path(data.text());
        // Only in order and each once, so that one mod can't be packed in two ways.
        if (!mod.files.empty() && path <= mod.files.rbegin()->first) {
            return std::nullopt;
        }
        mod.files.emplace_hint(mod.files.end(), std::move(path), data.text());
    }
    if (!data.isAtEnd() || !findModProblem(mod).empty()) {
        return std::nullopt;
    }
    setSizeAndHash(mod, packed);
    return mod;
}

bool saveSentMod(const fs::path& folder, const Mod& mod) {
    const std::string packed = packMod(mod);
    const std::optional<Mod> checked = unpackMod(packed);
    if (!checked) {
        LOG_ERROR("mods", "a mod that was sent isn't safe, so it isn't saved");
        return false;
    }
    if (findSentMod(folder, checked->info.hash)) {
        return true;
    }
    // Under another name first, so that a mod is never there only in part.
    const fs::path path = sentModFile(folder, checked->info.hash);
    fs::path unfinished = path;
    unfinished += ".part";
    std::error_code error;
    fs::create_directories(folder, error);
    std::ofstream file(unfinished, std::ios::binary);
    file.write(packed.data(), static_cast<std::streamsize>(packed.size()));
    file.close();
    if (file) {
        fs::rename(unfinished, path, error);
    }
    if (!file || error) {
        LOG_ERROR("mods", "the mod {} can't be saved", checked->info.id);
        fs::remove(unfinished, error);
        return false;
    }
    return true;
}

std::optional<Mod> findSentMod(const fs::path& folder, const ModHash& hash) {
    const fs::path path = sentModFile(folder, hash);
    std::error_code error;
    const std::uintmax_t size = fs::file_size(path, error);
    if (error || size > MAX_SENT_MOD_BYTES) {
        return std::nullopt;
    }
    std::string packed;
    try {
        packed = readFile(path, size);
    } catch (const std::exception&) {
        return std::nullopt;
    }
    std::optional<Mod> mod = unpackMod(packed);
    if (!mod || mod->info.hash != hash) {
        LOG_WARNING("mods", "a saved mod is damaged and has to be sent again");
        return std::nullopt;
    }
    return mod;
}
