#include "mods/mod_description.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>
#include <system_error>
#include <utility>

#include "assets/asset_names.hpp"
#include "assets/heard_names.hpp"
#include "core/json.hpp"
#include "core/text_id.hpp"
#include "mods/mod.hpp"
#include "mods/mod_files.hpp"

namespace {

constexpr std::size_t MAX_ENTRIES = 1000;  // of each list; far more than any mod needs
constexpr std::size_t MAX_MOD_NAME_BYTES = 100;
constexpr std::size_t MAX_KEY_BYTES = 100;

constexpr std::pair<const char*, OptionKind> OPTION_KINDS[] = {
    {"switch", OptionKind::SWITCH}, {"choice", OptionKind::CHOICE}, {"number", OptionKind::NUMBER}, {"text", OptionKind::TEXT}};

bool isShortText(std::string_view text, std::size_t longest) {
    return text.size() <= longest && isPlainText(text) && text.find_first_of("\r\n\t") == std::string_view::npos;
}

// Reads the members of an object. Whatever nobody asked for is a mistake, such as a wrong name.
class EntryReader {
public:
    EntryReader(const Json& json, std::string place) : m_object(json.as<Json::Object>()), m_place(std::move(place)) {
        if (m_object == nullptr) {
            fail("must be an object: { ... }");
        }
    }

