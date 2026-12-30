#include "animation_maker.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "assets/glb.hpp"
#include "core/lang.hpp"
#include "debug/watchdog.hpp"
#include "game/core/angles.hpp"
#include "game/people/spawn.hpp"
#include "game/race/race_content.hpp"
#include "menu/menu_style.hpp"
#include "race_view/daylight.hpp"
#include "race_view/figures.hpp"

namespace {

constexpr float PANEL_WIDTH = 440, TIMELINE_HEIGHT = 150;
constexpr float RADIANS = PI / 180;
constexpr float RING = 95, ARROW_FROM = 105, ARROW_TO = 145;  // layout units from the joint
constexpr float FACES_US = 0.3f;  // a ring that is turned away further is nearly a line
constexpr std::size_t LONGEST_NAME = 40;
constexpr float SPEEDS[] = {1, 0.5f, 0.25f, 0.1f, 2};
constexpr DrawColor RED_AXIS = {1, 0.3f, 0.25f, 1}, GREEN_AXIS = {0.4f, 0.95f, 0.3f, 1}, BLUE_AXIS = {0.35f, 0.6f, 1, 1};
constexpr DrawColor CHOSEN_BONE = {1, 0.62f, 0.1f, 0.35f}, POINTED_BONE = {1, 0.95f, 0.75f, 0.25f};

constexpr AnimationMaker::Axis AXES[] = {AnimationMaker::Axis::X, AnimationMaker::Axis::Y, AnimationMaker::Axis::Z};

Vec3f unitOf(AnimationMaker::Axis axis) { return axis == AnimationMaker::Axis::X ? Vec3f{1, 0, 0} : axis == AnimationMaker::Axis::Y ? Vec3f{0, 1, 0} : Vec3f{0, 0, 1}; }
DrawColor colorOf(AnimationMaker::Axis axis) { return axis == AnimationMaker::Axis::X ? RED_AXIS : axis == AnimationMaker::Axis::Y ? GREEN_AXIS : BLUE_AXIS; }
Quat back(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }
Vec3f normalized(Vec3f vector) {
    RR_vec3Normalize(vector);
    return vector;
}
float apart(SDL_FPoint a, SDL_FPoint b) { return std::hypot(a.x - b.x, a.y - b.y); }

// Two directions beside the axis, for going around it.
std::pair<Vec3f, Vec3f> besides(const Vec3f& axis) {
    const Vec3f first = normalized(RR_vec3Cross(axis, std::abs(axis.z) < 0.9f ? Vec3f{0, 0, 1} : Vec3f{1, 0, 0}));
    return {first, RR_vec3Cross(axis, first)};
}
Vec3f onCircle(const Vec3f& middle, const std::pair<Vec3f, Vec3f>& sides, float radius, float radians) {
    return RR_vec3Add(middle, RR_vec3Scale(RR_vec3Add(RR_vec3Scale(sides.first, std::cos(radians)), RR_vec3Scale(sides.second, std::sin(radians))), radius));
}

}  // namespace

AnimationMaker::AnimationMaker(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, SDL_Window* window)
    : m_drawing(drawing),
      m_settings(settings),
      m_letters(*drawing.renderer),
      m_pictures(drawing, settings),
      m_window(*drawing.renderer, m_letters, m_pictures, {.title = "Open Road 64", .place = std::nullopt, .vsync = settings.vsync}, window),
      m_floor(*drawing.renderer),
      m_document(mods),
      m_gesture(1),
      m_animations(drawing.assets.animations, m_gesture) {
    for (const auto& [id, kind] : raceContent(drawing.assets).bikes) {
        const TextId model = bikeModel(id);
        const Model* const found = drawing.assets.models.find(model);
        if (found != nullptr && !found->levels.empty()) {
            m_bikes.push_back({model, langText(kind.name_key), kind.tuning.bike, kind.tuning.is_cruiser});
        }
    }
    for (std::size_t i = 0; i < m_bike.size(); i++) {
        m_bike[i] = static_cast<std::size_t>(std::ranges::find(m_bikes, i == 1, &BikeKind::is_cruiser) - m_bikes.begin());
        m_is_done |= m_bike[i] == m_bikes.size();  // a ROM without bikes
    }
    RenderSettings shown = renderSettings(settings);
    shown.has_sunlight = true;
    shown.aspect_ratio = FILLS_WINDOW;
    drawing.renderer->setSettings(shown);
    SDL_ShowCursor();
    m_camera.useCloseUp();
    m_camera.lookFrom({0.7f, 0, 0.9f}, 3.4f, PI * 0.8f, -0.2f);
}

AnimationMaker::~AnimationMaker() {
    rename(false);
    m_drawing.renderer->setSettings(renderSettings(m_settings));
}

// --- Who is shown ---

const AnimationMaker::BikeKind* AnimationMaker::bike() const { return isRider() ? &m_bikes[m_bike[static_cast<std::size_t>(figure())]] : nullptr; }

void AnimationMaker::chooseBike(int direction) {
    if (!isRider()) {
        return;
    }
    std::size_t& number = m_bike[static_cast<std::size_t>(figure())];
    const bool is_cruiser = m_bikes[number].is_cruiser;
    do {
        number = (number + (direction < 0 ? m_bikes.size() - 1 : 1)) % m_bikes.size();
    } while (m_bikes[number].is_cruiser != is_cruiser);
}

// The original's own riders for such a bike, or its people.
RiderFigure AnimationMaker::riderFigure() const {
    const int number = m_body_number[static_cast<std::size_t>(figure())];
    return isRider() ? originalFigure(number + (figure() == FigureKind::CRUISER ? 2 * SKINS_PER_RANGE : 0)) : RiderFigure{false, FIRST_PERSON_SKIN + number};
}

