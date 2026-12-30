#include "mod_pages.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

#include "core/lang.hpp"
#include "core/text_id.hpp"
#include "game_ui.hpp"
#include "input_labels.hpp"

namespace {

constexpr std::size_t MOST_LETTERS = 100;  // of an option that is a text

std::string onOff(bool on) { return langText(on ? "settings.on" : "settings.off"); }

MenuRow heading(const std::string& label) { return {RowKind::HEADING, label, "", "", {}}; }

std::string listed(const std::vector<std::string>& ids) {
    std::string text;
    for (const std::string& id : ids) {
        text += (text.empty() ? "" : ", ") + id;
    }
    return text;
}

}  // namespace

ModPages::ModPages(GameUi& ui, Settings& settings, const RaceChoices& choices) : m_ui(ui), m_settings(settings), m_choices(choices) {}

void ModPages::open(bool is_in_race) {
    m_is_in_race = is_in_race;
    m_mod.clear();
    m_ui.load();
    m_host_mods = m_ui.modsOnlyOfHost();
}

void ModPages::close() {
    m_is_in_race ? m_ui.usePersonalOptions() : m_ui.useModSettings();
}

const Mod* ModPages::mod() const {
    for (const std::vector<Mod>* const mods : {&m_ui.allMods(), &m_host_mods}) {
        const auto found = std::ranges::find(*mods, m_mod, [](const Mod& known) { return known.info.id; });
        if (!m_mod.empty() && found != mods->end()) {
            return &*found;
        }
    }
    return nullptr;
}

bool ModPages::isOfHost(const Mod& mod) const {
    return std::ranges::any_of(m_host_mods, [&mod](const Mod& other) { return other.info.id == mod.info.id; });
}

std::vector<Mod> ModPages::usedMods() const {
    std::vector<Mod> used = m_host_mods;
    std::ranges::copy_if(m_ui.allMods(), std::back_inserter(used), [this](const Mod& mod) { return m_settings.mods.isOn(mod.info.id); });
    return used;
}

void ModPages::show(std::string mod, std::string selected) {
    m_mod = std::move(mod);
    m_selected = std::move(selected);
}

int ModPages::takeRowToSelect() {
    const std::string wanted = std::exchange(m_selected, {});
    if (wanted.empty()) {
        return -1;
    }
    const std::vector<MenuRow> all = rows();
    const auto found = std::ranges::find(all, wanted, &MenuRow::key);
    const auto first = std::ranges::find_if(all, canBeSelected);
    return static_cast<int>((found != all.end() ? found : first) - all.begin());
}

bool ModPages::goBack() {
    if (m_mod.empty()) {
        return false;
    }
    show("", m_mod);
    return true;
}

std::string ModPages::title() const { return isOnMod() ? mod()->name : ""; }

std::string ModPages::about() const {
    const Mod* const shown = mod();
    return shown == nullptr ? "" : langText("settings.mods.about", {{"id", shown->info.id}, {"version", std::to_string(shown->info.version)}, {"kind", kindText(*shown)}});
}

std::vector<MenuRow> ModPages::rows() {
    const Mod* const shown = mod();
    if (shown == nullptr) {
        m_mod.clear();
        return listRows();
    }
    return modRows(*shown);
}

MenuRow ModPages::door(const std::string& key, const std::string& label, const std::string& help, std::function<void()> open) {
    MenuRow row = {RowKind::ACTION, label, "", help, [open = std::move(open)](int) { open(); }};
    row.key = key;
    return row;
}

// --- The list ---

// The problems are texts that begin with the mod's ID, or with the name of its folder or file.
std::string ModPages::problemOf(const Mod& mod) const {
    for (const std::string& problem : m_ui.modProblems()) {
        for (const std::string& name : {mod.info.id, mod.place}) {
            if (!name.empty() && problem.starts_with(name) && problem.size() > name.size() && !isSafeName(problem.substr(name.size(), 1))) {
                return problem;
            }
        }
    }
    return "";
}

