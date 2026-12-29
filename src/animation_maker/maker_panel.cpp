// The Animation Maker's panel at the left, the timeline, and the keys that are shown over the figure. controls() is the one list
// of what there is: it is drawn, clicked, and gone through with the arrows or a gamepad.
#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <utility>

#include "animation_maker.hpp"
#include "assets/asset_names.hpp"
#include "assets/glb.hpp"
#include "core/lang.hpp"
#include "game/people/spawn.hpp"
#include "menu/menu_style.hpp"

namespace {

constexpr float WIDTH = 440, INSET = 20, INNER = WIDTH - 2 * INSET, GAP = 5;
constexpr float LIST_TOP = 112, ROW = 26;
constexpr std::size_t ROWS_SHOWN = 18;
constexpr TextStyle TITLE = {30, 5.0f, 0, CREAM};
constexpr TextStyle SMALL = {17, 2.8f, 0, CREAM, false};
constexpr const char* SPEED_NAMES[] = {"1x", "1/2x", "1/4x", "1/10x", "2x"};  // as SPEEDS
constexpr int SPEED_COUNT = static_cast<int>(std::size(SPEED_NAMES));

// In the order of RIDER_BONE_NAMES.
constexpr const char* BONE_KEYS[] = {"maker.bone.torso", "maker.bone.left_upper_arm", "maker.bone.left_forearm", "maker.bone.right_upper_arm", "maker.bone.right_forearm", "maker.bone.neck",
                                     "maker.bone.head", "maker.bone.left_thigh", "maker.bone.left_lower_leg", "maker.bone.right_thigh", "maker.bone.right_lower_leg"};
static_assert(std::size(BONE_KEYS) == RIDER_BONE_COUNT);
constexpr const char* FIGURE_KEYS[] = {"maker.figure.sport", "maker.figure.cruiser", "maker.figure.foot"};
static_assert(std::size(FIGURE_KEYS) == FIGURE_KIND_COUNT);
constexpr const char* END_KEYS[] = {"maker.end.stops", "maker.end.stays", "maker.end.repeats"};
static_assert(std::size(END_KEYS) == GESTURE_END_COUNT);
constexpr const char* USE_KEYS[] = {"maker.use.scripts", "maker.use.taunts", "maker.use.finishes"};
static_assert(std::size(USE_KEYS) == MOVEMENT_USE_COUNT);

SDL_FRect part(float y, float height, int number, int count) {
    const float width = (INNER - GAP * static_cast<float>(count - 1)) / static_cast<float>(count);
    return {INSET + static_cast<float>(number) * (width + GAP), y, width, height};
}

template <typename Number>
Number turnedOn(Number now, int direction, int count) {
    return static_cast<Number>((static_cast<int>(now) + (direction < 0 ? count - 1 : 1)) % count);
}

}  // namespace

// --- The list ---

// The game's own ones for this figure.
std::vector<TextId> AnimationMaker::animationsToStartFrom() const {
    std::vector<TextId> found;
    for (const AssetName& asset : assetNames()) {
        if (asset.kind == AssetKind::ANIM) {
            const TextId id = baseId(static_cast<AnimNumber>(asset.number));
            if (figureOf(id) == figure() && m_drawing.assets.animations.find(id) != nullptr) {
                found.push_back(id);
            }
        }
    }
    return found;
}

