#include "mods/mod.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <system_error>

#include "core/text_id.hpp"
#include "debug/log.hpp"
#include "mods/mod_archive.hpp"
#include "mods/mod_files.hpp"
#include "mods/sha256.hpp"

namespace fs = std::filesystem;

namespace {

constexpr std::string_view DESCRIPTION_FILE = "mod.json";
constexpr std::string_view BASE_MOD = "base";
constexpr std::string_view PACK_START = "OR64MOD2";  // change the number when the packed form changes
constexpr std::size_t MAX_PATH_LENGTH = 200;
constexpr std::size_t MAX_FILES = 10'000;  // each costs memory, even an empty one
constexpr std::uintmax_t MAX_MOD_BYTES = UINT32_MAX / 2;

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
    if (const std::string problem = findDescriptionProblem(mod); !problem.empty()) {
        return problem;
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

// Takes the files of a mod in, one by one, from wherever they are. One that a mod can't have is left out.
class FileTaker {
public:
    FileTaker(std::string mod_place, Mod& mod, std::vector<std::string>& problems) : m_place(std::move(mod_place)), m_mod(mod), m_problems(problems) {}

    void leaveOut(const std::string& path, const std::string& why) { m_problems.push_back(m_place + "/" + path + " is left out: it " + why); }

    // Whether it is worth reading. Throws if the mod gets too large.
    bool wants(const std::string& path, std::uintmax_t size) {
        if (path == DESCRIPTION_FILE) {
            return false;  // read already
        }
        if (!isSafeModPath(path) || fileKind(path) == nullptr) {
            leaveOut(path, findFileProblem(path, ""));
            return false;
        }
        m_bytes += size;
        if (m_bytes > MAX_MOD_BYTES || m_mod.files.size() == MAX_FILES) {
            throw std::runtime_error("the mod is too large");
        }
        return true;
    }
    void take(const std::string& path, std::string contents) {
        if (const std::string problem = findFileProblem(path, contents); !problem.empty()) {
            leaveOut(path, problem);
            return;
        }
        m_mod.files.emplace(path, std::move(contents));
    }

private:
    std::string m_place;
    Mod& m_mod;
    std::vector<std::string>& m_problems;
    std::uintmax_t m_bytes = 0;
};

class FolderReader {
public:
    FolderReader(const fs::path& root, FileTaker& files) : m_root(root), m_files(files) {}

    // Goes into real folders only: a link could lead anywhere on this PC, and the mod is sent to others.
    void read(const fs::path& folder) {
        for (const fs::directory_entry& entry : fs::directory_iterator(folder)) {
            const std::string path = toUtf8(entry.path().lexically_relative(m_root));
            const fs::file_type type = entry.symlink_status().type();
            if (type != fs::file_type::directory && type != fs::file_type::regular) {
                m_files.leaveOut(path, "is a link");
            } else if (type == fs::file_type::directory) {
                if (isSafeModPath(path + "/x")) {
                    read(entry.path());
                } else {
                    m_files.leaveOut(path, "needs a name of small letters, digits, '_' and '-'");
                }
            } else if (const std::uintmax_t size = entry.file_size(); m_files.wants(path, size)) {
                m_files.take(path, readFile(entry.path(), size));
            }
        }
    }

private:
    fs::path m_root;
    FileTaker& m_files;
};

std::string takeDescription(std::string_view text, Mod& mod) {
    if (const std::string problem = readDescription(text, mod); !problem.empty()) {
        return "mod.json " + problem;
    }
    const std::string problem = findModProblem(mod);
    return problem.empty() ? "" : "mod.json: " + problem;
}

// Throws if it can't be read.
std::string readFolder(const fs::path& folder, Mod& mod, std::vector<std::string>& problems) {
    const fs::path description = folder / DESCRIPTION_FILE;
    if (fs::symlink_status(description).type() != fs::file_type::regular) {
        return "has no mod.json";
    }
    const std::uintmax_t size = fs::file_size(description);
    if (size > MAX_DESCRIPTION_BYTES) {
        return "mod.json is too large";
    }
    if (std::string problem = takeDescription(readFile(description, size), mod); !problem.empty()) {
        return problem;
    }
    FileTaker files(toUtf8(folder.filename()), mod, problems);
    FolderReader(folder, files).read(folder);
    return "";
}

// "my_mod/" if everything in the archive is in that one folder, as when somebody has packed the folder itself.
std::string outerFolder(const std::vector<ArchiveFile>& files) {
    const std::string first = files.empty() ? "" : files[0].name.substr(0, files[0].name.find('/') + 1);
    return std::ranges::all_of(files, [&first](const ArchiveFile& file) { return file.name.starts_with(first); }) ? first : "";
}

// The same for a mod in one file.
std::string readPacked(const fs::path& file, Mod& mod, std::vector<std::string>& problems) {
    const std::uintmax_t size = fs::file_size(file);
    if (size > MAX_MOD_BYTES) {
        return "is too large";
    }
    const std::string data = readFile(file, size);
    std::string problem;
    const std::optional<std::vector<ArchiveFile>> files = readArchive(data, problem);
    if (!files) {
        return problem;
    }
    const std::string outer = outerFolder(*files);
    const auto description = std::ranges::find(*files, outer + std::string(DESCRIPTION_FILE), &ArchiveFile::name);
    if (description == files->end()) {
        return "has no mod.json";
    }
    if (description->contents.size() > MAX_DESCRIPTION_BYTES) {
        return "mod.json is too large";
    }
    if (problem = takeDescription(description->contents, mod); !problem.empty()) {
        return problem;
    }
    FileTaker taker(toUtf8(file.filename()), mod, problems);
    for (const ArchiveFile& packed : *files) {
        const std::string path = packed.name.substr(outer.size());
        if (taker.wants(path, packed.contents.size())) {
            taker.take(path, std::string(packed.contents));
        }
    }
    return "";
}

// Under another name first, so that it is never there only in part.
bool writeWhole(const fs::path& path, std::string_view data) {
    fs::path unfinished = path;
    unfinished += ".part";
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    std::ofstream file(unfinished, std::ios::binary);
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    file.close();
    if (file) {
        fs::rename(unfinished, path, error);
    }
    if (!file || error) {
        fs::remove(unfinished, error);
        return false;
    }
    return true;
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
    std::vector<fs::path> folders, files;
    std::error_code error;
    for (fs::directory_iterator entry(folder, error); !error && entry != fs::directory_iterator(); entry.increment(error)) {
        const fs::file_type type = entry->symlink_status(error).type();
        if (type == fs::file_type::directory) {
            folders.push_back(entry->path());
        } else if (type != fs::file_type::regular) {
            problems.push_back("a link in the mods folder is left out; copy the mod there instead");
        } else if (entry->path().extension() == PACKED_MOD_ENDING) {
            files.push_back(entry->path());
        }
    }
    if (error) {
        problems.push_back("the mods folder can't be read: " + error.message());
    }
    // So the same one of two with the same ID is taken every time, and a folder rather than a file.
    std::ranges::sort(folders);
    std::ranges::sort(files);
    const std::size_t folder_count = folders.size();
    folders.insert(folders.end(), files.begin(), files.end());

    std::vector<Mod> mods;
    std::map<std::string, std::string> place_of;
    for (std::size_t i = 0; i < folders.size(); i++) {
        std::string name = i < folder_count ? "a folder" : "a file";
        std::string problem;
        Mod mod;
        mod.is_packed = i >= folder_count;
        try {
            name = toUtf8(folders[i].filename());
            problem = mod.is_packed ? readPacked(folders[i], mod, problems) : readFolder(folders[i], mod, problems);
        } catch (const std::exception& reason) {
            problem = reason.what();
        }
        if (problem.empty() && place_of.contains(mod.info.id)) {
            problem = "has the same ID as " + place_of.at(mod.info.id) + ": " + mod.info.id + ". " + place_of.at(mod.info.id) + " is used";
        }
        if (!problem.empty()) {
            problems.push_back(name + ": " + problem);
            continue;
        }
        place_of.emplace(mod.info.id, name);
        mod.place = name;
        setSizeAndHash(mod, packMod(mod));
        mods.push_back(std::move(mod));
    }
    return mods;
}

bool writePackedMod(const fs::path& file, const Mod& mod) {
    std::map<std::string, std::string> files = mod.files;
    files.emplace(DESCRIPTION_FILE, writeDescription(mod));
    const std::string packed = writeArchive(files);
    if (packed.size() > MAX_MOD_BYTES || !writeWhole(file, packed)) {
        LOG_ERROR("mods", "the mod {} can't be packed into {}", mod.info.id, toUtf8(file));
        return false;
    }
    return true;
}

std::vector<Mod> withOwnVisuals(std::span<const Mod> race, std::span<const Mod> own) {
    const auto placeOf = [&](const Mod& mod) { return std::ranges::find(own, mod.info.id, [](const Mod& each) { return each.info.id; }) - own.begin(); };
    std::vector<Mod> all(race.begin(), race.end());
    for (const Mod& mod : own) {
        if (mod.info.kind == ModKind::VISUAL && std::ranges::none_of(all, [&](const Mod& each) { return each.info.id == mod.info.id; })) {
            const auto next = std::ranges::find_if(all, [&](const Mod& each) { return placeOf(each) != std::ssize(own) && placeOf(each) > placeOf(mod); });
            all.insert(next, mod);
        }
    }
    return all;
}

std::vector<Mod> orderMods(std::vector<Mod> mods, std::vector<std::string>& problems, std::span<const std::string> wanted) {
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
                    problem = "needs " + need + ", which isn't there, is switched off or can't be used";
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
    const auto isReady = [&](const Mod& mod, bool also_works_with) {
        const auto isThere = [&](const std::string& id) { return done.contains(id); };
        const auto isThereOrMissing = [&](const std::string& id) { return done.contains(id) || !waiting.contains(id); };
        return std::ranges::all_of(mod.needs, isThere) && (!also_works_with || std::ranges::all_of(mod.works_with, isThereOrMissing));
    };
    // The first that can be loaded now, in the player's order and then by ID.
    const auto findNext = [&](bool also_works_with) {
        for (const std::string& id : wanted) {
            const auto found = waiting.find(id);
            if (found != waiting.end() && isReady(found->second, also_works_with)) {
                return found;
            }
        }
        return std::ranges::find_if(waiting, [&](const auto& entry) {
            return std::ranges::find(wanted, entry.first) == wanted.end() && isReady(entry.second, also_works_with);
        });
    };
    while (!waiting.empty()) {
        auto next = waiting.find(std::string(BASE_MOD));
        if (next == waiting.end()) {
            next = findNext(true);
        }
        if (next == waiting.end()) {  // those that are left want to load after each other
            next = findNext(false);
        }
        done.insert(next->first);
        ordered.push_back(std::move(next->second));
        waiting.erase(next);
    }
    return ordered;
}

OptionValue valueOf(const Mod& mod, const ModOption& option) {
    const auto chosen = mod.chosen.find(option.id);
    return chosen != mod.chosen.end() ? optionFromText(option, chosen->second).value_or(option.usual) : option.usual;
}

std::vector<std::string> idsOf(std::span<const Mod> mods) {
    std::vector<std::string> ids;
    std::ranges::transform(mods, std::back_inserter(ids), [](const Mod& mod) { return mod.info.id; });
    return ids;
}

std::string packMod(const Mod& mod) {
    std::string out(PACK_START);
    addText(out, writeDescription(mod));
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
    const std::string_view description = data.text();
    if (description.size() > MAX_DESCRIPTION_BYTES || !readDescription(description, mod).empty()) {
        return std::nullopt;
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
    // Only as we would write it ourselves: again so that there is one way.
    if (!data.isAtEnd() || !findModProblem(mod).empty() || writeDescription(mod) != description) {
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
    if (!writeWhole(sentModFile(folder, checked->info.hash), packed)) {
        LOG_ERROR("mods", "the mod {} can't be saved", checked->info.id);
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