// "car_taxi, bike_dumoto_500 (big_bikes wins)", the first few. Empty if it replaces nothing.
std::string ModPages::replacedText(const Mod& mod) const {
    constexpr std::size_t MOST = 4;
    std::string text;
    std::size_t number = 0;
    for (const auto& [original, own] : mod.replaces) {
        if (number++ == MOST) {
            return text + ", ... (" + std::to_string(mod.replaces.size()) + ")";
        }
        // The last one that is on wins.
        std::string winner = mod.info.id;
        for (const Mod& other : m_ui.allMods()) {
            winner = m_settings.mods.isOn(other.info.id) && other.replaces.contains(original) ? other.info.id : winner;
        }
        const std::string name = original.substr(original.find('_') + 1);
        text += (text.empty() ? "" : ", ") + (winner == mod.info.id || !m_settings.mods.isOn(mod.info.id) ? name : langText("settings.mods.replaced_by", {{"thing", name}, {"mod", winner}}));
    }
    return text;
}

std::string ModPages::kindText(const Mod& mod) const { return langText(mod.info.kind == ModKind::VISUAL ? "settings.mods.visual" : mod.is_shared ? "settings.mods.gameplay" : "settings.mods.only_here"); }

std::vector<MenuRow> ModPages::listRows() {
    std::vector<MenuRow> rows = {heading(langText("settings.mods.heading"))};
    std::vector<std::string> told;
    for (const Mod& mod : m_ui.allMods()) {
        if (mod.info.id == "base") {
            continue;
        }
        const std::string problem = problemOf(mod);
        told.push_back(problem);
        const bool is_on = m_settings.mods.isOn(mod.info.id);
        const auto open = [this, id = mod.info.id] { show(id, "on"); };
        const std::string help = langText("settings.mods.about", {{"id", mod.info.id}, {"version", std::to_string(mod.info.version)}, {"kind", kindText(mod)}});
        MenuRow row = canSwitch(mod) ? switchRow(mod, mod.name) : door(mod.info.id, mod.name, "", open);
        row.key = mod.info.id;
        row.value = onOff(is_on);
        row.use = open;
        row.help = help + "\n" + langText(canSwitch(mod) ? "settings.mods.list.help" : "settings.mods.list.open");
        if (is_on && !problem.empty()) {
            row.note = canSwitch(mod) ? langText("settings.mods.broken") : "";
            row.help = help + "\n" + langText("settings.mods.problem", {{"problem", problem}});
        }
        rows.push_back(std::move(row));
    }
    if (rows.size() == 1) {
        rows.push_back({RowKind::UNUSABLE, langText("settings.mods.none"), "", langText("settings.mods.none.help"), {}});
    }
    for (const Mod& mod : m_host_mods) {
        rows.push_back(door(mod.info.id, mod.name, langText("settings.mods.of_host"), [this, id = mod.info.id] { show(id, "on"); }));
    }
    // Those that couldn't even be read, and files that were left out.
    bool has_heading = false;
    for (const std::string& problem : m_ui.modProblems()) {
        if (std::ranges::find(told, problem) != told.end()) {
            continue;
        }
        if (!std::exchange(has_heading, true)) {
            rows.push_back(heading(langText("settings.mods.problems")));
        }
        rows.push_back({RowKind::UNUSABLE, problem.substr(0, problem.find_first_of(": ")), langText("settings.mods.broken"), problem, {}});
    }
    return rows;
}

// --- One mod ---

void ModPages::move(const std::string& id, int direction) {
    std::vector<std::string> order = idsOf(m_ui.allMods());
    const auto from = std::ranges::find(order, id) - order.begin();
    const auto to = from + direction;
    if (to < 0 || to >= std::ssize(order) || order[static_cast<std::size_t>(to)] == "base") {
        m_message = langText(direction < 0 ? "settings.mods.is_first" : "settings.mods.is_last");
        return;
    }
    const std::string other = order[static_cast<std::size_t>(to)];
    const std::vector<std::string> before = order;
    std::swap(order[static_cast<std::size_t>(from)], order[static_cast<std::size_t>(to)]);
    m_settings.mods.order = order;
    m_ui.arrangeAllMods();
    const std::vector<std::string> after = idsOf(m_ui.allMods());
    m_settings.mods.order = after;
    const auto place = std::ranges::find(after, id) - after.begin();
    m_message = after == before ? langText("settings.mods.must_stay", {{"other", other}})
                                : langText("settings.mods.moved", {{"n", std::to_string(after[0] == "base" ? place : place + 1)}, {"all", std::to_string(std::ssize(after) - (after[0] == "base" ? 1 : 0))}});
}