std::vector<std::string> AnimationMaker::listNames() const {
    std::vector<std::string> names;
    if (m_tab == Tab::BONES) {
        for (std::size_t i = 0; i < std::size(BONE_KEYS); i++) {
            const auto count = std::ranges::count_if(m_document.animation().keys, [i](const AnimationFile::Key& key) { return key.turns[i] || (i == 0 && key.move); });
            names.push_back(langText(BONE_KEYS[i]) + (count > 0 ? std::format("  ({})", count) : ""));
        }
    } else if (m_tab == Tab::OPEN) {
        std::ranges::transform(m_document.entries(), std::back_inserter(names), [this](const MovementDocument::Entry& entry) { return m_document.entryName(entry); });
    } else {
        names.push_back(langText("maker.from_nothing"));
        for (const TextId& id : animationsToStartFrom()) {  // "base:anim_rider_sport_taunt": taunt. For makers of mods, and in no language file
            std::string name = id.text();
            for (const std::string_view start : {"base:anim_rider_sport_", "base:anim_rider_cruiser_", "base:anim_pedestrian_"}) {
                name = name.starts_with(start) ? name.substr(start.size()) : name;
            }
            std::ranges::replace(name, '_', ' ');
            names.push_back(std::move(name));
        }
    }
    return names;
}

std::optional<std::size_t> AnimationMaker::listChoice() const {
    if (m_tab == Tab::BONES) {
        return m_bone;
    }
    if (m_tab == Tab::OPEN) {
        const auto found = std::ranges::find(m_document.entries(), m_document.mod() + ": " + m_document.name(), [this](const MovementDocument::Entry& entry) { return m_document.entryName(entry); });
        return found != m_document.entries().end() ? std::optional(static_cast<std::size_t>(found - m_document.entries().begin())) : std::nullopt;
    }
    const std::vector<TextId> all = animationsToStartFrom();
    const auto found = std::ranges::find(all, m_document.animation().from);
    return m_document.animation().from.empty() ? std::optional<std::size_t>(0) : found != all.end() ? std::optional(static_cast<std::size_t>(found - all.begin()) + 1) : std::nullopt;
}

void AnimationMaker::scroll(int rows) {
    const std::size_t count = listNames().size();
    const auto last = static_cast<int>(count > ROWS_SHOWN ? count - ROWS_SHOWN : 0);
    m_scroll = static_cast<std::size_t>(std::clamp(static_cast<int>(m_scroll) + rows, 0, last));
}

void AnimationMaker::pressRow(std::size_t number) {
    if (number >= listNames().size()) {
        return;
    }
    if (m_tab == Tab::BONES) {
        m_bone = number;
    } else if (m_tab == Tab::OPEN) {
        if (mayLose(LIST_ROW + static_cast<int>(number))) {
            m_message = m_document.open(number) ? "" : langText("maker.broken", {{"reason", m_document.problem()}});
            goTo(0);
        }
    } else {
        AnimationFile animation = m_document.animation();
        animation.from = number > 0 ? animationsToStartFrom()[number - 1] : TextId();
        animation.is_mirrored = animation.is_mirrored && number > 0;
        if (const Animation* const original = number > 0 ? m_drawing.assets.animations.find(animation.from) : nullptr) {
            constexpr float TIME_UNITS = 256;  // a second, see Animation::length
            setLength(animation, original->length / TIME_UNITS);
        }
        change(std::move(animation));
    }
}

// --- All controls ---

void AnimationMaker::addTimeline(std::vector<Control>& to) const {
    float x = m_camera.area().x + 16;
    const auto add = [&](int id, float width, std::string label, bool is_on = false, Control::Kind kind = Control::Kind::BUTTON) {
        to.push_back({id, {x, 940, width, 34}, std::move(label), kind, is_on});
        x += width + GAP;
    };
    add(PLAY, 96, langText(m_is_playing ? "maker.stop" : "maker.play"), m_is_playing);
    add(LAST_KEY, 40, "<");
    add(NEXT_KEY, 40, ">");
    add(ADD_KEY, 112, langText("maker.add_key"));
    add(COPY_KEY, 112, langText("maker.copy_key"));
    add(PASTE_KEY, 96, langText("maker.paste_key"));
    add(DELETE_KEY, 112, langText("maker.delete_key"));
    add(SPEED, 110, std::format("<  {}  >", SPEED_NAMES[m_speed]), false, Control::Kind::CHOICE);
}

