#include "asset_list.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

#include "core/text_id.hpp"
#include "debug/log.hpp"

namespace fs = std::filesystem;

namespace {

constexpr const char* LIST_FILE = "src/assets/asset_names.inc";

struct KindName {
    AssetKind kind;
    std::string_view macro;
    std::string_view prefix;
};
constexpr KindName KINDS[] = {
    {AssetKind::MODEL, "MODEL", "MODEL_"},   {AssetKind::TEXTURE, "TEXTURE", "TEXTURE_"},
    {AssetKind::SPRITE, "SPRITE", "SPRITE_"}, {AssetKind::FONT, "FONT", "FONT_"},
    {AssetKind::TRACK, "TRACK", "TRACK_"},   {AssetKind::ANIM, "ANIM", "ANIM_"},
    {AssetKind::SOUND, "SOUND", "SOUND_"},   {AssetKind::SONG, "SONG", "SONG_"},
};

struct MarkText {
    NameMark mark;
    std::string_view comment;
};
constexpr MarkText MARKS[] = {{NameMark::LIKELY, "// likely"}, {NameMark::GUESS, "// guess"}};

const KindName& kindName(AssetKind kind) {
    return *std::ranges::find(KINDS, kind, &KindName::kind);
}

bool isWordLetter(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

char upperCase(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; }

std::string upperCase(std::string_view text) {
    std::string result(text);
    std::ranges::transform(result, result.begin(), [](char c) { return upperCase(c); });
    return result;
}

std::string_view trimmed(std::string_view text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    return first == std::string_view::npos ? std::string_view() : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

// "MODEL(281, MODEL_BLIMP, "blimp01.bmp")", without a mark.
std::string listLine(const ListedAsset& asset) {
    return std::format("{}({}, {}, \"{}\")", kindName(asset.kind).macro, asset.number, asset.name, asset.original_name);
}

std::string withoutMark(std::string_view line) {
    for (const MarkText& mark : MARKS) {
        if (line.ends_with(mark.comment)) {
            line.remove_suffix(mark.comment.size());
            return std::string(line.substr(0, line.find_last_not_of(' ') + 1));
        }
    }
    return std::string(line);
}

// Calls visit(line, start) for each line, without its ending, until that returns false.
template <typename Visit>
void eachLine(std::string_view text, Visit visit) {
    for (std::size_t start = 0; start < text.size();) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        std::string_view line = text.substr(start, end - start);
        if (line.ends_with('\r')) {
            line.remove_suffix(1);
        }
        if (!visit(line, start)) {
            return;
        }
        start = end + 1;
    }
}

struct FoundLine {
    std::string line;
    std::size_t start = 0;
};

std::optional<FoundLine> findLine(std::string_view text, AssetKind kind, int number) {
    std::optional<FoundLine> found;
    eachLine(text, [&](std::string_view line, std::size_t start) {
        const std::optional<ListedAsset> asset = readListLine(line);
        if (asset && asset->kind == kind && asset->number == number) {
            found = {std::string(line), start};
        }
        return !found;
    });
    return found;
}

std::optional<std::string> readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    if (!file || !(text << file.rdbuf())) {
        return std::nullopt;
    }
    return text.str();
}

// Writes a whole new file beside the old one and then puts it in its place, so there is never half a file.
bool writeFile(const fs::path& path, const std::string& text) {
    fs::path new_path = path;
    new_path += ".new";
    std::ofstream file(new_path, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    std::error_code error;
    if (file) {
        fs::rename(new_path, path, error);
    }
    if (!file || error) {
        std::error_code ignored;
        fs::remove(new_path, ignored);
        return false;
    }
    return true;
}

struct FileChange {
    fs::path path;
    std::string before;
    std::string after;
};

// All or nothing.
bool writeAll(const std::vector<FileChange>& changes, std::string& failed) {
    for (std::size_t i = 0; i < changes.size(); i++) {
        if (writeFile(changes[i].path, changes[i].after)) {
            continue;
        }
        failed = changes[i].path.filename().string();
        for (std::size_t done = i; done-- > 0;) {
            if (!writeFile(changes[done].path, changes[done].before)) {
                LOG_ERROR("viewer", "{} couldn't be put back as it was", changes[done].path.filename().string());
            }
        }
        return false;
    }
    return true;
}

std::vector<fs::path> sourceFiles(const fs::path& folder) {
    std::vector<fs::path> files;
    std::error_code error;
    for (const char* const part : {"src", "tests"}) {
        for (fs::recursive_directory_iterator at(folder / part, error), end; !error && at != end; at.increment(error)) {
            const std::string type = at->path().extension().string();
            if (at->is_regular_file(error) && (type == ".cpp" || type == ".hpp" || type == ".c" || type == ".h" || type == ".inc")) {
                files.push_back(at->path());
            }
        }
    }
    return files;
}

}  // namespace

std::string_view namePrefix(AssetKind kind) { return kindName(kind).prefix; }

bool matches(const ListedAsset& asset, const AssetFilter& filter) {
    if (asset.kind != filter.kind || (filter.only_unsure && asset.mark != NameMark::LIKELY && asset.mark != NameMark::GUESS)) {
        return false;
    }
    const std::string name = upperCase(asset.name);
    const std::string original_name = upperCase(asset.original_name);
    std::istringstream parts(upperCase(filter.text));
    for (std::string part; parts >> part;) {
        if (name.find(part) == std::string::npos && original_name.find(part) == std::string::npos) {
            return false;
        }
    }
    return true;
}

std::optional<ListedAsset> readListLine(std::string_view line) {
    line = trimmed(line);
    const std::size_t open = line.find('(');
    const auto kind = std::ranges::find(KINDS, line.substr(0, open), &KindName::macro);
    if (open == std::string_view::npos || kind == std::end(KINDS)) {
        return std::nullopt;
    }
    const std::size_t name_start = line.find(',', open);
    const std::size_t quote = line.find('"', open);
    const std::size_t end = line.rfind("\")");
    if (name_start == std::string_view::npos || quote == std::string_view::npos || end == std::string_view::npos || name_start > quote || quote >= end) {
        return std::nullopt;
    }
    ListedAsset asset;
    asset.kind = kind->kind;
    const std::string_view number = trimmed(line.substr(open + 1, name_start - open - 1));
    if (std::from_chars(number.data(), number.data() + number.size(), asset.number).ec != std::errc()) {
        return std::nullopt;
    }
    std::string_view name = trimmed(line.substr(name_start + 1, quote - name_start - 1));
    if (!name.ends_with(',')) {
        return std::nullopt;
    }
    name.remove_suffix(1);
    asset.name = trimmed(name);
    asset.original_name = line.substr(quote + 1, end - quote - 1);
    for (const MarkText& mark : MARKS) {
        if (trimmed(line.substr(end + 2)) == mark.comment) {
            asset.mark = mark.mark;
        }
    }
    return asset;
}

int replaceWord(std::string& text, std::string_view word, std::string_view with) {
    int count = 0;
    std::string result;
    std::size_t copied = 0;
    for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
        const std::size_t end = at + word.size();
        if ((at > 0 && isWordLetter(text[at - 1])) || (end < text.size() && isWordLetter(text[end]))) {
            continue;
        }
        result.append(text, copied, at - copied).append(with);
        copied = end;
        count++;
    }
    if (count > 0) {
        text = result.append(text, copied);
    }
    return count;
}