    template <typename T>
    bool take(std::string_view name, T& value, const char* wanted) {
        const Json* const json = find(name);
        if (json == nullptr) {
            return false;
        }
        const T* const found = json->as<T>();
        if (found == nullptr) {
            fail("\"" + std::string(name) + "\" must be " + wanted);
            return false;
        }
        value = *found;
        return true;
    }
    bool takeText(std::string_view name, std::string& value) { return take(name, value, "a text"); }
    const Json* find(std::string_view name) {
        if (m_object == nullptr) {
            return nullptr;
        }
        const auto found = std::ranges::find(*m_object, name, [](const auto& entry) { return std::string_view(entry.first); });
        if (found == m_object->end()) {
            return nullptr;
        }
        m_known.insert(found->first);
        return &found->second;
    }
    void fail(const std::string& problem) {
        if (m_problem.empty()) {
            m_problem = m_place + problem;
        }
    }
    // Empty if all was well.
    std::string finish() {
        for (std::size_t i = 0; m_object != nullptr && i < m_object->size(); i++) {
            if (!m_known.contains((*m_object)[i].first)) {
                fail("has an unknown entry \"" + (*m_object)[i].first + "\"");
            }
        }
        return m_problem;
    }

private:
    const Json::Object* m_object;
    std::string m_place;
    std::string m_problem;
    std::set<std::string> m_known;
};

std::optional<OptionValue> valueOf(const Json& json) {
    if (const bool* const yes = json.as<bool>()) {
        return *yes;
    }
    if (const double* const number = json.as<double>()) {
        return *number;
    }
    if (const std::string* const text = json.as<std::string>()) {
        return *text;
    }
    return std::nullopt;
}

std::string readOption(const Json& json, ModOption& option) {
    const Json* const id = json.find("id");
    const std::string* const name = id != nullptr ? id->as<std::string>() : nullptr;
    EntryReader entry(json, "option " + (name != nullptr ? "\"" + *name + "\" " : ""));
    std::string kind;
    entry.takeText("id", option.id);
    entry.takeText("label_key", option.label_key);
    entry.takeText("help_key", option.help_key);
    entry.takeText("kind", kind);
    entry.take("only_for_player", option.is_personal, "true or false");
    const auto found = std::ranges::find(OPTION_KINDS, kind, [](const auto& known) { return std::string(known.first); });
    if (found == std::end(OPTION_KINDS)) {
        entry.fail("needs a \"kind\": \"switch\", \"choice\", \"number\" or \"text\"");
        return entry.finish();
    }
    option.kind = found->second;
    if (option.kind == OptionKind::NUMBER) {
        const bool has_min = entry.take("min", option.min, "a number");
        const bool has_max = entry.take("max", option.max, "a number");
        if (!has_min || !has_max) {
            entry.fail("needs \"min\" and \"max\"");
        }
        entry.take("step", option.step, "a number");
    }
    Json::List choices;
    if (option.kind == OptionKind::CHOICE && !entry.take("choices", choices, "a list")) {
        entry.fail("needs \"choices\"");
    }
    for (const Json& choice : choices) {
        OptionChoice& added = option.choices.emplace_back();
        EntryReader reader(choice, "option \"" + option.id + "\": a choice ");
        if (!reader.takeText("value", added.value) || !reader.takeText("label_key", added.label_key)) {
            reader.fail("needs \"value\" and \"label_key\"");
        }
        if (const std::string problem = reader.finish(); !problem.empty()) {
            return problem;
        }
    }
    const Json* const usual = entry.find("default");
    const std::optional<OptionValue> value = usual != nullptr ? valueOf(*usual) : std::nullopt;
    if (!value) {
        entry.fail("needs a \"default\"");
    }
    option.usual = value.value_or(false);
    return entry.finish();
}

std::string readInput(const Json& json, ModInput& input) {
    EntryReader entry(json, "an input ");
    entry.takeText("id", input.id);
    entry.takeText("label_key", input.label_key);
    entry.takeText("key", input.key);
    entry.takeText("gamepad", input.pad);
    return entry.finish();
}

std::string findOptionProblem(const ModOption& option) {
    if (!isSafeName(option.id)) {
        return "\"id\" must be 1 to 32 small letters, digits and '_'";
    }
    if (option.label_key.empty() || !isShortText(option.label_key, MAX_KEY_BYTES) || !isShortText(option.help_key, MAX_KEY_BYTES)) {
        return "needs a \"label_key\"";
    }
    if (option.kind == OptionKind::NUMBER) {
        const bool is_good = std::isfinite(option.min) && std::isfinite(option.max) && std::isfinite(option.step) && option.step > 0 && option.min <= option.max;
        if (!is_good) {
            return "needs \"min\" up to \"max\", and a \"step\" above 0";
        }
    }
    if (option.kind == OptionKind::CHOICE) {
        std::set<std::string_view> values;
        for (const OptionChoice& choice : option.choices) {
            if (!isShortText(choice.value, MAX_OPTION_TEXT) || choice.label_key.empty() || !isShortText(choice.label_key, MAX_KEY_BYTES) || !values.insert(choice.value).second) {
                return "has a choice without a \"label_key\", or two with the same \"value\"";
            }
        }
        if (option.choices.empty() || option.choices.size() > MAX_ENTRIES) {
            return "needs \"choices\"";
        }
    }
    const std::optional<OptionValue> fitting = fitOption(option, option.usual);
    if (!fitting || (option.kind == OptionKind::NUMBER && *fitting != option.usual)) {
        return "can't have its \"default\"";
    }
    return "";
}

std::string findNamesProblem(const std::vector<std::string>& ids, const char* entry) {
    if (ids.size() > MAX_ENTRIES) {
        return std::string("\"") + entry + "\" has too many mods";
    }
    std::set<std::string_view> known;
    for (const std::string& id : ids) {
        if (!isSafeName(id) || !known.insert(id).second) {
            return std::string("\"") + entry + "\" must be a list of mod IDs, each once";
        }
    }
    return "";
}

// "sound" of "my_mod:sound_horn".
std::string_view kindOf(const TextId& id) {
    const std::string_view name = std::string_view(id.text()).substr(id.mod().size() + 1);
    return name.substr(0, std::min(name.find('_'), name.size()));
}

// Of the game a model, an animation, a sound, a song or an effect, and of the mod itself the same.
std::string findReplacesProblem(const Mod& mod) {
    if (mod.replaces.size() > MAX_ENTRIES) {
        return "\"replaces\" has more than 1000 entries";
    }
    for (const auto& [original, own] : mod.replaces) {
        const std::optional<TextId> from = TextId::parse(original), to = TextId::parse(own);
        constexpr std::string_view KINDS[] = {"model", "anim", "sound", "song", "effect"};
        const auto is_both = [&](std::string_view kind) { return kindOf(*from) == kind && kindOf(*to) == kind; };
        // Of models and animations it is looked at when they are used.
        const bool is_known = from && (kindOf(*from) == "model" || kindOf(*from) == "anim" || isGameAsset(*from) || numberIn(GAME_EFFECTS, *from) >= 0);
        if (!is_known || !to || from->mod() != "base" || to->mod() != mod.info.id || std::ranges::none_of(KINDS, is_both)) {
            return "\"replaces\" needs entries such as \"base:model_car_taxi\": \"" + (isSafeName(mod.info.id) ? mod.info.id : "my_mod") + ":model_taxi\"";
        }
    }
    return "";
}

std::string findSoundProblem(const Mod& mod) {
    const std::string own = isSafeName(mod.info.id) ? mod.info.id : "my_mod";
    std::size_t count = mod.songs.size();
    for (const auto& [group, members] : mod.sound_groups) {
        count += members.size();
        const std::optional<TextId> id = TextId::parse(group);
        if (!id || (id->mod() == "base" && numberIn(SOUND_GROUPS, *id) < 0)) {
            return "\"sound_groups\" needs groups such as \"base:crash_sounds\" or \"" + own + ":horns\"";
        }
        for (const SoundMember& member : members) {
            const std::optional<TextId> sound = TextId::parse(member.sound);
            if (!sound || kindOf(*sound) != "sound" || (sound->mod() != "base" && sound->mod() != mod.info.id)) {
                return "\"sound_groups\": \"" + group + "\" needs a list of sounds such as \"" + own + ":sound_horn\", or { \"sound\": \"" + own + ":sound_horn\", \"weight\": 2 }";
            }
            if (!(member.weight > 0 && member.weight <= 1000)) {
                return "\"sound_groups\": \"weight\" must be more than 0 and at most 1000";
            }
        }
    }
    for (const std::string& song : mod.songs) {
        const std::optional<TextId> id = TextId::parse(song);
        if (!id || kindOf(*id) != "song" || id->mod() != mod.info.id) {
            return "\"songs\" must be a list such as [\"" + own + ":song_night_ride\"]";
        }
    }
    return count > MAX_ENTRIES ? "\"sound_groups\" and \"songs\" have more than 1000 entries" : "";
}

// Text, or { "sound": ..., "weight": ... }.
SoundMember readSoundMember(const Json& json, std::string& problem) {
    SoundMember member;
    if (const std::string* const sound = json.as<std::string>()) {
        member.sound = *sound;
        return member;
    }
    EntryReader entry(json, "\"sound_groups\"");
    entry.takeText("sound", member.sound);
    double weight = 1;
    entry.take("weight", weight, "a number");
    member.weight = static_cast<float>(weight);
    problem = entry.finish();
    return member;
}

Json list(const std::vector<std::string>& texts) {
    Json::List result;
    std::ranges::transform(texts, std::back_inserter(result), [](const std::string& text) { return Json{text}; });
    return {result};
}

}  // namespace