std::vector<AnimationMaker::Control> AnimationMaker::controls() const {
    using Kind = Control::Kind;
    std::vector<Control> all;
    const auto choice = [](const std::string& text) { return "<  " + text + "  >"; };
    const AnimationFile& animation = m_document.animation();
    constexpr std::pair<ControlId, const char*> TABS[] = {{TAB_BONES, "maker.bones"}, {TAB_OPEN, "maker.open"}, {TAB_START_FROM, "maker.start_from"}};
    static_assert(std::size(TABS) == TAB_COUNT);
    for (int i = 0; i < TAB_COUNT; i++) {
        all.push_back({TABS[i].first, part(66, 36, i, TAB_COUNT), langText(TABS[i].second), Kind::BUTTON, static_cast<int>(m_tab) == i});
    }
    const std::vector<std::string> names = listNames();
    const std::optional<std::size_t> chosen = listChoice();
    for (std::size_t i = m_scroll; i < std::min(names.size(), m_scroll + ROWS_SHOWN); i++) {
        all.push_back({LIST_ROW + static_cast<int>(i), {INSET, LIST_TOP + static_cast<float>(i - m_scroll) * ROW, INNER - 10, ROW}, names[i], Kind::ROW, chosen == i});
    }
    if (m_tab == Tab::BONES) {
        const Vec3f turn = m_made ? turnNow(m_bone) : Vec3f{}, move = m_made ? moveNow() : Vec3f{};
        const auto add = [&](int id, int number, float y, const std::string& label) { all.push_back({id, part(y, 34, number, 3), choice(label), Kind::CHOICE}); };
        add(TURN_X, 0, 430, std::format("X {:.1f}", turn.x));
        add(TURN_Y, 1, 430, std::format("Y {:.1f}", turn.y));
        add(TURN_Z, 2, 430, std::format("Z {:.1f}", turn.z));
        add(MOVE_X, 0, 494, std::format("X {:.3f}", move.x));
        add(MOVE_Y, 1, 494, std::format("Y {:.3f}", move.y));
        add(MOVE_Z, 2, 494, std::format("Z {:.3f}", move.z));
        constexpr const char* AXIS_KEYS[] = {"maker.axis.free", "maker.axis.x", "maker.axis.y", "maker.axis.z"};
        const auto edit = [&](int id, int number, std::string label, bool is_on = false) { all.push_back({id, part(538 + static_cast<float>(number / 4) * 37, 32, number % 4, 4), std::move(label), Kind::BUTTON, is_on}); };
        const Axis axis = m_operation ? m_operation->axis : m_axis;
        edit(TURN, 0, langText("maker.turn"), m_operation && !m_operation->moves);
        edit(MOVE, 1, langText("maker.move"), m_operation && m_operation->moves);
        edit(AXIS, 2, langText(AXIS_KEYS[static_cast<int>(axis)]), axis != Axis::FREE);
        edit(MIRROR, 3, langText("maker.mirror"));
        edit(RESET, 4, langText("maker.reset"));
        edit(FREE_BONE, 5, langText("maker.free_bone"));
        edit(UNDO, 6, langText("maker.undo"));
        edit(REDO, 7, langText("maker.redo"));
    }
    float y = 622;
    const auto addTwo = [&](Control first, Control second) {
        first.rect = part(y, 36, 0, 2);
        second.rect = part(y, 36, 1, 2);
        all.push_back(std::move(first));
        all.push_back(std::move(second));
        y += 36 + GAP;
    };
    const auto addOne = [&](int id, std::string label, Kind kind) {
        all.push_back({id, {INSET, y, INNER, 36}, std::move(label), kind, kind == Kind::TEXT && m_typed_name});
        y += 36 + GAP;
    };
    addTwo({FIGURE, {}, choice(langText(FIGURE_KEYS[static_cast<int>(animation.figure)])), Kind::CHOICE},
           {BODY, {}, choice(langText("maker.body", {{"number", std::to_string(m_body_number[static_cast<std::size_t>(figure())] + 1)}})), Kind::CHOICE});
    if (const BikeKind* const ridden = bike()) {
        addTwo({BIKE, {}, choice(ridden->name), Kind::CHOICE}, {RIDE, {}, langText("maker.ride"), Kind::BUTTON, m_rides});
    } else {
        addOne(RIDE, langText("maker.walk"), Kind::BUTTON);
        all.back().is_on = m_rides;
    }
    addTwo({SECONDS, {}, choice(langText("maker.seconds", {{"seconds", std::format("{:.2f}", animation.seconds)}})), Kind::CHOICE}, {END, {}, choice(langText(END_KEYS[static_cast<int>(animation.end)])), Kind::CHOICE});
    if (isRider()) {
        addOne(USE, choice(langText(USE_KEYS[static_cast<int>(m_document.use())])), Kind::CHOICE);
    }
    addOne(NAME, m_typed_name ? *m_typed_name : langText("maker.name", {{"name", m_document.name()}}), Kind::TEXT);
    addOne(MOD, choice(langText("maker.mod", {{"mod", m_document.mod()}})), Kind::CHOICE);
    addTwo({NEW, {}, langText("maker.new")}, {COPY_LINES, {}, langText("maker.copy_lines")});
    addTwo({SAVE, {}, langText(m_document.isSaved() ? "maker.save" : "maker.save_changes")}, {BACK, {}, langText("maker.back")});
    addTimeline(all);
    return all;
}