TextId AnimationMaker::modelId() const { return isRider() ? riderModel(figure() == FigureKind::CRUISER ? SeatKind::CRUISER : SeatKind::SPORT, riderFigure()) : baseId(MODEL_PEDESTRIAN); }
const Model& AnimationMaker::model() const { return *m_drawing.assets.models.find(modelId()); }

// --- The movement ---

const MadeAnimation& AnimationMaker::made() {
    if (!m_made || m_made_of != m_document.revision()) {
        m_made.emplace(m_document.animation(), m_drawing.assets);
        m_made_of = m_document.revision();
    }
    return *m_made;
}

void AnimationMaker::goTo(float seconds) {
    m_is_playing = false;
    m_time = std::clamp(toFrame(seconds), 0.0f, m_document.animation().seconds);
}

void AnimationMaker::play(bool on) {
    if (on && !m_is_playing) {
        finish(true);
        m_play_time = m_time < m_document.animation().seconds - FRAME_SECONDS / 2 ? m_time : 0;
        m_is_playing = true;
    } else if (!on && m_is_playing) {
        goTo(m_time);
    }
}

// How he sits at that time. While he rides it is what a race would show, with its soft beginning and end.
void AnimationMaker::pose(float seconds) {
    const MadeAnimation& movement = made();
    RiderLook look;
    look.seat = figure() == FigureKind::CRUISER ? SeatKind::CRUISER : SeatKind::SPORT;
    constexpr float SPEED = 25, SWAY = 0.35f, SWAYS = 0.8f;  // metres and radians a second
    look.speed = SPEED;
    look.wanted_lean = m_rides && isRider() ? SWAY * std::sin(static_cast<float>(m_seconds) * SWAYS) : 0;
    const bool is_as_in_race = isRider() && m_rides && m_is_playing;
    if (is_as_in_race) {
        if (m_baked_of != m_document.revision()) {
            m_gesture.front().fill(movement.bake());
            m_baked_of = m_document.revision();
        }
        const AnimationFile& animation = m_document.animation();
        constexpr float PAUSE = 1;  // before it begins again
        look.gesture = 0;
        look.gesture_time = animation.end == GestureEnd::REPEATS ? m_play_time : std::fmod(m_play_time, animation.seconds + PAUSE);
        look.gesture_end = animation.end;
    }
    poseRider(m_animations, look, seconds, {}, m_pose);
    m_lean = RR_quatFromAxisAngle({1, 0, 0}, look.wanted_lean);
    if (!is_as_in_race) {
        const std::array<BonePose, RIDER_BONE_COUNT> own = movement.poseAt(m_time);
        for (std::size_t i = 0; i < own.size(); i++) {
            if (!isRider() || movement.moves()[i]) {
                m_pose.bones[i] = own[i];
            }
        }
    }
    const WheelLook wheel = {SPEED / 0.3f, 0};
    turnWheels({SPEED, false, wheel, wheel}, m_rides ? seconds : 0, {}, m_wheels);
}

void AnimationMaker::show() {
    m_seat = {0, 0, -model().lowest.z};
    if (const BikeKind* const ridden = bike()) {
        // The bike's place is on the ground under its rear wheel. See RR_bikeUpdateAxes and RR_riderUpdate.
        constexpr float GROUND_GAP = 0.1f;  // BikeWheel.hit_radius
        const BikeParams& params = ridden->params;
        m_seat = RR_quatRotate(m_lean, {params.wheelbase / 2 + params.rider_x, 0, params.cg_height + GROUND_GAP + params.rider_height / 2});
    }
    m_body = PosedBody(model(), m_pose.bones, m_seat, m_lean);
}

void AnimationMaker::moveOn(float seconds) {
    constexpr float STICK_VIEW = 420, STICK_ZOOM = 8, STICK_TIME = 0.6f;  // layout units, steps and seconds a second
    m_seconds += seconds;
    const AnimationFile& animation = m_document.animation();
    if (m_is_playing) {
        m_play_time += seconds * SPEEDS[m_speed];
        constexpr float PAUSE = 1;
        const bool has_pause = m_rides && isRider() && animation.end != GestureEnd::REPEATS;
        m_time = std::min(std::fmod(m_play_time, animation.seconds + (has_pause ? PAUSE : 0)), animation.seconds);
    }
    m_passed += m_rides ? seconds * (isRider() ? 25.0f : 1.4f) : 0;
    if (m_right_stick.x != 0 || m_right_stick.y != 0) {
        m_camera.orbit(m_right_stick.x * STICK_VIEW * seconds, m_right_stick.y * STICK_VIEW * seconds);
    }
    if (m_right_trigger != m_left_trigger) {
        m_camera.zoom((m_right_trigger - m_left_trigger) * STICK_ZOOM * seconds);
    }
    if (m_operation) {
        turnBy(m_left_stick.x * seconds, -m_left_stick.y * seconds);
    } else if (m_left_stick.x != 0) {
        m_is_playing = false;
        m_time = std::clamp(m_time + m_left_stick.x * STICK_TIME * seconds, 0.0f, animation.seconds);
    } else if (!m_is_playing && !m_scrubs) {
        m_time = std::min(toFrame(m_time), animation.seconds);
    }
    pose(seconds);
    show();
}

// --- Turning and moving ---

Vec3f AnimationMaker::jointOf(std::size_t bone) const { return m_body.placeOf(bone, joints()[bone]); }

Vec3f AnimationMaker::turnNow(std::size_t bone) const {
    // As it was set: 95 degrees around y are also 180, 85 and 180, from where one couldn't go on.
    const std::vector<AnimationFile::Key>& keys = m_document.animation().keys;
    const std::optional<std::size_t> key = m_is_playing ? std::nullopt : keyAt(m_document.animation(), m_time);
    if (key && keys[*key].turns[bone]) {
        return *keys[*key].turns[bone];
    }
    // One without a key goes on from how he sits, so that nothing jumps.
    return m_made->moves()[bone] ? m_made->turnAt(bone, m_time) : turnOfQuat(m_pose.bones[bone].rotation);
}

