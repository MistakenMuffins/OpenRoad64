#include "animation_file.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <span>
#include <stdexcept>

#include "core/json.hpp"
#include "glb.hpp"
#include "model_places.hpp"

namespace {

constexpr std::array<std::string_view, FIGURE_KIND_COUNT> FIGURES = {"sport", "cruiser", "foot"};
constexpr std::array<std::string_view, GESTURE_END_COUNT> ENDS = {"stops", "stays", "repeats"};

struct WrongAnimation : std::runtime_error {
    using std::runtime_error::runtime_error;
};
template <typename... Args>
[[noreturn]] void refuse(std::format_string<Args...> text, Args&&... args) {
    throw WrongAnimation(std::format(text, std::forward<Args>(args)...));
}

// What comes from the file, short enough for a message.
std::string shown(std::string_view name) {
    constexpr std::size_t LONGEST_SHOWN = 40;
    return std::string(name.substr(0, LONGEST_SHOWN));
}

// `where` names the thing for the reader: "key 3".
const Json::Object& objectIn(const Json& json, std::string_view where, std::span<const std::string_view> names) {
    const Json::Object* const object = json.as<Json::Object>();
    if (object == nullptr) {
        refuse("{} has to be an object", where);
    }
    for (const auto& [name, value] : *object) {
        if (std::ranges::find(names, name) == names.end()) {
            refuse("{} has an unknown entry '{}'", where, shown(name));
        }
    }
    return *object;
}

float numberIn(const Json& json, std::string_view name, float least, float most) {
    const double* const value = json.as<double>();
    if (value == nullptr || !(*value >= static_cast<double>(least) - 1e-6 && *value <= static_cast<double>(most) + 1e-6)) {
        refuse("{} has to be a number from {} to {}", name, least, most);
    }
    return std::clamp(static_cast<float>(*value), least, most);
}

Vec3f vectorIn(const Json& json, std::string_view name, float most) {
    const Json::List* const list = json.as<Json::List>();
    if (list == nullptr || list->size() != 3) {
        refuse("{} needs three numbers", name);
    }
    return {numberIn((*list)[0], name, -most, most), numberIn((*list)[1], name, -most, most), numberIn((*list)[2], name, -most, most)};
}

template <typename Choice, std::size_t COUNT>
Choice choiceIn(const Json& json, std::string_view name, const std::array<std::string_view, COUNT>& choices) {
    const std::string* const text = json.as<std::string>();
    const auto found = text != nullptr ? std::ranges::find(choices, std::string_view(*text)) : choices.end();
    if (found == choices.end()) {
        std::string all;
        for (const std::string_view choice : choices) {
            all += std::format("{}'{}'", all.empty() ? "" : ", ", choice);
        }
        refuse("'{}' has to be one of {}", name, all);
    }
    return static_cast<Choice>(found - choices.begin());
}

AnimationFile::Key readKey(const Json& json, std::size_t number, float seconds) {
    constexpr std::string_view NAMES[] = {"at", "move", "bones"};
    const std::string where = std::format("key {}", number);
    objectIn(json, where, NAMES);
    const Json* const at = json.find("at");
    if (at == nullptr) {
        refuse("{} needs 'at'", where);
    }
    AnimationFile::Key key;
    key.at = numberIn(*at, where + ": 'at'", 0, seconds);
    if (const Json* const move = json.find("move")) {
        key.move = vectorIn(*move, where + ": 'move'", AnimationFile::FARTHEST);
    }
    if (const Json* const bones = json.find("bones")) {
        for (const auto& [name, turn] : objectIn(*bones, where, RIDER_BONE_NAMES)) {
            const auto bone = static_cast<std::size_t>(std::ranges::find(RIDER_BONE_NAMES, name) - RIDER_BONE_NAMES.begin());
            key.turns[bone] = vectorIn(turn, std::format("{}: '{}'", where, name), AnimationFile::MOST_DEGREES);
        }
    }
    if (key.isEmpty()) {
        refuse("{} moves nothing", where);
    }
    return key;
}

AnimationFile readAll(const Json& json) {
    constexpr std::string_view NAMES[] = {"for", "seconds", "end", "from", "mirrored", "keys"};
    objectIn(json, "the file", NAMES);
    AnimationFile animation;
    if (const Json* const figure = json.find("for")) {
        animation.figure = choiceIn<FigureKind>(*figure, "for", FIGURES);
    }
    const Json* const seconds = json.find("seconds");
    if (seconds == nullptr) {
        refuse("the file needs 'seconds'");
    }
    animation.seconds = numberIn(*seconds, "'seconds'", AnimationFile::SHORTEST, AnimationFile::LONGEST);
    if (const Json* const end = json.find("end")) {
        animation.end = choiceIn<GestureEnd>(*end, "end", ENDS);
    }
    if (const Json* const from = json.find("from")) {
        const std::string* const text = from->as<std::string>();
        animation.from = text != nullptr ? TextId::parse(*text).value_or(TextId()) : TextId();
        if (!figureOf(animation.from)) {
            refuse("'from' has to be an animation of the game's riders or people, such as 'base:anim_rider_sport_taunt'");
        }
    }
    if (const Json* const mirrored = json.find("mirrored")) {
        if (mirrored->as<bool>() == nullptr) {
            refuse("'mirrored' has to be true or false");
        }
        animation.is_mirrored = *mirrored->as<bool>();
    }
    const Json* const keys = json.find("keys");
    const Json::List* const list = keys != nullptr ? keys->as<Json::List>() : nullptr;
    if (keys != nullptr && list == nullptr) {
        refuse("'keys' has to be a list");
    }
    if (list != nullptr && list->size() > AnimationFile::MOST_KEYS) {
        refuse("it has more than {} keys", AnimationFile::MOST_KEYS);
    }
    for (std::size_t i = 0; list != nullptr && i < list->size(); i++) {
        AnimationFile::Key key = readKey((*list)[i], i + 1, animation.seconds);
        if (!animation.keys.empty() && key.at <= animation.keys.back().at) {
            refuse("key {} has to be later than the one before", i + 1);
        }
        animation.keys.push_back(key);
    }
    if (animation.keys.empty() && animation.from.empty()) {
        refuse("it has no keys, so it moves nothing");
    }
    return animation;
}

// Three digits are enough for all of them, and no -0.
std::string numberText(float value) { return std::format("{}", std::round(static_cast<double>(value) * 1000) / 1000 + 0.0); }
std::string vectorText(const Vec3f& vector) { return std::format("[{}, {}, {}]", numberText(vector.x), numberText(vector.y), numberText(vector.z)); }

std::string keyText(const AnimationFile::Key& key) {
    std::string bones;
    for (std::size_t i = 0; i < key.turns.size(); i++) {
        if (key.turns[i]) {
            bones += std::format("{}\"{}\": {}", bones.empty() ? "" : ", ", RIDER_BONE_NAMES[i], vectorText(*key.turns[i]));
        }
    }
    return std::format("{{ \"at\": {}{}{} }}", numberText(key.at), key.move ? ", \"move\": " + vectorText(*key.move) : "", bones.empty() ? "" : ", \"bones\": { " + bones + " }");
}

}  // namespace