// --- Using them ---

void AnimationMaker::press(int id, int direction) {
    if (m_asked != id) {
        m_asked.reset();
    }
    if (id != NAME) {
        rename(false);
    }
    if (id != AXIS) {
        finish(true);
    }
    dropKey();
    AnimationFile animation = m_document.animation();
    const auto open = [this](Tab tab) {
        m_tab = tab;
        m_scroll = 0;
    };
    const auto showNoKey = [this] { m_message = langText("maker.no_key"); };
    const std::optional<std::size_t> key = keyAt(animation, m_time);
    if (id >= LIST_ROW) {
        pressRow(static_cast<std::size_t>(id - LIST_ROW));
        return;
    }
    switch (id) {
        case TAB_BONES: open(Tab::BONES); break;
        case TAB_OPEN: open(Tab::OPEN); break;
        case TAB_START_FROM: open(Tab::START_FROM); break;
        case TURN_X: step(false, &Vec3f::x, direction); break;
        case TURN_Y: step(false, &Vec3f::y, direction); break;
        case TURN_Z: step(false, &Vec3f::z, direction); break;
        case MOVE_X: step(true, &Vec3f::x, direction); break;
        case MOVE_Y: step(true, &Vec3f::y, direction); break;
        case MOVE_Z: step(true, &Vec3f::z, direction); break;
        case TURN: begin(false, m_axis); break;
        case MOVE: begin(true, m_axis); break;
        case AXIS: {
            Axis& axis = m_operation ? m_operation->axis : m_axis;
            axis = turnedOn(axis, direction, 4);
            break;
        }
        case RESET: resetBone(); break;
        case FREE_BONE:
            freeBone(animation, m_bone);
            change(std::move(animation));
            break;
        case MIRROR:
            mirror(animation);
            m_bone = static_cast<std::size_t>(OTHER_SIDE[m_bone]);
            change(std::move(animation));
            break;
        case UNDO:
        case REDO:
            m_message = (id == UNDO ? m_document.undo() : m_document.redo()) ? "" : langText(id == UNDO ? "maker.nothing_to_undo" : "maker.nothing_to_redo");
            m_time = std::min(m_time, m_document.animation().seconds);
            break;
        case FIGURE:
            animation.figure = turnedOn(animation.figure, direction, FIGURE_KIND_COUNT);
            m_pose = {};
            change(std::move(animation));
            break;
        case BODY: {
            int& number = m_body_number[static_cast<std::size_t>(figure())];
            number = turnedOn(number, direction, isRider() ? 2 * SKINS_PER_RANGE : static_cast<int>(m_drawing.uploaded.skins.size()) - FIRST_PERSON_SKIN);
            break;
        }
        case BIKE: chooseBike(direction); break;
        case RIDE: m_rides = !m_rides; break;
        case SECONDS: {
            const bool is_fine = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
            const float step = is_fine ? FRAME_SECONDS : 0.1f;
            setLength(animation, (std::round(animation.seconds / step) + static_cast<float>(direction)) * step);
            change(std::move(animation));
            break;
        }
        case END:
            animation.end = turnedOn(animation.end, direction, GESTURE_END_COUNT);
            change(std::move(animation));
            break;
        case USE: m_document.setUse(turnedOn(m_document.use(), direction, MOVEMENT_USE_COUNT)); break;
        case NAME: rename(true); break;
        case MOD: m_document.nextMod(direction); break;
        case NEW:
            if (mayLose(NEW)) {
                m_document.begin({.figure = animation.figure});
                m_message.clear();
                goTo(0);
            }
            break;
        case COPY_LINES: copyLines(); break;
        case SAVE: save(); break;
        case BACK: leave(true); break;
        case PLAY: play(!m_is_playing); break;
        case LAST_KEY: goTo(keyBeside(animation, m_time, -1).value_or(0)); break;
        case NEXT_KEY: goTo(keyBeside(animation, m_time, 1).value_or(animation.seconds)); break;
        case ADD_KEY: {
            play(false);
            made();
            const bool has_worked = addKey(animation, m_drawing.assets, m_time, m_bone, turnNow(m_bone));
            change(std::move(animation), has_worked);
            break;
        }
        case COPY_KEY: key ? static_cast<void>(m_copied_key = animation.keys[*key]) : showNoKey(); break;
        case PASTE_KEY:
            if (m_copied_key) {
                play(false);
                const bool has_worked = putKey(animation, *m_copied_key, m_time);
                change(std::move(animation), has_worked);
            } else {
                m_message = langText("maker.nothing_copied");
            }
            break;
        case DELETE_KEY:
            if (key) {
                deleteKey(animation, *key);
                change(std::move(animation));
            } else {
                showNoKey();
            }
            break;
        case SPEED: m_speed = turnedOn(m_speed, direction, SPEED_COUNT); break;
        default: break;
    }
}

