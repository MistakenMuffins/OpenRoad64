#include "movement_edit.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <sstream>
#include <system_error>
#include <utility>

#include "animation/made_animation.hpp"
#include "core/json.hpp"
#include "debug/log.hpp"

namespace fs = std::filesystem;

namespace {

constexpr const char* ANIMATIONS = "anims";
constexpr std::string_view FILE_START = "anim_";
constexpr std::string_view FIRST_LINE = "-- The Animation Maker writes these lines. With any other line in here it leaves the file alone.";
constexpr std::string_view ADDING = "content.addAnimation(", GROUPING = "content.addToGroup(";

// The key at that time, a new one if there is none. Null if there is no room for that.
AnimationFile::Key* keyFor(AnimationFile& animation, float seconds) {
    if (const std::optional<std::size_t> key = keyAt(animation, seconds)) {
        return &animation.keys[*key];
    }
    if (animation.keys.size() >= AnimationFile::MOST_KEYS) {
        return nullptr;
    }
    const auto next = std::ranges::upper_bound(animation.keys, seconds, {}, &AnimationFile::Key::at);
    return &*animation.keys.insert(next, {.at = std::clamp(seconds, 0.0f, animation.seconds)});
}

std::string_view groupOf(MovementUse use) { return use == MovementUse::TAUNTS ? RIDER_TAUNTS : RIDER_FINISHES; }

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);) {
        if (line.ends_with('\r')) {
            line.pop_back();
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

// Whether nobody but save() has written it.
bool isOurs(const std::vector<std::string>& lines) {
    return !lines.empty() && lines.front() == FIRST_LINE && std::ranges::all_of(lines.begin() + 1, lines.end(), [](const std::string& line) {
        return line.empty() || line.starts_with(ADDING) || line.starts_with(GROUPING);
    });
}

std::string textOf(const std::vector<std::string>& lines) {
    std::string text;
    for (const std::string& line : lines) {
        text += line + "\n";
    }
    return text;
}

// Those about this movement.
bool eraseLines(std::vector<std::string>& lines, const std::string& id) {
    return std::erase_if(lines, [&](const std::string& line) { return line.find(std::format("\"{}\"", id)) != std::string::npos; }) > 0;
}

}  // namespace

// --- The keys ---

float toFrame(float seconds) { return std::round(seconds / FRAME_SECONDS) * FRAME_SECONDS; }

std::optional<std::size_t> keyAt(const AnimationFile& animation, float seconds) {
    const auto found = std::ranges::find_if(animation.keys, [&](const AnimationFile::Key& key) { return std::abs(key.at - seconds) < FRAME_SECONDS / 2; });
    return found != animation.keys.end() ? std::optional(static_cast<std::size_t>(found - animation.keys.begin())) : std::nullopt;
}

std::optional<float> keyBeside(const AnimationFile& animation, float seconds, int direction) {
    std::optional<float> found;
    for (const AnimationFile::Key& key : animation.keys) {
        if (direction > 0 ? key.at > seconds + FRAME_SECONDS / 2 && !found : key.at < seconds - FRAME_SECONDS / 2) {
            found = key.at;
        }
    }
    return found;
}

bool setTurn(AnimationFile& animation, std::size_t bone, float seconds, const Vec3f& degrees) {
    AnimationFile::Key* const key = keyFor(animation, seconds);
    if (key != nullptr) {
        key->turns[bone] = degrees;
    }
    return key != nullptr;
}

bool setMove(AnimationFile& animation, float seconds, const Vec3f& metres) {
    AnimationFile::Key* const key = keyFor(animation, seconds);
    if (key != nullptr) {
        constexpr float MOST = AnimationFile::FARTHEST;
        key->move = Vec3f{std::clamp(metres.x, -MOST, MOST), std::clamp(metres.y, -MOST, MOST), std::clamp(metres.z, -MOST, MOST)};
    }
    return key != nullptr;
}

bool addKey(AnimationFile& animation, const Assets& assets, float seconds, std::size_t bone, const Vec3f& turn) {
    const MadeAnimation made(animation, assets);
    AnimationFile::Key now;
    for (const AnimationFile::Key& key : animation.keys) {
        for (std::size_t i = 0; i < key.turns.size(); i++) {
            now.turns[i] = key.turns[i] ? std::optional(made.turnAt(i, seconds)) : now.turns[i];
        }
        now.move = key.move ? std::optional(made.moveAt(seconds)) : now.move;
    }
    now.turns[bone] = now.turns[bone].value_or(turn);
    return putKey(animation, now, seconds);
}

void deleteKey(AnimationFile& animation, std::size_t key) { animation.keys.erase(animation.keys.begin() + static_cast<std::ptrdiff_t>(key)); }

void moveKey(AnimationFile& animation, std::size_t key, float seconds) {
    const AnimationFile::Key moved = animation.keys[key];
    deleteKey(animation, key);
    putKey(animation, moved, seconds);
}

bool putKey(AnimationFile& animation, AnimationFile::Key key, float seconds) {
    AnimationFile::Key* const place = keyFor(animation, seconds);
    if (place != nullptr) {
        key.at = place->at;
        *place = key;
    }
    return place != nullptr;
}

void freeBone(AnimationFile& animation, std::size_t bone) {
    for (AnimationFile::Key& key : animation.keys) {
        key.turns[bone].reset();
        if (bone == 0) {
            key.move.reset();
        }
    }
    std::erase_if(animation.keys, [](const AnimationFile::Key& key) { return key.isEmpty(); });
}

void mirror(AnimationFile& animation) {
    animation.is_mirrored = !animation.is_mirrored && !animation.from.empty();
    for (AnimationFile::Key& key : animation.keys) {
        const auto turns = key.turns;
        for (std::size_t i = 0; i < turns.size(); i++) {
            const std::optional<Vec3f>& other = turns[static_cast<std::size_t>(OTHER_SIDE[i])];
            key.turns[i] = other ? std::optional(Vec3f{-other->x, other->y, -other->z}) : std::nullopt;
        }
        if (key.move) {
            key.move->y = -key.move->y;
        }
    }
}

void setLength(AnimationFile& animation, float seconds) {
    const float last = animation.keys.empty() ? 0 : animation.keys.back().at;
    animation.seconds = std::clamp(std::max(seconds, last), AnimationFile::SHORTEST, AnimationFile::LONGEST);
}

// --- The document ---

MovementDocument::MovementDocument(fs::path mods) : m_folder(std::move(mods)) {
    findMods();
    // The first one that has some already.
    m_mod = m_entries.empty() ? m_mods.size() - 1 : m_entries.front().mod;
    begin({});
}

void MovementDocument::findMods() {
    m_mods = writableMods(m_folder, FIRST_MOD);
    m_entries.clear();
    for (std::size_t i = 0; i < m_mods.size(); i++) {
        std::vector<std::string> names;
        std::error_code error;
        for (fs::directory_iterator entry(m_mods[i].folder / ANIMATIONS, error); !error && entry != fs::directory_iterator(); entry.increment(error)) {
            const std::u8string stem = entry->path().stem().u8string();
            const std::string name(stem.begin(), stem.end());
            if (entry->path().extension() == ANIMATION_FILE_ENDING && name.starts_with(FILE_START) && isSafeName(name)) {
                names.push_back(name.substr(FILE_START.size()));
            }
        }
        std::ranges::sort(names);
        std::ranges::transform(names, std::back_inserter(m_entries), [i](std::string& name) { return Entry{i, std::move(name)}; });
    }
}

std::string MovementDocument::filePath() const { return std::format("{}/{}{}{}", ANIMATIONS, FILE_START, m_name, ANIMATION_FILE_ENDING); }

std::string MovementDocument::stateText() const { return std::format("{} {}\n{}", id(), static_cast<int>(m_use), writeAnimationFile(m_animation)); }
bool MovementDocument::isSaved() const { return stateText() == m_saved; }

bool MovementDocument::open(std::size_t entry) {
    const Entry chosen = m_entries[entry];
    const std::string file = std::format("{}{}{}", FILE_START, chosen.name, ANIMATION_FILE_ENDING);
    std::optional<AnimationFile> read = readAnimationFile(readModFile(m_mods[chosen.mod].folder / ANIMATIONS / file), m_problem);
    if (!read) {
        LOG_WARNING("mods", "{}/{}/{}: {}", m_mods[chosen.mod].id, ANIMATIONS, file, m_problem);
        return false;
    }
    m_mod = chosen.mod;
    begin(std::move(*read));
    m_name = chosen.name;
    m_use = readUse(id());
    m_opened = id();
    m_opened_replaces = replacedId();
    m_saved = stateText();
    return true;
}

void MovementDocument::begin(AnimationFile animation) {
    m_undo.clear();
    m_redo.clear();
    m_problem.clear();
    m_opened.clear();
    m_use = MovementUse::SCRIPTS;
    m_name = FIRST_NAME;
    for (int number = 2; isNameTaken(); number++) {
        m_name = std::format("{}_{}", FIRST_NAME, number);
    }
    show(std::move(animation));
    m_saved = stateText();
}

void MovementDocument::nextMod(int direction) { m_mod = (m_mod + (direction < 0 ? m_mods.size() - 1 : 1)) % m_mods.size(); }

void MovementDocument::rename(const std::string& name) {
    if (isSafeName(std::string(FILE_START) + name)) {
        m_name = name;
    }
}

bool MovementDocument::isNameTaken() const {
    std::error_code error;
    return id() != m_opened && (fs::exists(m_mods[m_mod].folder / filePath(), error) || isHidden());
}

bool MovementDocument::isHidden() const {
    std::error_code error;
    return fs::exists((m_mods[m_mod].folder / filePath()).replace_extension(".glb"), error);
}

// Which of the game's animations one for people on foot replaces. Empty for a rider's.
std::string MovementDocument::replacedId() const {
    if (m_animation.figure != FigureKind::FOOT) {
        return {};
    }
    return (figureOf(m_animation.from) == FigureKind::FOOT ? m_animation.from : baseId(ANIM_PEDESTRIAN_WALK)).text();
}

std::string MovementDocument::lines() const {
    const std::string animation = std::format("{}:{}{}", mod(), FILE_START, m_name);
    if (m_animation.figure == FigureKind::FOOT) {
        return std::format("\"replaces\": {{ \"{}\": \"{}\" }}", replacedId(), animation);
    }
    const std::string adds = std::format("{}\"{}\", {{ animation = \"{}\" }})", ADDING, id(), animation);
    return m_use == MovementUse::SCRIPTS ? adds : std::format("{}\n{}\"{}\", \"{}\")", adds, GROUPING, groupOf(m_use), id());
}

MovementUse MovementDocument::readUse(const std::string& id) const {
    const std::string script = readModFile(m_mods[m_mod].folder / "main.lua");
    for (const MovementUse use : {MovementUse::TAUNTS, MovementUse::FINISHES}) {
        if (script.find(std::format("{}\"{}\", \"{}\"", GROUPING, groupOf(use), id)) != std::string::npos) {
            return use;
        }
    }
    return MovementUse::SCRIPTS;
}

// Whether they are in the mod afterwards. What somebody else has written stays as it is.
bool MovementDocument::addLines() const {
    const fs::path path = m_mods[m_mod].folder / "main.lua";
    std::vector<std::string> all = linesOf(readModFile(path));
    std::error_code error;
    if (fs::exists(path, error) && !isOurs(all)) {
        const std::string script = readModFile(path), animation = std::format(":{}{}", FILE_START, m_name);
        return (script.find(animation + '"') != std::string::npos || script.find(animation + '\'') != std::string::npos) && readUse(id()) == m_use;
    }
    if (all.empty()) {
        all.emplace_back(FIRST_LINE);
    }
    eraseLines(all, id());
    const std::vector<std::string> own = linesOf(lines());
    all.insert(all.end(), own.begin(), own.end());
    return writeModFile(path, textOf(all));
}

// For one that was a rider's before.
void MovementDocument::takeLinesOut() const {
    const fs::path path = m_mods[m_mod].folder / "main.lua";
    std::vector<std::string> all = linesOf(readModFile(path));
    if (isOurs(all) && eraseLines(all, id())) {
        writeModFile(path, textOf(all));
    }
}

// The same for people on foot: "replaces" in mod.json, unless that has another animation for them. What this one replaced
// before is free again.
bool MovementDocument::writeReplacing() const {
    const fs::path path = m_mods[m_mod].folder / "mod.json";
    std::string problem;
    std::optional<Json> description = parseJson(readModFile(path), problem);
    Json::Object* const members = description ? std::get_if<Json::Object>(&description->value) : nullptr;
    if (members == nullptr) {
        return false;
    }
    auto replaces = std::ranges::find(*members, "replaces", &std::pair<std::string, Json>::first);
    if (replaces == members->end()) {
        replaces = members->insert(members->end(), {"replaces", Json{Json::Object()}});
    }
    Json::Object* const entries = std::get_if<Json::Object>(&replaces->second.value);
    if (entries == nullptr) {
        return false;
    }
    const std::string original = replacedId(), own = std::format("{}:{}{}", mod(), FILE_START, m_name);
    const auto isOwn = [&](const Json& json) { return json.as<std::string>() != nullptr && *json.as<std::string>() == own; };
    if (id() == m_opened && original != m_opened_replaces) {
        std::erase_if(*entries, [&](const std::pair<std::string, Json>& entry) { return entry.first == m_opened_replaces && isOwn(entry.second); });
    }
    if (const auto there = std::ranges::find(*entries, original, &std::pair<std::string, Json>::first); there != entries->end()) {
        if (!isOwn(there->second)) {
            return false;
        }
    } else if (!original.empty()) {
        entries->emplace_back(original, Json{own});
    }
    return writeModFile(path, writeJson(*description));
}

MovementDocument::Saved MovementDocument::save() {
    const ModFolder& place = m_mods[m_mod];
    const std::string text = writeAnimationFile(m_animation);
    std::string problem;
    if (!readAnimationFile(text, problem)) {
        LOG_WARNING("mods", "{}/{} isn't written, as it couldn't be read again: {}", place.id, filePath(), problem);
        return Saved::NOT;
    }
    if (place.is_new && !makeMod(place)) {
        return Saved::NOT;
    }
    std::error_code error;
    fs::create_directories(place.folder / ANIMATIONS, error);
    if (error || !writeModFile(place.folder / filePath(), text)) {
        LOG_ERROR("mods", "can't write {}/{}", place.id, filePath());
        return Saved::NOT;
    }
    const bool is_on_foot = m_animation.figure == FigureKind::FOOT;
    if (is_on_foot) {
        takeLinesOut();
    }
    const bool has_replaced = id() == m_opened && !m_opened_replaces.empty();
    const bool is_replacing_right = !(is_on_foot || has_replaced) || writeReplacing();
    const bool has_lines = is_replacing_right && (is_on_foot || addLines());
    const std::string mod_id = place.id;
    findMods();
    m_mod = static_cast<std::size_t>(std::ranges::find(m_mods, mod_id, &ModFolder::id) - m_mods.begin()) % m_mods.size();
    m_opened = id();
    m_opened_replaces = replacedId();
    m_saved = stateText();
    return has_lines ? Saved::YES : Saved::WITHOUT_LINES;
}

void MovementDocument::change(AnimationFile animation) {
    constexpr std::size_t MOST_STEPS = 200;
    m_undo.push_back(std::move(m_animation));
    if (m_undo.size() > MOST_STEPS) {
        m_undo.erase(m_undo.begin());
    }
    m_redo.clear();
    show(std::move(animation));
}

void MovementDocument::show(AnimationFile animation) {
    m_animation = std::move(animation);
    m_revision++;
}

bool MovementDocument::undo() {
    if (m_undo.empty()) {
        return false;
    }
    m_redo.push_back(std::exchange(m_animation, std::move(m_undo.back())));
    m_undo.pop_back();
    m_revision++;
    return true;
}

bool MovementDocument::redo() {
    if (m_redo.empty()) {
        return false;
    }
    m_undo.push_back(std::exchange(m_animation, std::move(m_redo.back())));
    m_redo.pop_back();
    m_revision++;
    return true;
}