AssetList::AssetList(fs::path source_folder, fs::path names_file)
    : m_source_folder(std::move(source_folder)), m_names_file(std::move(names_file)) {
    // The program's own names first: the list may have been changed since it was built, or be gone.
    for (const AssetName& asset : assetNames()) {
        m_assets.push_back({asset.kind, asset.number, std::string(asset.name), std::string(asset.original_name), NameMark::UNKNOWN});
    }
    const std::optional<std::string> list = m_source_folder.empty() ? std::nullopt : readFile(m_source_folder / LIST_FILE);
    m_has_sources = list.has_value();
    readNames(list ? *list : readFile(m_names_file).value_or(""));
}

void AssetList::readNames(std::string_view text) {
    eachLine(text, [&](std::string_view line, std::size_t) {
        if (const std::optional<ListedAsset> read = readListLine(line)) {
            if (ListedAsset* const asset = findToChange(read->kind, read->number)) {
                *asset = *read;
            }
        }
        return true;
    });
}

ListedAsset* AssetList::findToChange(AssetKind kind, int number) {
    return const_cast<ListedAsset*>(std::as_const(*this).find(kind, number));
}

const ListedAsset* AssetList::find(AssetKind kind, int number) const {
    const auto found = std::ranges::find_if(m_assets, [&](const ListedAsset& asset) { return asset.kind == kind && asset.number == number; });
    return found == m_assets.end() ? nullptr : &*found;
}

std::vector<const ListedAsset*> AssetList::find(const AssetFilter& filter) const {
    std::vector<const ListedAsset*> found;
    for (const ListedAsset& asset : m_assets) {
        if (matches(asset, filter)) {
            found.push_back(&asset);
        }
    }
    return found;
}

std::string AssetList::nameProblem(const ListedAsset& asset, std::string_view new_name) const {
    const std::string_view prefix = namePrefix(asset.kind);
    if (!new_name.starts_with(prefix) || new_name.size() == prefix.size()) {
        return "viewer.name.prefix";
    }
    if (!std::ranges::all_of(new_name, [](char c) { return isWordLetter(c) && c == upperCase(c); })) {
        return "viewer.name.letters";
    }
    if (new_name.size() > MAX_NAME_LENGTH) {
        return "viewer.name.too_long";  // for its TextId
    }
    if (new_name == asset.name) {
        return "viewer.name.same";
    }
    if (std::ranges::find(m_assets, new_name, &ListedAsset::name) != m_assets.end()) {
        return "viewer.name.taken";
    }
    return "";
}