void ModPages::pack(const Mod& mod) {
    const std::string file = "packed_mods/" + mod.info.id + PACKED_MOD_ENDING;
    m_message = writePackedMod(m_ui.folder() / file, mod) ? langText("settings.mods.packed", {{"file", file}}) : langText("settings.mods.not_packed");
}

MenuRow ModPages::switchRow(const Mod& mod, const std::string& label) {
    const bool is_on = m_settings.mods.isOn(mod.info.id);
    MenuRow row = {RowKind::CHOICE, label, onOff(is_on), langText("settings.mods.use.help"), [this, id = mod.info.id, is_on](int) { m_settings.mods.switchMod(id, !is_on); }};
    row.key = "on";
    row.choices = {onOff(false), onOff(true)};
    row.chosen = is_on ? 1 : 0;
    return row;
}

// "< 3 of 12 >"
MenuRow ModPages::orderRow(const Mod& mod) {
    std::vector<std::string> order = idsOf(m_ui.allMods());
    std::erase(order, "base");
    const auto place = std::ranges::find(order, mod.info.id) - order.begin() + 1;
    const std::string value = isOfHost(mod) ? "" : langText("settings.mods.order.place", {{"n", std::to_string(place)}, {"all", std::to_string(order.size())}});
    MenuRow row = {RowKind::CHOICE, langText("settings.mods.order"), value, langText("settings.mods.order.help"), [this, id = mod.info.id](int direction) { move(id, direction < 0 ? -1 : 1); }};
    row.key = "order";
    if (std::ranges::any_of(mod.needs, [](const std::string& need) { return need != "base"; })) {
        row.help += " " + langText("settings.mods.needs", {{"mods", listed(mod.needs)}});
    }
    return row;
}

std::vector<MenuRow> ModPages::modRows(const Mod& mod) {
    MenuRow on = switchRow(mod, langText("settings.mods.use"));
    const std::string problem = problemOf(mod);
    on.help += m_settings.mods.isOn(mod.info.id) && !problem.empty() ? " " + langText("settings.mods.problem", {{"problem", problem}}) : "";
    if (const std::string replaced = replacedText(mod); !replaced.empty()) {
        on.help += " " + langText("settings.mods.replaces", {{"things", replaced}});
    }
    std::vector<MenuRow> rows = {heading(langText("settings.mods.this_mod")), std::move(on), orderRow(mod)};
    for (MenuRow& row : rows) {
        if (row.kind != RowKind::HEADING && !canSwitch(mod)) {
            row.kind = RowKind::UNUSABLE;
            row.change = {};
            row.help = langText(isOfHost(mod) ? "settings.mods.of_host" : "settings.mods.not_in_race");
        }
    }
    if (!mod.is_packed && mod.is_shared && !isOfHost(mod)) {
        rows.push_back(door("pack", langText("settings.mods.pack"), langText("settings.mods.pack.help"), [this, &mod] { pack(mod); }));
    }
    addOptions(rows, mod);
    addButtons(rows, mod);
    return rows;
}

// --- Its options ---