std::string readDescription(std::string_view text, Mod& mod) {
    std::string error;
    const std::optional<Json> json = parseJson(text, error);
    if (!json) {
        return error;
    }
    if (json->as<Json::Object>() == nullptr) {
        return "must be an object: { \"id\": \"my_mod\", ... }";
    }
    EntryReader entry(*json, "");
    entry.takeText("id", mod.info.id);
    entry.takeText("name", mod.name);
    entry.take("shared", mod.is_shared, "true or false");
    double version = 0;
    if (entry.take("version", version, "a number") && version >= 1 && version <= UINT32_MAX && version == std::floor(version)) {
        mod.info.version = static_cast<std::uint32_t>(version);
    }
    if (const Json* const kind = entry.find("kind")) {
        const std::string* const name = kind->as<std::string>();
        if (name == nullptr || (*name != "gameplay" && *name != "visual")) {
            return "\"kind\" must be \"gameplay\" or \"visual\"";
        }
        mod.info.kind = *name == "visual" ? ModKind::VISUAL : ModKind::GAMEPLAY;
    }
    for (const auto& [name, ids] : {std::pair{"needs", &mod.needs}, {"works_with", &mod.works_with}}) {
        Json::List found;
        entry.take(name, found, "a list of mod IDs");
        for (const Json& id : found) {
            const std::string* const known = id.as<std::string>();
            ids->push_back(known != nullptr ? *known : "");  // an empty one is refused later
        }
    }
    Json::Object replaces;
    entry.take("replaces", replaces, "an object: { \"base:model_car_taxi\": \"my_mod:model_taxi\" }");
    for (const auto& [original, own] : replaces) {
        const std::string* const id = own.as<std::string>();
        if (!mod.replaces.emplace(original, id != nullptr ? *id : "").second) {  // an empty one is refused later
            return "\"replaces\" has \"" + original + "\" twice";
        }
    }
    Json::Object groups;
    entry.take("sound_groups", groups, "an object: { \"base:crash_sounds\": [\"my_mod:sound_crunch\"] }");
    for (const auto& [group, list] : groups) {
        const Json::List* const sounds = list.as<Json::List>();
        if (sounds == nullptr || mod.sound_groups.contains(group)) {
            return "\"sound_groups\" needs a list for each group, and each only once";
        }
        std::string problem;
        for (const Json& sound : *sounds) {
            mod.sound_groups[group].push_back(readSoundMember(sound, problem));
            if (!problem.empty()) {
                return problem;
            }
        }
    }
    Json::List songs;
    entry.take("songs", songs, "a list of songs");
    for (const Json& song : songs) {
        const std::string* const id = song.as<std::string>();
        mod.songs.push_back(id != nullptr ? *id : "");  // an empty one is refused later
    }
    Json::List options, inputs;
    entry.take("options", options, "a list");
    entry.take("inputs", inputs, "a list");
    for (const Json& option : options) {
        if (const std::string problem = readOption(option, mod.options.emplace_back()); !problem.empty()) {
            return problem;
        }
    }
    for (const Json& input : inputs) {
        if (const std::string problem = readInput(input, mod.inputs.emplace_back()); !problem.empty()) {
            return problem;
        }
    }
    return entry.finish();
}

