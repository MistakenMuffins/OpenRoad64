#include "player_boxes.hpp"

#include <algorithm>

#include "core/lang.hpp"
#include "menu_style.hpp"

namespace {

constexpr float GAP = 24;
constexpr SDL_FPoint ONE_BOX = {680, 440};
constexpr SDL_FPoint BOX = {600, 360};  // of several, if there is room
constexpr float CROSS_SIZE = 52;
constexpr float INSET = 28;
constexpr TextStyle NAME_TEXT = {44, 7.4f, 0, CREAM, false};
constexpr TextStyle DEVICE_TEXT = {21, 3.4f, 0, DIM, false};
constexpr float DEVICE_LINE = 32;

}  // namespace

void PlayerBoxes::place(const SDL_FRect& area, const SDL_FRect& add_button) {
    m_area = area;
    m_add_button = add_button;
}

// One in the middle, two side by side, more two by two.
SDL_FRect PlayerBoxes::boxRect(int player) const {
    const int count = m_choices.player_count;
    const int columns = count > 1 ? 2 : 1;
    const int rows = count > 2 ? 2 : 1;
    const SDL_FPoint most = count > 1 ? BOX : ONE_BOX;
    const float width = std::min((m_area.w - (columns - 1) * GAP) / columns, most.x);
    const float height = std::min((m_area.h - (rows - 1) * GAP) / rows, most.y);
    const float left = m_area.x + (m_area.w - columns * width - (columns - 1) * GAP) / 2;
    const float top = m_area.y + (m_area.h - rows * height - (rows - 1) * GAP) / 2;
    return {left + (player % 2) * (width + GAP), top + (player / 2) * (height + GAP), width, height};
}

SDL_FRect PlayerBoxes::crossRect(int player) const {
    const SDL_FRect box = boxRect(player);
    return {box.x + box.w - CROSS_SIZE, box.y, CROSS_SIZE, CROSS_SIZE};
}

PlayerBoxes::Spot PlayerBoxes::spotAt(SDL_FPoint mouse) const {
    if (canAdd() && SDL_PointInRectFloat(&mouse, &m_add_button)) {
        return {Part::ADD};
    }
    for (int player = 0; player < m_choices.player_count; player++) {
        const SDL_FRect box = boxRect(player);
        const SDL_FRect cross = crossRect(player);
        if (player > 0 && SDL_PointInRectFloat(&mouse, &cross)) {
            return {Part::CROSS, player};
        }
        if (SDL_PointInRectFloat(&mouse, &box)) {
            return {Part::BOX, player};
        }
    }
    return {};
}

bool PlayerBoxes::move(int across, int down) {
    const int count = m_choices.player_count;
    if (m_selected.part == Part::ADD) {
        if (down > 0) {
            m_selected = {Part::BOX, std::min(1, count - 1)};  // the one below it
        }
        return down >= 0;
    }
    const int player = m_selected.player;
    if (down < 0 && player < 2) {
        if (canAdd()) {
            m_selected = {Part::ADD};
        }
        return canAdd();
    }
    const int next = player + across + 2 * down;
    const bool is_in_row = across == 0 || next / 2 == player / 2;
    if (next >= 0 && next < count && is_in_row) {
        m_selected = {Part::BOX, next};
    } else if (down > 0 && player < 2 && count > 2) {
        m_selected = {Part::BOX, count - 1};  // there is only one in the row below
    }
    return true;
}

void PlayerBoxes::draw(MenuPainter& painter, bool is_in_use, Spot pointed) const {
    const std::vector<SDL_JoystickID> gamepads = connectedGamepads();
    const std::vector<PlayerDevices> devices = assignDevices(m_choices, m_controls, gamepads);
    for (int player = 0; player < m_choices.player_count; player++) {
        const SDL_FRect box = boxRect(player);
        const bool is_selected = is_in_use && m_selected == Spot{Part::BOX, player};
        painter.box(box, is_selected ? ROW_IN_USE : BUTTON);
        if (is_selected) {
            painter.box({box.x, box.y, 8, box.h}, RED);
        }

        const PlayerDevices& his = devices[static_cast<std::size_t>(player)];
        const std::string text = his.hasNone() ? langText("settings.controls.no_device") : devicesText(his, gamepads);
        TextStyle style = DEVICE_TEXT;
        style.color = his.hasNone() ? ORANGE : is_selected ? CREAM : DIM;
        const std::vector<std::string> lines = linesOf(text, style, box.w - 2 * INSET);
        const float height = NAME_TEXT.height + INSET + static_cast<float>(lines.size()) * DEVICE_LINE;
        float top = box.y + (box.h - height) / 2;
        painter.textCentered(langText("race.player", {{"n", std::to_string(player + 1)}}), {box.x, top, box.w, NAME_TEXT.height}, NAME_TEXT);
        top += NAME_TEXT.height + INSET;
        for (const std::string& line : lines) {
            painter.textCentered(line, {box.x, top, box.w, DEVICE_LINE}, style);
            top += DEVICE_LINE;
        }
        if (player > 0) {
            painter.choiceButton("X", crossRect(player), pointed == Spot{Part::CROSS, player} ? ButtonLook::WAITING : ButtonLook::PLAIN);
        }
    }
    if (canAdd()) {
        const bool is_selected = (is_in_use && m_selected.part == Part::ADD) || pointed.part == Part::ADD;
        painter.choiceButton(langText("settings.controls.add_player"), m_add_button, is_selected ? ButtonLook::CHOSEN : ButtonLook::POINTED);
    }
}