MenuRow ModPages::optionRow(const Mod& mod, const ModOption& option) {
    const std::string name = mod.info.id + ":" + option.id;
    const auto chosen = m_settings.mods.options.find(name);
    const std::optional<OptionValue> own = chosen != m_settings.mods.options.end() ? optionFromText(option, chosen->second) : std::nullopt;
    const OptionValue value = own.value_or(option.usual);
    const auto set = [this, name](const OptionValue& wanted) { m_settings.mods.options[name] = optionToText(wanted); };

    MenuRow row = {RowKind::CHOICE, langText(option.label_key), optionToText(value), option.help_key.empty() ? "" : langText(option.help_key), {}};
    row.key = option.id;
    switch (option.kind) {
        case OptionKind::SWITCH: {
            const bool is_on = std::get<bool>(value);
            row.choices = {onOff(false), onOff(true)};
            row.chosen = is_on ? 1 : 0;
            row.value = onOff(is_on);
            row.change = [set, is_on](int) { set(!is_on); };
            break;
        }
        case OptionKind::CHOICE: {
            const int count = static_cast<int>(option.choices.size());
            for (int i = 0; i < count; i++) {
                const OptionChoice& choice = option.choices[static_cast<std::size_t>(i)];
                row.choices.push_back(langText(choice.label_key));
                row.chosen = OptionValue(choice.value) == value ? i : row.chosen;
            }
            row.value = row.choices[static_cast<std::size_t>(row.chosen)];
            row.change = [set, count, choices = option.choices, now = row.chosen](int direction) { set(choices[static_cast<std::size_t>(((now + direction) % count + count) % count)].value); };
            break;
        }
        case OptionKind::NUMBER:
            row.repeats = true;
            row.change = [set, option, now = std::get<double>(value)](int direction) {
                const double wanted = std::clamp(now + direction * option.step, option.min, option.max);
                set(fitOption(option, wanted).value_or(option.usual));
            };
            break;
        case OptionKind::TEXT:
            row.kind = RowKind::TEXT;
            row.change = [](int) {};  // the settings do the typing
            row.most_letters = MOST_LETTERS;
            row.set_text = [set, option](const std::string& text) {
                if (const std::optional<OptionValue> fitting = fitOption(option, text)) {
                    set(*fitting);
                }
            };
            break;
    }
    if (!isPersonal(mod, option)) {
        row.help += (row.help.empty() ? "" : " ") + langText(m_is_in_race ? "settings.mods.option.next_race" : "settings.mods.option.host");
    }
    return row;
}

void ModPages::addOptions(std::vector<MenuRow>& rows, const Mod& mod) {
    if (mod.options.empty()) {
        return;
    }
    rows.push_back(heading(langText("settings.mods.options")));
    for (const ModOption& option : mod.options) {
        rows.push_back(optionRow(mod, option));
    }
    rows.push_back(door("reset_options", langText("settings.mods.options.reset"), langText("settings.mods.options.reset.help"), [this, &mod] {
        for (const ModOption& option : mod.options) {
            m_settings.mods.options.erase(mod.info.id + ":" + option.id);
        }
        m_message = langText("settings.mods.options.reset.done");
    }));
}

// --- Its buttons ---

// Of the same player, a gamepad's button; of anybody at this PC, a key.
std::string ModPages::whoElseUses(const std::string& name, SDL_Scancode key, const PadInput& pad) const {
    std::string found;
    const std::vector<Mod> mods = usedMods();
    const auto add = [&](int player, const std::string& what) {
        found += (found.empty() ? "" : ", ") + (player == m_player ? what : what + " (" + langText("race.player", {{"n", std::to_string(player + 1)}}) + ")");
    };
    for (int player = 0; player < MAX_SCREEN_PLAYERS; player++) {
        const PlayerControls& controls = m_settings.controls.players[static_cast<std::size_t>(player)];
        for (int input = 0; input < N64_INPUT_COUNT; input++) {
            if (input >= N64_DPAD_UP && input <= N64_DPAD_RIGHT) {
                continue;  // nothing in a race reads them
            }
            const auto number = static_cast<std::size_t>(input);
            if ((key != SDL_SCANCODE_UNKNOWN && controls.keys[number] == key) || (player == m_player && pad.exists() && padsInUse(controls)[number] == pad)) {
                add(player, inputLabel(input));
            }
        }
        for (const Mod& other : mods) {
            for (const ModInput& input : other.inputs) {
                const ModButton button = buttonOf(m_settings.mods, player, other.info.id, input);
                const bool is_same = player == m_player && other.info.id + ":" + input.id == name;
                if (!is_same && ((key != SDL_SCANCODE_UNKNOWN && button.key == key) || (player == m_player && pad.exists() && button.pad == pad))) {
                    add(player, langText(input.label_key));
                }
            }
        }
    }
    return found;
}