void AnimationMaker::activateFocus() {
    const std::vector<Control> all = controls();
    if (std::ranges::find(all, m_focus, &Control::id) != all.end()) {
        press(m_focus, 1);
    }
}

// To the nearest one that way. In a row of a choice, left and right change that.
void AnimationMaker::moveFocus(int across, int down) {
    const std::vector<Control> all = controls();
    const auto now = std::ranges::find(all, m_focus, &Control::id);
    if (now == all.end()) {
        m_focus = all.front().id;
        return;
    }
    if (now->kind == Control::Kind::ROW && down != 0) {
        const auto number = static_cast<std::size_t>(m_focus - LIST_ROW);
        const std::size_t first = m_scroll, last = m_scroll + ROWS_SHOWN - 1;
        if ((down < 0 && number == first && first > 0) || (down > 0 && number == last && last + 1 < listNames().size())) {
            scroll(down);
            m_focus += down;
            return;
        }
    }
    m_focus = controlBeside(all, *now, across, down).id;
}

// --- The timeline ---

SDL_FRect AnimationMaker::track() const {
    constexpr float BESIDE = 34;
    const SDL_FRect& area = m_camera.area();
    return {area.x + BESIDE, 1006, area.w - 2 * BESIDE, 48};
}

float AnimationMaker::secondsAt(SDL_FPoint mouse) const { return (mouse.x - track().x) / track().w * m_document.animation().seconds; }