std::string findDescriptionProblem(const Mod& mod) {
    if (!isSafeName(mod.info.id)) {
        return "\"id\" must be 1 to 32 small letters, digits and '_'";
    }
    if (mod.info.version == 0) {
        return "\"version\" must be a whole number from 1";
    }
    if (mod.name.empty() || !isShortText(mod.name, MAX_MOD_NAME_BYTES)) {
        return "\"name\" must be a text of 1 to 100 bytes";
    }
    for (const auto& [name, ids] : {std::pair{"needs", &mod.needs}, {"works_with", &mod.works_with}}) {
        if (const std::string problem = findNamesProblem(*ids, name); !problem.empty()) {
            return problem;
        }
    }
    if (const std::string problem = findSoundProblem(mod); !problem.empty()) {
        return problem;
    }
    if (const std::string problem = findReplacesProblem(mod); !problem.empty()) {
        return problem;
    }
    if (mod.options.size() > MAX_ENTRIES || mod.inputs.size() > MAX_ENTRIES) {
        return "has more than 1000 options or inputs";
    }
    std::set<std::string_view> ids;
    for (const ModOption& option : mod.options) {
        std::string problem = findOptionProblem(option);
        if (problem.empty() && !ids.insert(option.id).second) {
            problem = "is there twice";
        }
        if (!problem.empty()) {
            return "option \"" + (isSafeName(option.id) ? option.id : "") + "\" " + problem;
        }
    }
    ids.clear();
    for (const ModInput& input : mod.inputs) {
        if (!isSafeName(input.id) || !ids.insert(input.id).second || input.label_key.empty() || !isShortText(input.label_key, MAX_KEY_BYTES) ||
            !isShortText(input.key, MAX_KEY_BYTES) || !isShortText(input.pad, MAX_KEY_BYTES)) {
            return "each of \"inputs\" needs its own \"id\" of small letters, digits and '_', and a \"label_key\"";
        }
    }
    if (mod.info.kind == ModKind::VISUAL && !mod.inputs.empty()) {
        return "\"inputs\" are only for gameplay mods";
    }
    return "";
}