Vec3f AnimationMaker::moveNow() const { return m_made->moveAt(m_time); }

// What the keys' degrees are around: the turn itself comes after it.
Quat AnimationMaker::axesOf(std::size_t bone, bool moves) const { return moves ? m_lean : RR_quatMul(m_body.rotationOf(bone), back(quatOfTurn(turnNow(bone)))); }

Vec3f AnimationMaker::axisInWorld(const Operation& operation) const {
    return operation.axis == Axis::FREE ? normalized(RR_vec3Sub(m_camera.eye(), operation.joint)) : RR_quatRotate(operation.frame, unitOf(operation.axis));
}

void AnimationMaker::begin(bool moves, Axis axis) {
    finish(true);
    play(false);
    m_time = std::min(toFrame(m_time), m_document.animation().seconds);
    made();
    if (moves) {
        m_bone = 0;  // only all of him can be moved
    }
    Operation operation;
    operation.moves = moves;
    operation.axis = axis;
    operation.before = m_document.animation();
    operation.first = moves ? moveNow() : turnNow(m_bone);
    operation.joint = jointOf(m_bone);
    operation.frame = axesOf(m_bone, moves);
    m_operation = std::move(operation);
    m_message.clear();
}

void AnimationMaker::follow(SDL_FPoint mouse) {
    Operation& now = *m_operation;
    const std::optional<SDL_FPoint> middle = m_camera.onScreen(now.joint);
    const SDL_FPoint last = now.last.value_or(mouse);
    now.last = mouse;
    if (!middle) {
        return;
    }
    const Vec3f axis = axisInWorld(now);
    const SDL_FPoint way = {mouse.x - last.x, mouse.y - last.y};
    // How far the mouse goes along what is `direction` in the world, in metres.
    const auto along = [&](const Vec3f& direction) {
        constexpr float A_BIT = 0.05f;
        const std::optional<SDL_FPoint> there = m_camera.onScreen(RR_vec3Add(now.joint, RR_vec3Scale(direction, A_BIT)));
        const float length = there ? apart(*there, *middle) : 0;
        constexpr float LEAST = 2;  // it points at us or away
        return length < LEAST ? 0 : (way.x * (there->x - middle->x) + way.y * (there->y - middle->y)) / (length * length) * A_BIT;
    };
    if (now.moves && now.axis == Axis::FREE) {
        const Vec3f right = {std::sin(m_camera.heading()), -std::cos(m_camera.heading()), 0};
        const Vec3f up = RR_vec3Cross(right, m_camera.ahead());
        now.way = RR_vec3Add(now.way, RR_vec3Add(RR_vec3Scale(right, metresOf(way.x, now.joint)), RR_vec3Scale(up, metresOf(-way.y, now.joint))));
    } else if (now.moves) {
        now.amount += along(axis);
    } else {
        const Vec3f to_eye = normalized(RR_vec3Sub(m_camera.eye(), now.joint));
        const float facing = RR_vec3Dot(axis, to_eye);
        if (std::abs(facing) >= FACES_US) {
            const float turned = std::atan2(mouse.y - middle->y, mouse.x - middle->x) - std::atan2(last.y - middle->y, last.x - middle->x);
            now.amount -= std::remainder(turned, 2 * PI) * (facing > 0 ? 1.0f : -1.0f);
        } else {  // nearly a line: along its front
            const Vec3f front = normalized(RR_vec3Reject(to_eye, axis));
            now.amount += along(RR_vec3Cross(axis, front)) / metresOf(RING, now.joint);
        }
    }
    applyOperation();
}

void AnimationMaker::turnBy(float across, float up) {
    if (across == 0 && up == 0) {
        return;
    }
    Operation& now = *m_operation;
    constexpr float TURNS = 2, MOVES = 0.4f;  // radians and metres a second
    if (now.moves && now.axis == Axis::FREE) {
        const Vec3f right = {std::sin(m_camera.heading()), -std::cos(m_camera.heading()), 0};
        now.way = RR_vec3Add(now.way, RR_vec3Scale(RR_vec3Add(RR_vec3Scale(right, across), RR_vec3Scale(RR_vec3Cross(right, m_camera.ahead()), up)), MOVES));
    } else {
        now.amount += (std::abs(across) > std::abs(up) ? across : up) * (now.moves ? MOVES : -TURNS);
    }
    applyOperation();
}

void AnimationMaker::applyOperation() {
    const Operation& now = *m_operation;
    const std::optional<float> typed = now.typed.empty() || now.typed == "-" ? std::nullopt : std::optional(std::strtof(now.typed.c_str(), nullptr));
    const bool snaps = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
    const auto inSteps = [&](float value, float step) { return snaps ? std::round(value / step) * step : value; };
    AnimationFile animation = now.before;
    bool has_worked = false;
    if (now.moves) {
        constexpr float STEP = 0.05f;
        Vec3f moved = now.first;
        if (now.axis == Axis::FREE && !typed) {
            const Vec3f way = RR_quatRotate(back(now.frame), now.way);
            moved = RR_vec3Add(moved, {inSteps(way.x, STEP), inSteps(way.y, STEP), inSteps(way.z, STEP)});
        } else {
            moved = RR_vec3Add(moved, RR_vec3Scale(unitOf(now.axis == Axis::FREE ? Axis::X : now.axis), typed.value_or(inSteps(now.amount, STEP))));
        }
        const auto rounded = [](float metres) { return std::round(metres * 1000) / 1000 + 0.0f; };
        has_worked = setMove(animation, m_time, {rounded(moved.x), rounded(moved.y), rounded(moved.z)});
    } else {
        constexpr float STEP = 15;  // degrees
        const Vec3f axis = now.axis == Axis::FREE ? RR_quatRotate(back(now.frame), axisInWorld(now)) : unitOf(now.axis);
        const float degrees = typed ? *typed : inSteps(now.amount / RADIANS, STEP);
        has_worked = setTurn(animation, m_bone, m_time, turnOfQuat(RR_quatMul(RR_quatFromAxisAngle(axis, std::remainder(degrees, 360.0f) * RADIANS), quatOfTurn(now.first))));
    }
    if (has_worked) {
        m_document.show(std::move(animation));
    } else {
        m_message = langText("maker.full");
    }
}