SDL_FPoint AnimationMaker::placeOnTimeline(float seconds) const {
    const SDL_FRect rect = track();
    return {rect.x + seconds / m_document.animation().seconds * rect.w, rect.y + rect.h / 2};
}

std::optional<std::size_t> AnimationMaker::keyUnder(SDL_FPoint mouse) const {
    constexpr float NEAR = 13;
    std::optional<std::size_t> found;
    float nearest = NEAR;
    const std::vector<AnimationFile::Key>& keys = m_document.animation().keys;
    for (std::size_t i = 0; i < keys.size(); i++) {
        const SDL_FPoint at = placeOnTimeline(keys[i].at);
        if (std::abs(at.y - mouse.y) < NEAR && std::abs(at.x - mouse.x) < nearest) {
            nearest = std::abs(at.x - mouse.x);
            found = i;
        }
    }
    return found;
}

void AnimationMaker::drawTimeline(OverlayPainter& painter) const {
    const SDL_FRect& area = m_camera.area();
    const AnimationFile& animation = m_document.animation();
    painter.box({area.x, area.h, area.w, SCREEN_HEIGHT - area.h}, PLATE_DARK);
    const SDL_FRect rect = track();
    painter.box(rect, PLATE_LIGHT);
    // As many marks as there is room for.
    constexpr float STEPS[] = {0.1f, 0.2f, 0.5f, 1, 2, 5, 10}, LEAST_ROOM = 52;
    float each = STEPS[std::size(STEPS) - 1];
    for (const float step : STEPS) {
        if (step / animation.seconds * rect.w >= LEAST_ROOM) {
            each = step;
            break;
        }
    }
    constexpr TextStyle NUMBERS = {13, 2.2f, 0, DIM, false};
    for (int i = 0; static_cast<float>(i) * each <= animation.seconds + 0.001f; i++) {
        const float x = placeOnTimeline(static_cast<float>(i) * each).x;
        painter.box({x - 1, rect.y, 2, 10}, DIM);
        const std::string number = std::format("{:g}", std::round(static_cast<float>(i) * each * 10) / 10);
        painter.text(number, x - textWidth(number, NUMBERS) / 2, 984, NUMBERS);
    }
    LineDrawer marks;
    constexpr DrawColor OTHERS = {CREAM.r, CREAM.g, CREAM.b, 1}, OF_BONE = {ORANGE.r, ORANGE.g, ORANGE.b, 1};
    const SDL_FPoint now = placeOnTimeline(m_time);
    marks.line({now.x, rect.y - 4}, {now.x, rect.y + rect.h + 4}, 3, {RED.r, RED.g, RED.b, 1});
    for (const AnimationFile::Key& key : animation.keys) {
        const bool is_of_bone = key.turns[m_bone] || (m_bone == 0 && key.move);
        const bool is_now = std::abs(key.at - m_time) < FRAME_SECONDS / 2;
        marks.diamond(placeOnTimeline(key.at), is_now ? 14.0f : 11.0f, {OUTLINE.r, OUTLINE.g, OUTLINE.b, 1});
        marks.diamond(placeOnTimeline(key.at), is_now ? 11.0f : 8.0f, is_of_bone ? OF_BONE : OTHERS);
    }
    marks.paint(painter);
    const std::string time = langText("maker.time", {{"now", std::format("{:.2f}", m_time)}, {"seconds", std::format("{:.2f}", animation.seconds)}});
    painter.textRight(time, area.x + area.w - 12, 948, SMALL);
}

// --- Drawing the rest ---