std::string writeDescription(const Mod& mod) {
    Json::Object object = {
        {"id", {mod.info.id}},
        {"version", {static_cast<double>(mod.info.version)}},
        {"name", {mod.name}},
        {"kind", {std::string(mod.info.kind == ModKind::VISUAL ? "visual" : "gameplay")}},
    };
    if (!mod.is_shared) {
        object.emplace_back("shared", Json{false});
    }
    if (!mod.needs.empty()) {
        object.emplace_back("needs", list(mod.needs));
    }
    if (!mod.works_with.empty()) {
        object.emplace_back("works_with", list(mod.works_with));
    }
    if (!mod.replaces.empty()) {
        Json::Object replaces;
        for (const auto& [original, own] : mod.replaces) {
            replaces.emplace_back(original, Json{own});
        }
        object.emplace_back("replaces", Json{replaces});
    }
    if (!mod.sound_groups.empty()) {
        Json::Object groups;
        for (const auto& [group, members] : mod.sound_groups) {
            Json::List sounds;
            std::ranges::transform(members, std::back_inserter(sounds), [](const SoundMember& member) {
                return Json{Json::Object{{"sound", {member.sound}}, {"weight", {static_cast<double>(member.weight)}}}};
            });
            groups.emplace_back(group, Json{sounds});
        }
        object.emplace_back("sound_groups", Json{groups});
    }
    if (!mod.songs.empty()) {
        object.emplace_back("songs", list(mod.songs));
    }
    Json::List options;
    for (const ModOption& option : mod.options) {
        const auto kind = std::ranges::find(OPTION_KINDS, option.kind, [](const auto& known) { return known.second; });
        Json::Object entry = {{"id", {option.id}}, {"kind", {std::string(kind->first)}}, {"label_key", {option.label_key}}};
        if (!option.help_key.empty()) {
            entry.emplace_back("help_key", Json{option.help_key});
        }
        entry.emplace_back("default", std::visit([](const auto& value) { return Json{value}; }, option.usual));
        if (option.kind == OptionKind::NUMBER) {
            entry.emplace_back("min", Json{option.min});
            entry.emplace_back("max", Json{option.max});
            entry.emplace_back("step", Json{option.step});
        }
        if (option.kind == OptionKind::CHOICE) {
            Json::List choices;
            for (const OptionChoice& choice : option.choices) {
                choices.push_back({Json::Object{{"value", {choice.value}}, {"label_key", {choice.label_key}}}});
            }
            entry.emplace_back("choices", Json{choices});
        }
        if (option.is_personal) {
            entry.emplace_back("only_for_player", Json{true});
        }
        options.push_back({entry});
    }
    if (!options.empty()) {
        object.emplace_back("options", Json{options});
    }
    Json::List inputs;
    for (const ModInput& input : mod.inputs) {
        Json::Object entry = {{"id", {input.id}}, {"label_key", {input.label_key}}};
        if (!input.key.empty()) {
            entry.emplace_back("key", Json{input.key});
        }
        if (!input.pad.empty()) {
            entry.emplace_back("gamepad", Json{input.pad});
        }
        inputs.push_back({entry});
    }
    if (!inputs.empty()) {
        object.emplace_back("inputs", Json{inputs});
    }
    return writeJson({object});
}

std::optional<OptionValue> fitOption(const ModOption& option, const OptionValue& value) {
    const std::string* const text = std::get_if<std::string>(&value);
    switch (option.kind) {
        case OptionKind::SWITCH: return std::holds_alternative<bool>(value) ? std::optional(value) : std::nullopt;
        case OptionKind::CHOICE: return text != nullptr && std::ranges::find(option.choices, *text, &OptionChoice::value) != option.choices.end() ? std::optional(value) : std::nullopt;
        case OptionKind::TEXT: return text != nullptr && isShortText(*text, MAX_OPTION_TEXT) ? std::optional(value) : std::nullopt;
        case OptionKind::NUMBER: break;
    }
    const double* const number = std::get_if<double>(&value);
    if (number == nullptr || !(*number >= option.min && *number <= option.max)) {
        return std::nullopt;
    }
    if (*number == option.max || value == option.usual) {
        return value;  // also if no whole number of steps leads there
    }
    return std::min(option.min + std::round((*number - option.min) / option.step) * option.step, option.max);
}

std::string optionToText(const OptionValue& value) {
    if (const bool* const yes = std::get_if<bool>(&value)) {
        return *yes ? "on" : "off";
    }
    if (const std::string* const text = std::get_if<std::string>(&value)) {
        return *text;
    }
    char digits[64];
    const auto [end, error] = std::to_chars(digits, digits + sizeof(digits), std::get<double>(value));
    return {digits, error == std::errc() ? end : digits};
}

std::optional<OptionValue> optionFromText(const ModOption& option, std::string_view text) {
    switch (option.kind) {
        case OptionKind::SWITCH: return text == "on" || text == "off" ? std::optional<OptionValue>(text == "on") : std::nullopt;
        case OptionKind::CHOICE:
        case OptionKind::TEXT: return fitOption(option, std::string(text));
        case OptionKind::NUMBER: break;
    }
    double number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc() && end == text.data() + text.size() ? fitOption(option, number) : std::nullopt;
}