bool AnimationFile::Key::isEmpty() const {
    return !move && std::ranges::none_of(turns, [](const std::optional<Vec3f>& turn) { return turn.has_value(); });
}

std::optional<AnimationFile> readAnimationFile(std::string_view text, std::string& problem) {
    if (text.size() > AnimationFile::MOST_BYTES) {
        problem = "it is larger than 1 MB";
        return std::nullopt;
    }
    const std::optional<Json> json = parseJson(text, problem);
    if (!json) {
        return std::nullopt;
    }
    try {
        return readAll(*json);
    } catch (const WrongAnimation& wrong) {
        problem = wrong.what();
        return std::nullopt;
    }
}

// With a line for each key, which writeJson() would spread over dozens.
std::string writeAnimationFile(const AnimationFile& animation) {
    std::string text = std::format("{{\n    \"for\": \"{}\",\n    \"seconds\": {},\n    \"end\": \"{}\",\n", FIGURES[static_cast<std::size_t>(animation.figure)],
                                   numberText(animation.seconds), ENDS[static_cast<std::size_t>(animation.end)]);
    if (!animation.from.empty()) {
        text += std::format("    \"from\": \"{}\",\n", animation.from.text());
        text += animation.is_mirrored ? "    \"mirrored\": true,\n" : "";
    }
    text += "    \"keys\": [";
    for (std::size_t i = 0; i < animation.keys.size(); i++) {
        text += (i > 0 ? ",\n        " : "\n        ") + keyText(animation.keys[i]);
    }
    return text + (animation.keys.empty() ? "]\n}\n" : "\n    ]\n}\n");
}

bool isMovementFile(std::string_view path) { return path.starts_with("anims/") && (path.ends_with(".glb") || path.ends_with(ANIMATION_FILE_ENDING)); }

std::optional<MovementLength> checkMovement(std::string_view path, std::string_view contents, std::string& problem) {
    if (path.ends_with(ANIMATION_FILE_ENDING)) {
        const std::optional<AnimationFile> file = readAnimationFile(contents, problem);
        return file ? std::optional(MovementLength{file->seconds, file->end}) : std::nullopt;
    }
    const std::optional<Animation> read = readGlbAnimation(contents, {nullptr, RIDER_BONE_NAMES}, "", problem);
    return read ? std::optional(MovementLength{read->seconds, GestureEnd::STOPS}) : std::nullopt;
}