void AnimationMaker::finish(bool keeps) {
    if (!m_operation) {
        return;
    }
    AnimationFile after = m_document.animation();
    const bool has_changed = m_operation->amount != 0 || RR_vec3LengthSq(m_operation->way) > 0 || !m_operation->typed.empty();
    m_document.show(std::move(m_operation->before));
    m_operation.reset();
    if (keeps && has_changed) {
        m_asked.reset();
        m_document.change(std::move(after));
    }
}

void AnimationMaker::change(AnimationFile animation, bool has_worked) {
    if (!has_worked) {
        m_message = langText("maker.full");
        return;
    }
    m_message.clear();
    m_asked.reset();  // what is to be lost is something else now
    m_document.change(std::move(animation));
    m_time = std::min(m_time, m_document.animation().seconds);
}

void AnimationMaker::step(bool moves, float Vec3f::*axis, int direction) {
    finish(true);
    play(false);
    made();
    const bool is_fine = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
    const float size = moves ? (is_fine ? 0.001f : 0.01f) : (is_fine ? 1.0f : 5.0f);
    Vec3f value = moves ? moveNow() : turnNow(m_bone);
    value.*axis = std::round(value.*axis / size + static_cast<float>(direction)) * size;
    if (!moves) {
        value.*axis = std::remainder(value.*axis, 360.0f);
    }
    AnimationFile animation = m_document.animation();
    const bool has_worked = moves ? setMove(animation, m_time, value) : setTurn(animation, m_bone, m_time, value);
    change(std::move(animation), has_worked);
}

// Back to rest, or to what the game's animation does.
void AnimationMaker::resetBone() {
    finish(false);
    AnimationFile animation = m_document.animation();
    bool has_worked = setTurn(animation, m_bone, m_time, {});
    if (m_bone == 0) {
        has_worked = has_worked && setMove(animation, m_time, {});
    }
    change(std::move(animation), has_worked);
}

// --- Files ---

bool AnimationMaker::mayLose(int id) {
    finish(true);
    if (m_document.isSaved() || std::exchange(m_asked, std::nullopt) == id) {
        return true;
    }
    m_asked = id;
    m_message = langText(id == BACK ? "world.leave_unsaved" : "maker.not_saved_yet");
    return false;
}

void AnimationMaker::save() {
    finish(true);
    rename(false);
    if (m_document.animation().keys.empty() && m_document.animation().from.empty()) {
        m_message = langText("maker.nothing_to_save");
        return;
    }
    if (m_document.isHidden()) {
        m_message = langText("maker.name_of_glb", {{"name", m_document.name()}});
        return;
    }
    if (m_document.isNameTaken() && std::exchange(m_asked, std::nullopt) != SAVE) {
        m_asked = SAVE;
        m_message = langText("maker.name_taken", {{"name", m_document.name()}});
        return;
    }
    const MovementDocument::Saved saved = m_document.save();
    const char* const text = saved == MovementDocument::Saved::NOT ? "maker.not_saved" : saved == MovementDocument::Saved::YES ? "maker.saved" : "maker.saved_without_lines";
    m_message = langText(text, {{"mod", m_document.mod()}, {"file", m_document.filePath()}});
}

void AnimationMaker::leave(bool may_lose) {
    if (!may_lose) {
        m_asked.reset();  // Esc is pressed too easily
    }
    m_is_done = mayLose(BACK);
}

void AnimationMaker::rename(bool on) {
    if (on && !m_typed_name) {
        m_typed_name = m_document.name();
        m_focus = NAME;
        SDL_StartTextInput(m_window.window());
    } else if (!on && m_typed_name) {
        m_document.rename(*m_typed_name);
        m_typed_name.reset();
        SDL_StopTextInput(m_window.window());
    }
}

void AnimationMaker::copyLines() {
    SDL_SetClipboardText(m_document.lines().c_str());
    m_message = langText("maker.copied", {{"file", isRider() ? "main.lua" : "mod.json"}, {"mod", m_document.mod()}});
}

// --- Input ---

void AnimationMaker::handleEvent(const SDL_Event& event) {
    if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        leave(true);  // which asks once, if something isn't saved
        m_wants_quit = m_is_done;
        return;
    }
    if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
        SDL_OpenGamepad(event.gdevice.which);
    }
    m_input.noticeDevice(event);
    switch (event.type) {
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            m_drag = Drag::NONE;
            dropKey();
            m_left_stick = m_right_stick = {};
            m_left_trigger = m_right_trigger = 0;
            break;
        case SDL_EVENT_TEXT_INPUT:
            for (const char* letter = event.text.text; m_typed_name && *letter != 0; letter++) {
                const char safe = *letter == ' ' || *letter == '-' ? '_' : *letter >= 'A' && *letter <= 'Z' ? static_cast<char>(*letter - 'A' + 'a') : *letter;
                if (isSafeName("anim_" + *m_typed_name + safe) && m_typed_name->size() < LONGEST_NAME) {
                    *m_typed_name += safe;
                }
            }
            break;
        case SDL_EVENT_KEY_DOWN: handleKey(event.key); break;
        default:
            if (isMouse(event)) {
                handleMouse(event);
            } else {
                handleGamepad(event);
            }
            break;
    }
}