NameChange AssetList::rename(AssetKind kind, int number, const std::string& new_name) {
    const ListedAsset* const asset = find(kind, number);
    if (asset == nullptr) {
        return {"viewer.name.not_in_list", ""};
    }
    if (std::string problem = nameProblem(*asset, new_name); !problem.empty()) {
        return {std::move(problem), ""};
    }
    Change change = {*asset, *asset, "", ""};
    change.after.name = new_name;
    change.after.mark = NameMark::SURE;
    return apply(change);
}

NameChange AssetList::confirm(AssetKind kind, int number) {
    const ListedAsset* const asset = find(kind, number);
    if (asset == nullptr) {
        return {"viewer.name.not_in_list", ""};
    }
    if (asset->mark == NameMark::SURE) {
        return {"viewer.name.already_sure", ""};
    }
    Change change = {*asset, *asset, "", ""};
    change.after.mark = NameMark::SURE;
    return apply(change);
}

NameChange AssetList::undo() {
    if (!m_last) {
        return {"viewer.name.nothing_to_undo", ""};
    }
    const Change back = {m_last->after, m_last->before, m_last->line_after, m_last->line_before};
    NameChange result = m_has_sources ? applyToSources(back) : applyToNamesFile(back);
    if (result.problem_key.empty()) {
        *findToChange(back.after.kind, back.after.number) = back.after;
        m_last.reset();
    }
    return result;
}

// Finds the asset's line as it is in the file now, writes the change and remembers it for undo().
NameChange AssetList::apply(const Change& wanted) {
    const fs::path path = m_has_sources ? m_source_folder / LIST_FILE : m_names_file;
    Change change = wanted;
    const std::optional<FoundLine> found = findLine(readFile(path).value_or(""), change.before.kind, change.before.number);
    if (found) {
        change.line_before = found->line;
        change.line_after = withoutMark(found->line);
        replaceWord(change.line_after, change.before.name, change.after.name);
    } else {
        change.line_after = listLine(change.after);
    }
    NameChange result = m_has_sources ? applyToSources(change) : applyToNamesFile(change);
    if (result.problem_key.empty()) {
        *findToChange(change.after.kind, change.after.number) = change.after;
        m_last = std::move(change);
    }
    return result;
}

NameChange AssetList::applyToSources(const Change& change) const {
    const fs::path list_path = m_source_folder / LIST_FILE;
    const std::optional<std::string> list = readFile(list_path);
    if (!list) {
        return {"viewer.name.cant_read", list_path.filename().string()};
    }
    // Somebody may have changed the list since the viewer read it.
    const std::optional<FoundLine> line = findLine(*list, change.before.kind, change.before.number);
    const std::optional<ListedAsset> now = line ? readListLine(line->line) : std::nullopt;
    if (!now || line->line != change.line_before || now->name != change.before.name) {
        return {"viewer.name.list_changed", list_path.filename().string()};
    }
    const bool is_renamed = change.before.name != change.after.name;
    std::string new_list = *list;
    // The name may have come into the list since, or may already mean something else in the sources.
    std::string seen = *list;
    if (is_renamed && replaceWord(seen, change.after.name, "") > 0) {
        return {"viewer.name.taken", ""};
    }
    new_list.replace(line->start, line->line.size(), change.line_after);

    NameChange result;
    std::vector<FileChange> files;
    if (is_renamed) {
        for (const fs::path& path : sourceFiles(m_source_folder)) {
            if (path.filename() == list_path.filename()) {
                continue;
            }
            const std::optional<std::string> text = readFile(path);
            if (!text) {
                return {"viewer.name.cant_read", path.filename().string()};
            }
            std::string changed = *text;
            if (replaceWord(changed, change.after.name, "") > 0) {
                return {"viewer.name.used", path.filename().string()};
            }
            if (const int places = replaceWord(changed, change.before.name, change.after.name); places > 0) {
                files.push_back({path, *text, std::move(changed)});
                result.places += places;
                result.files++;
            }
        }
    }
    files.push_back({list_path, *list, std::move(new_list)});
    if (std::string failed; !writeAll(files, failed)) {
        return {"viewer.name.cant_write", failed};
    }
    LOG_INFO("viewer", "number {}: {} is now {}, changed in {} other places", change.before.number, change.before.name, change.after.name, result.places);
    return result;
}

NameChange AssetList::applyToNamesFile(const Change& change) const {
    std::string text = readFile(m_names_file).value_or("");
    const std::optional<FoundLine> found = findLine(text, change.before.kind, change.before.number);
    if ((found ? found->line : "") != change.line_before) {
        return {"viewer.name.list_changed", m_names_file.filename().string()};
    }
    if (!found) {
        if (!text.empty() && !text.ends_with('\n')) {
            text += '\n';
        }
        text += change.line_after + '\n';
    } else if (!change.line_after.empty()) {
        text.replace(found->start, found->line.size(), change.line_after);
    } else {
        const std::size_t end = text.find('\n', found->start);
        text.erase(found->start, end == std::string::npos ? end : end + 1 - found->start);
    }
    if (!writeFile(m_names_file, text)) {
        return {"viewer.name.cant_write", m_names_file.filename().string()};
    }
    return {};
}