void ModPages::addButtons(std::vector<MenuRow>& rows, const Mod& mod) {
    if (mod.inputs.empty()) {
        return;
    }
    rows.push_back(heading(langText("settings.mods.buttons")));
    const int count = std::clamp(m_choices.player_count, 1, MAX_SCREEN_PLAYERS);
    m_player = std::min(m_player, count - 1);
    if (count > 1) {
        MenuRow player = {RowKind::CHOICE, langText("settings.mods.player"), "", langText("settings.mods.player.help"), [this, count](int direction) { m_player = (m_player + direction + count) % count; }};
        for (int i = 0; i < count; i++) {
            player.choices.push_back(std::to_string(i + 1));
        }
        player.chosen = m_player;
        player.value = player.choices[static_cast<std::size_t>(m_player)];
        player.key = "player";
        rows.push_back(std::move(player));
    }
    for (const ModInput& input : mod.inputs) {
        const std::string name = mod.info.id + ":" + input.id;
        const ModButton button = buttonOf(m_settings.mods, m_player, mod.info.id, input);
        MenuRow row = {RowKind::CONTROL, langText(input.label_key), keyLabel(button.key), langText("settings.mods.buttons.press"), [](int) {}};
        row.right = padLabel(button.pad);
        row.key = name;
        if (const std::string others = whoElseUses(name, button.key, button.pad); !others.empty()) {
            row.help += " " + langText("settings.mods.buttons.twice", {{"others", others}});
        }
        rows.push_back(std::move(row));
    }
    rows.push_back(door("reset_buttons", langText("settings.mods.buttons.reset"), langText("settings.mods.buttons.reset.help"), [this, &mod] {
        for (const ModInput& input : mod.inputs) {
            m_settings.mods.buttons[static_cast<std::size_t>(m_player)].erase(mod.info.id + ":" + input.id);
        }
        m_message = langText("settings.mods.options.reset.done");
    }));
}

bool ModPages::takeKey(const MenuRow& row, SDL_Scancode key) {
    const Mod* const shown = mod();
    if (isReserved(key)) {
        m_message = langText("settings.mods.buttons.kept", {{"key", keyLabel(key)}});
        return false;
    }
    for (const ModInput& input : shown != nullptr ? shown->inputs : std::vector<ModInput>()) {
        if (shown->info.id + ":" + input.id == row.key) {
            ModButton button = buttonOf(m_settings.mods, m_player, shown->info.id, input);
            button.key = button.key == key ? SDL_SCANCODE_UNKNOWN : key;  // the same one again takes it off
            m_settings.mods.buttons[static_cast<std::size_t>(m_player)][row.key] = button;
            const std::string others = whoElseUses(row.key, button.key, {});
            m_message = others.empty() ? "" : langText("settings.mods.buttons.twice", {{"others", others}});
        }
    }
    return true;
}

bool ModPages::takePad(const MenuRow& row, PadInput pad) {
    const Mod* const shown = mod();
    if (pad.button == SETTINGS_BUTTON) {
        m_message = langText("settings.mods.buttons.kept", {{"key", padLabel(pad)}});
        return false;
    }
    for (const ModInput& input : shown != nullptr ? shown->inputs : std::vector<ModInput>()) {
        if (shown->info.id + ":" + input.id == row.key) {
            ModButton button = buttonOf(m_settings.mods, m_player, shown->info.id, input);
            button.pad = button.pad == pad ? PadInput{} : pad;
            m_settings.mods.buttons[static_cast<std::size_t>(m_player)][row.key] = button;
            const std::string others = whoElseUses(row.key, SDL_SCANCODE_UNKNOWN, button.pad);
            m_message = others.empty() ? "" : langText("settings.mods.buttons.twice", {{"others", others}});
        }
    }
    return true;
}