// Numbers and axes, as in Blender. False: it is for something else.
bool AnimationMaker::handleOperationKey(const SDL_KeyboardEvent& key) {
    Operation& now = *m_operation;
    const SDL_Keycode code = key.key;
    constexpr std::size_t LONGEST = 7;  // as "-123.45"
    const bool has_room = now.typed.size() < LONGEST;
    const auto lock = [&](Axis axis) {
        now.axis = now.axis == axis ? Axis::FREE : axis;
        now.amount = 0;
        now.way = {};
    };
    if ((code >= SDLK_0 && code <= SDLK_9) || code == SDLK_PERIOD || code == SDLK_KP_PERIOD) {
        now.typed += !has_room ? "" : code == SDLK_KP_PERIOD ? "." : std::string(1, static_cast<char>(code));
    } else if ((code >= SDLK_KP_1 && code <= SDLK_KP_9) || code == SDLK_KP_0) {
        now.typed += !has_room ? "" : std::to_string(code == SDLK_KP_0 ? 0 : code - SDLK_KP_1 + 1);
    } else if (code == SDLK_MINUS || code == SDLK_KP_MINUS) {
        now.typed = now.typed.starts_with('-') ? now.typed.substr(1) : "-" + now.typed;
    } else if (code == SDLK_BACKSPACE) {
        if (!now.typed.empty()) {
            now.typed.pop_back();
        }
    } else if (code == SDLK_X || code == SDLK_Y || code == SDLK_Z) {
        lock(code == SDLK_X ? Axis::X : code == SDLK_Y ? Axis::Y : Axis::Z);
    } else if (code == SDLK_RETURN || code == SDLK_KP_ENTER || code == SDLK_SPACE) {
        finish(true);
        return true;
    } else if (code == SDLK_ESCAPE) {
        finish(false);
        return true;
    } else {
        return false;
    }
    applyOperation();
    return true;
}

void AnimationMaker::handleKey(const SDL_KeyboardEvent& key) {
    m_uses_gamepad = false;
    if (m_typed_name) {
        if (key.key == SDLK_BACKSPACE) {
            removeLastLetter(*m_typed_name);
        } else if (key.key == SDLK_ESCAPE) {
            m_typed_name = m_document.name();
            rename(false);
        } else if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER || key.key == SDLK_TAB) {
            rename(false);
        }
        return;
    }
    if (m_operation && handleOperationKey(key)) {
        return;
    }
    const bool shift = (key.mod & SDL_KMOD_SHIFT) != 0, ctrl = (key.mod & SDL_KMOD_CTRL) != 0, alt = (key.mod & SDL_KMOD_ALT) != 0;
    switch (key.key) {  // these go on while they are held
        case SDLK_UP: moveFocus(0, -1); return;
        case SDLK_DOWN: moveFocus(0, 1); return;
        case SDLK_LEFT: moveFocus(-1, 0); return;
        case SDLK_RIGHT: moveFocus(1, 0); return;
        case SDLK_PAGEUP: scroll(-10); return;
        case SDLK_PAGEDOWN: scroll(10); return;
        case SDLK_COMMA: goTo(m_time - FRAME_SECONDS); return;
        case SDLK_PERIOD: goTo(m_time + FRAME_SECONDS); return;
        default: break;
    }
    if (ctrl && key.key == SDLK_Z) {
        press(shift ? REDO : UNDO, 1);
        return;
    }
    if (key.repeat) {
        return;
    }
    if (ctrl) {
        switch (key.key) {
            case SDLK_Y: press(REDO, 1); return;
            case SDLK_S: press(SAVE, 1); return;
            case SDLK_N: press(NEW, 1); return;
            case SDLK_C: press(COPY_KEY, 1); return;
            case SDLK_V: press(PASTE_KEY, 1); return;
            default: break;
        }
    }
    // Turning the view to one of the axes; with Ctrl from the other side.
    constexpr float FROM_ABOVE = -EditorCamera::STEEPEST;
    switch (key.scancode) {
        case SDL_SCANCODE_KP_1: m_camera.turnTo(ctrl ? 0 : PI, 0); return;
        case SDL_SCANCODE_KP_3: m_camera.turnTo(ctrl ? PI / 2 : -PI / 2, 0); return;
        case SDL_SCANCODE_KP_7: m_camera.turnTo(0, ctrl ? -FROM_ABOVE : FROM_ABOVE); return;
        case SDL_SCANCODE_KP_PERIOD: m_camera.frame(jointOf(m_bone), 1); return;
        default: break;
    }
    if (ctrl) {
        return;
    }
    switch (key.key) {
        case SDLK_SPACE: play(!m_is_playing); break;
        case SDLK_R: alt ? resetBone() : press(TURN, 1); break;
        case SDLK_G: press(MOVE, 1); break;
        case SDLK_K: press(ADD_KEY, 1); break;
        case SDLK_X:
        case SDLK_DELETE: press(DELETE_KEY, 1); break;
        case SDLK_M: press(MIRROR, 1); break;
        case SDLK_F: press(RIDE, 1); break;
        case SDLK_HOME: goTo(0); break;
        case SDLK_END: goTo(m_document.animation().seconds); break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: activateFocus(); break;
        case SDLK_ESCAPE: leave(false); break;
        default: break;
    }
}

void AnimationMaker::dragTimeline(SDL_FPoint mouse) {
    const float to = std::clamp(toFrame(secondsAt(mouse)), 0.0f, m_document.animation().seconds);
    if (m_dragged_key && to != m_time) {
        AnimationFile animation = m_before_drag;
        if (const std::optional<std::size_t> key = keyAt(animation, *m_dragged_key)) {
            moveKey(animation, *key, to);
            m_document.show(std::move(animation));
        }
    }
    goTo(to);
}