void AnimationMaker::drawPanel(OverlayPainter& painter) const {
    painter.box({0, 0, WIDTH, SCREEN_HEIGHT}, PLATE_DARK);
    painter.text(langText("maker.title"), INSET, 22, TITLE);
    const std::size_t count = listNames().size(), rows = m_tab == Tab::BONES ? count : ROWS_SHOWN;
    const float list_height = static_cast<float>(rows) * ROW;
    painter.box({INSET, LIST_TOP, INNER, list_height}, PLATE_LIGHT);
    if (count > rows) {
        const float each = list_height / static_cast<float>(count);
        painter.box({INSET + INNER - 7, LIST_TOP + static_cast<float>(m_scroll) * each, 5, static_cast<float>(rows) * each}, DIM);
    }
    TextStyle quiet = SMALL;
    quiet.color = DIM;
    if (m_tab == Tab::BONES) {
        painter.text(langText("maker.turned"), INSET, 408, quiet);
        painter.text(langText("maker.moved"), INSET, 472, quiet);
    } else if (count == 0) {
        painter.lines(langText("maker.none_saved"), INSET + 10, LIST_TOP + 10, INNER - 20, 22, quiet);
    }
    for (const Control& control : controls()) {
        drawControl(painter, control, control.id == m_focus, "");
    }
    TextStyle message = SMALL;
    message.color = ORANGE;
    float y = 958;
    for (const std::string& line : linesOf(m_message, message, INNER)) {  // a long name may not fit
        painter.textInside(line, {INSET, y, INNER, 22}, message, false);
        y += 22;
    }
}

void AnimationMaker::drawHelp(OverlayPainter& painter) const {
    const SDL_FRect& area = m_camera.area();
    const auto key = [](std::string name, const char* what) { return Hint{{std::move(name)}, langText(what)}; };
    std::vector<Hint> all;
    if (m_uses_gamepad && m_typed_name) {
        all = {key("D-PAD", "maker.key.letters"), key("A", "maker.key.confirm"), key("B", "maker.key.cancel")};
    } else if (m_typed_name) {
        all = {key("ENTER", "maker.key.confirm"), key("ESC", "maker.key.cancel")};
    } else if (m_uses_gamepad && m_operation) {
        all = {key("LEFT STICK", m_operation->moves ? "maker.key.move" : "maker.key.turn"), key("Y", "maker.key.axis"), key("A", "maker.key.confirm"), key("B", "maker.key.cancel")};
    } else if (m_uses_gamepad) {
        all = {key("D-PAD", "maker.key.panel"), key("A", "maker.key.press"), key("X", "maker.key.turn"), key("Y", "maker.key.add_key"), key("LEFT STICK", "maker.key.time"), key("L3", "maker.key.play"),
               key("RIGHT STICK", "maker.key.orbit"), key("LT / RT", "maker.key.zoom"), key("LB / RB", "maker.key.pages"), key("BACK", "maker.key.undo"), key("START", "maker.key.save"), key("B", "maker.key.leave")};
    } else if (m_operation) {
        all = {key("X Y Z", "maker.key.axis"), key("0 - 9", "maker.key.number"), key("CTRL", "maker.key.snap"), key("LEFT CLICK", "maker.key.confirm"), key("RIGHT CLICK", "maker.key.cancel")};
    } else {
        all = {key("LEFT CLICK", "maker.key.select"), key("R", "maker.key.turn"), key("G", "maker.key.move"), key("ALT + R", "maker.key.reset"), key("SPACE", "maker.key.play"), key("K", "maker.key.add_key"),
               key("X", "maker.key.delete_key"), key(", .", "maker.key.frames"), key("M", "maker.key.mirror"), key("F", "maker.key.ride"), key("MIDDLE", "maker.key.orbit"), key("SHIFT + MIDDLE", "maker.key.pan"), key("WHEEL", "maker.key.zoom"),
               key("CTRL + Z", "maker.key.undo")};
    }
    drawKeyHints(painter, all, area);
    if (m_operation) {
        const float amount = m_operation->moves ? m_operation->amount : std::round(m_operation->amount * 180 / 3.14159265f);
        painter.text(m_operation->typed.empty() ? m_operation->moves ? std::format("{:.3f}", amount) : std::format("{:g}", amount) : m_operation->typed, area.x + 24, 24, TITLE);
    }
}