void AnimationMaker::dropKey() {
    m_scrubs = false;
    if (m_dragged_key) {
        AnimationFile after = m_document.animation();
        const bool has_moved = m_time != std::exchange(m_dragged_key, std::nullopt);
        m_document.show(std::move(m_before_drag));
        if (has_moved) {
            change(std::move(after));
        }
    }
}

// Anything but the panel: a ring, a part of the body, or the timeline.
void AnimationMaker::pressAt(SDL_FPoint mouse) {
    if (m_operation) {
        finish(true);
        return;
    }
    const SDL_FRect& area = m_camera.area();
    if (mouse.y > area.h) {
        m_dragged_key.reset();
        if (const std::optional<std::size_t> key = keyUnder(mouse)) {
            m_before_drag = m_document.animation();
            m_dragged_key = m_before_drag.keys[*key].at;
            goTo(*m_dragged_key);
        } else {
            dragTimeline(mouse);
        }
        m_scrubs = true;
    } else if (const std::optional<Handle> handle = handleAt(mouse)) {
        begin(handle->moves, handle->axis);
        m_operation->is_dragged = true;
        m_operation->last = mouse;
    } else if (const std::optional<std::size_t> bone = m_body.boneAt(m_camera.rayThrough(mouse))) {
        m_bone = *bone;
    }
}

void AnimationMaker::handleMouse(const SDL_Event& event) {
    const std::vector<Control> all = controls();
    if (event.type == SDL_EVENT_MOUSE_WHEEL) {
        const int way = event.wheel.y > 0 ? 1 : -1;
        if (const Control* const control = controlAt(all, m_pointer); control != nullptr && control->kind == Control::Kind::CHOICE) {
            press(control->id, way);
        } else if (m_pointer.x < PANEL_WIDTH) {
            scroll(-3 * way);
        } else if (m_pointer.y > m_camera.area().h) {
            goTo(m_time + static_cast<float>(way) * FRAME_SECONDS);
        } else {
            m_camera.zoom(event.wheel.y);
        }
        return;
    }
    m_uses_gamepad = false;
    const bool is_motion = event.type == SDL_EVENT_MOUSE_MOTION;
    const SDL_FPoint mouse = is_motion ? m_window.toLayout(event.motion.x, event.motion.y) : m_window.toLayout(event.button.x, event.button.y);
    const SDL_FPoint before = std::exchange(m_pointer, mouse);
    const bool is_in_view = mouse.x > PANEL_WIDTH && mouse.y < m_camera.area().h;
    if (is_motion) {
        m_handle.reset();
        m_pointed_bone.reset();
        if (m_operation && m_drag != Drag::NONE) {
            m_operation->last = mouse;  // it goes on from there
        }
        if (m_drag == Drag::ORBIT) {
            m_camera.orbit(mouse.x - before.x, mouse.y - before.y);
        } else if (m_drag == Drag::PAN) {
            m_camera.pan(mouse.x - before.x, mouse.y - before.y);
        } else if (m_operation) {
            follow(mouse);
        } else if (m_scrubs) {
            dragTimeline(mouse);
        } else if (is_in_view) {
            m_handle = handleAt(mouse);
            m_pointed_bone = m_handle ? std::nullopt : m_body.boneAt(m_camera.rayThrough(mouse));
        } else if (const Control* const control = controlAt(all, mouse)) {
            m_focus = control->id;
        }
        return;
    }
    const bool is_down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    if (event.button.button == SDL_BUTTON_MIDDLE) {
        m_drag = !is_down || !is_in_view ? Drag::NONE : (SDL_GetModState() & SDL_KMOD_SHIFT) != 0 ? Drag::PAN : Drag::ORBIT;
    } else if (event.button.button == SDL_BUTTON_LEFT && is_down) {
        const Control* const control = controlAt(all, mouse);
        if (control != nullptr && !m_operation) {
            m_focus = control->id;
            press(control->id, directionAt(*control, mouse));
        } else {
            rename(false);
            pressAt(mouse);
            // Beside everything it turns the view, for those without a middle button.
            if (is_in_view && !m_operation && !m_body.boneAt(m_camera.rayThrough(mouse))) {
                m_drag = Drag::ORBIT;
            }
        }
    } else if (event.button.button == SDL_BUTTON_LEFT) {
        m_drag = Drag::NONE;
        dropKey();
        if (m_operation && m_operation->is_dragged) {
            finish(true);
        }
    } else if (event.button.button == SDL_BUTTON_RIGHT && is_down) {
        if (m_operation) {
            finish(false);
        } else if (!is_in_view) {
            leave(false);
        }
    }
}

// Up and down change the last letter, right adds one, left takes it away.
void AnimationMaker::typeWithGamepad(int button) {
    constexpr std::string_view LETTERS = "abcdefghijklmnopqrstuvwxyz0123456789_";
    std::string& name = *m_typed_name;
    const auto turn = [&](std::size_t by) {
        const std::size_t now = name.empty() ? LETTERS.size() - by : LETTERS.find(name.back());
        name.resize(name.empty() ? 1 : name.size());
        name.back() = LETTERS[(std::min(now, LETTERS.size()) + by) % LETTERS.size()];
    };
    switch (button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: turn(LETTERS.size() - 1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: turn(1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: name += name.size() < LONGEST_NAME ? "a" : ""; break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: removeLastLetter(name); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: rename(false); break;
        case SDL_GAMEPAD_BUTTON_EAST:
            m_typed_name = m_document.name();
            rename(false);
            break;
        case SDL_GAMEPAD_BUTTON_START: press(SAVE, 1); break;
        default: break;
    }
}

// The left stick goes through the time, or turns what is in hand; the d-pad is for the panel.
void AnimationMaker::handleGamepad(const SDL_Event& event) {
    if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        constexpr float MIDDLE = 0.2f;
        const float full = static_cast<float>(event.gaxis.value) / 32767;
        const float value = std::abs(full) < MIDDLE ? 0 : full;
        m_uses_gamepad |= value != 0;
        switch (event.gaxis.axis) {
            case SDL_GAMEPAD_AXIS_LEFTX: m_left_stick.x = value; break;
            case SDL_GAMEPAD_AXIS_LEFTY: m_left_stick.y = value; break;
            case SDL_GAMEPAD_AXIS_RIGHTX: m_right_stick.x = value; break;
            case SDL_GAMEPAD_AXIS_RIGHTY: m_right_stick.y = value; break;
            case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: m_right_trigger = value; break;
            case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: m_left_trigger = value; break;
            default: break;
        }
        return;
    }
    if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        return;
    }
    m_uses_gamepad = true;
    if (m_typed_name) {
        typeWithGamepad(event.gbutton.button);
        return;
    }
    switch (event.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: moveFocus(0, -1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: moveFocus(0, 1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: moveFocus(-1, 0); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: moveFocus(1, 0); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: m_operation ? finish(true) : activateFocus(); break;
        case SDL_GAMEPAD_BUTTON_WEST: m_operation ? finish(true) : begin(false, m_axis == Axis::FREE ? Axis::X : m_axis); break;
        case SDL_GAMEPAD_BUTTON_NORTH:
            if (m_operation) {
                m_operation->axis = static_cast<Axis>((static_cast<int>(m_operation->axis) + 1) % 4);
                m_operation->amount = 0;
                m_operation->way = {};
                applyOperation();
            } else {
                press(ADD_KEY, 1);
            }
            break;
        case SDL_GAMEPAD_BUTTON_EAST:
            if (m_operation) {
                finish(false);
            } else {
                leave(false);
            }
            break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: {
            const int way = event.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER ? 1 : TAB_COUNT - 1;
            press(TAB_BONES + (static_cast<int>(m_tab) + way) % TAB_COUNT, 1);
            break;
        }
        case SDL_GAMEPAD_BUTTON_BACK: press(UNDO, 1); break;
        case SDL_GAMEPAD_BUTTON_START: press(SAVE, 1); break;
        case SDL_GAMEPAD_BUTTON_LEFT_STICK: play(!m_is_playing); break;
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK: m_camera.frame(jointOf(m_bone), 1); break;
        default: break;
    }
}

// --- Drawing ---

void AnimationMaker::buildScene() {
    constexpr float SUN = 45;
    const auto precise = [](const Vec3f& place) { return Vec3d{place.x, place.y, place.z}; };
    m_scene.instances.clear();
    m_scene.poses.clear();
    m_scene.fog.is_on = false;
    m_scene.sunlight = sunlightAt(SUN);
    m_scene.background.panorama.strips = m_drawing.uploaded.sky;
    m_scene.instances.push_back(m_floor.instance(m_passed));
    if (const BikeKind* const ridden = bike()) {
        Instance under;
        under.model = m_drawing.uploaded.model(ridden->model);
        under.rotation = m_lean;
        under.level = 0;
        under.first_pose = addWheelPoses(m_scene, *m_drawing.assets.models.find(ridden->model), m_wheels, {});
        m_scene.instances.push_back(under);
    }
    Instance person;
    person.model = m_drawing.uploaded.model(modelId());
    person.textures = m_drawing.uploaded.skins[static_cast<std::size_t>(riderFigure().skin)];
    person.position = precise(m_seat);
    person.rotation = m_lean;
    person.level = 0;
    person.first_pose = addPoses(m_scene, model(), m_pose.bones);
    m_scene.instances.push_back(person);
}

SDL_FPoint AnimationMaker::placeOnRing(Axis axis, float degrees) const {
    const Vec3f joint = jointOf(m_bone);
    const Vec3f around = RR_quatRotate(axesOf(m_bone, false), unitOf(axis));
    return m_camera.onScreen(onCircle(joint, besides(around), metresOf(RING, joint), degrees * RADIANS)).value_or(SDL_FPoint{});
}

std::optional<AnimationMaker::Handle> AnimationMaker::handleAt(SDL_FPoint mouse) const {
    constexpr float NEAR = 10;
    if (!m_made || m_is_playing) {
        return std::nullopt;
    }
    const Vec3f joint = jointOf(m_bone), to_eye = RR_vec3Sub(m_camera.eye(), joint);
    std::optional<Handle> found;
    float nearest = NEAR;
    const auto notice = [&](const Vec3f& place, const Handle& handle) {
        const std::optional<SDL_FPoint> at = m_camera.onScreen(place);
        if (at && apart(*at, mouse) < nearest) {
            nearest = apart(*at, mouse);
            found = handle;
        }
    };
    for (const Axis axis : AXES) {
        if (m_bone == 0) {
            const Vec3f along = RR_quatRotate(axesOf(m_bone, true), unitOf(axis));
            for (float at = ARROW_FROM; at <= ARROW_TO; at += 5) {
                notice(RR_vec3Add(joint, RR_vec3Scale(along, metresOf(at, joint))), {true, axis});
            }
        }
        const std::pair<Vec3f, Vec3f> sides = besides(RR_quatRotate(axesOf(m_bone, false), unitOf(axis)));
        constexpr int STEPS = 120;
        for (int i = 0; i < STEPS; i++) {
            const Vec3f place = onCircle(joint, sides, metresOf(RING, joint), 2 * PI * static_cast<float>(i) / STEPS);
            if (RR_vec3Dot(RR_vec3Sub(place, joint), to_eye) >= -1e-4f) {
                notice(place, {false, axis});
            }
        }
    }
    return found;
}

void AnimationMaker::addHandles(LineDrawer& lines) const {
    const auto paint = [&](std::size_t bone, const DrawColor& color) {
        for (const PosedBody::Face& face : m_body.faces()) {
            const Vec3f normal = RR_vec3Cross(RR_vec3Sub(face.corners[1], face.corners[0]), RR_vec3Sub(face.corners[2], face.corners[0]));
            if (face.bone == bone && RR_vec3Dot(normal, RR_vec3Sub(m_camera.eye(), face.corners[0])) > 0) {
                const std::optional<SDL_FPoint> a = m_camera.onScreen(face.corners[0]), b = m_camera.onScreen(face.corners[1]), c = m_camera.onScreen(face.corners[2]);
                if (a && b && c) {
                    lines.triangle(*a, *b, *c, color);
                }
            }
        }
    };
    if (m_is_playing) {
        return;  // so that one sees the movement
    }
    if (m_pointed_bone && m_pointed_bone != m_bone) {
        paint(*m_pointed_bone, POINTED_BONE);
    }
    if (!m_operation) {
        paint(m_bone, CHOSEN_BONE);
    }
    const Vec3f joint = m_operation ? m_operation->joint : jointOf(m_bone);
    const Vec3f to_eye = RR_vec3Sub(m_camera.eye(), joint);
    const std::optional<SDL_FPoint> middle = m_camera.onScreen(joint);
    if (!middle) {
        return;
    }
    const auto addAxis = [&](Axis axis, bool moves, bool is_chosen) {
        const Vec3f way = RR_quatRotate(m_operation ? m_operation->frame : axesOf(m_bone, moves), unitOf(axis));
        const float width = is_chosen ? 6.0f : 3.5f;
        if (moves) {
            const std::optional<SDL_FPoint> from = m_camera.onScreen(RR_vec3Add(joint, RR_vec3Scale(way, metresOf(ARROW_FROM, joint))));
            const std::optional<SDL_FPoint> to = m_camera.onScreen(RR_vec3Add(joint, RR_vec3Scale(way, metresOf(ARROW_TO, joint))));
            if (from && to) {
                lines.line(*from, *to, width, colorOf(axis));
                lines.diamond(*to, is_chosen ? 13.0f : 10.0f, colorOf(axis));
            }
            return;
        }
        const std::pair<Vec3f, Vec3f> sides = besides(way);
        constexpr int STEPS = 48;
        std::optional<SDL_FPoint> last;
        for (int i = 0; i <= STEPS; i++) {
            const Vec3f place = onCircle(joint, sides, metresOf(RING, joint), 2 * PI * static_cast<float>(i) / STEPS);
            const std::optional<SDL_FPoint> now = m_camera.onScreen(place);
            DrawColor color = colorOf(axis);
            color.alpha = RR_vec3Dot(RR_vec3Sub(place, joint), to_eye) >= 0 ? 1.0f : 0.2f;  // behind him
            if (last && now) {
                lines.line(*last, *now, width, color);
            }
            last = now;
        }
    };
    for (const Axis axis : AXES) {
        if (m_operation) {
            if (m_operation->axis == axis) {
                addAxis(axis, m_operation->moves, true);
            }
            continue;
        }
        addAxis(axis, false, m_handle == Handle{false, axis});
        if (m_bone == 0) {
            addAxis(axis, true, m_handle == Handle{true, axis});
        }
    }
    lines.diamond(*middle, 8, {0.05f, 0.03f, 0.02f, 0.8f});
    lines.diamond(*middle, 5, {1, 1, 1, 1});
}

Frame AnimationMaker::frame(int width, int height) {
    OverlayPainter painter = m_window.begin(width, height);
    const float all = std::max(m_window.width(), PANEL_WIDTH * 1.5f);
    m_camera.setArea({PANEL_WIDTH, 0, all - PANEL_WIDTH, SCREEN_HEIGHT - TIMELINE_HEIGHT});
    if (m_body.faces().empty()) {
        moveOn(0);
    }
    buildScene();
    painter.clipTo(m_camera.area());
    LineDrawer lines;
    addHandles(lines);
    lines.paint(painter);
    drawHelp(painter);
    painter.clipToAll();
    drawTimeline(painter);
    drawPanel(painter);
    View view;
    view.scene = &m_scene;
    view.camera = m_camera.camera();
    view.left = PANEL_WIDTH / all;
    view.bottom = m_camera.area().h / SCREEN_HEIGHT;
    Frame frame;
    frame.window = m_window.id();
    frame.overlay = &m_window.overlay();
    frame.views.push_back(view);
    return frame;
}

DrawResult AnimationMaker::draw(Uint64 now_ns) {
    if (m_is_done) {
        return DrawResult::NOTHING_TO_SHOW;
    }
    moveOn(m_last_ns != 0 ? std::min(static_cast<float>(now_ns - m_last_ns) / 1e9f, 0.1f) : 0);
    m_last_ns = now_ns;
    m_letters.nextFrame();
    const Frame shown = frame();
    return m_drawing.renderer->draw({&shown, 1});
}

RaceEnd runAnimationMaker(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, SDL_Window* window) {
    AnimationMaker maker(drawing, settings, mods, window);
    if (!maker.hasWindow()) {
        return RaceEnd::NO_WINDOW;
    }
    while (!maker.isDone()) {
        reportAlive();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            maker.handleEvent(event);
        }
        if (maker.wantsQuit()) {
            return RaceEnd::QUIT;
        }
        const DrawResult result = maker.draw(SDL_GetTicksNS());
        if (result == DrawResult::LOST) {
            return RaceEnd::LOST;
        }
        if (result == DrawResult::NOTHING_TO_SHOW) {
            SDL_Delay(16);
        }
    }
    return RaceEnd::LEFT;
}
