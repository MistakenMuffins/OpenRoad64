#include "player_tabs.hpp"

#include "core/lang.hpp"
#include "input_labels.hpp"
#include "menu_style.hpp"

namespace {

constexpr float GAP = 8;
constexpr float CROSS_SIZE = 36;
constexpr float INSET = 18;
constexpr float NAME_PART = 0.56f;  // of the tab's height; what he rides with is below it
constexpr float EDGE = 6;           // the red one of the open tab
constexpr TextStyle NAME_TEXT = {27, 4.6f, 0, DIM, false};
constexpr TextStyle DEVICE_TEXT = {16, 2.6f, 0, DIM, false};

bool isIn(const SDL_FRect& rect, SDL_FPoint point) { return SDL_PointInRectFloat(&point, &rect); }

}  // namespace

// Always as wide as if there were all players, so that none of them moves when another one comes.
SDL_FRect PlayerTabs::tabRect(int player) const {
    const float width = (m_area.w - (MAX_SCREEN_PLAYERS - 1) * GAP) / MAX_SCREEN_PLAYERS;
    return {m_area.x + static_cast<float>(player) * (width + GAP), m_area.y, width, m_area.h};
}

SDL_FRect PlayerTabs::crossRect(int player) const {
    const SDL_FRect tab = tabRect(player);
    return {tab.x + tab.w - CROSS_SIZE - GAP, tab.y + EDGE + GAP, CROSS_SIZE, CROSS_SIZE};
}

PlayerTabs::Spot PlayerTabs::spotAt(SDL_FPoint mouse) const {
    if (canAdd() && isIn(addRect(), mouse)) {
        return {Part::ADD};
    }
    for (int player = 0; player < m_choices.player_count; player++) {
        if (player > 0 && isIn(crossRect(player), mouse)) {
            return {Part::CROSS, player};
        }
        if (isIn(tabRect(player), mouse)) {
            return {Part::TAB, player};
        }
    }
    return {};
}

void PlayerTabs::draw(MenuPainter& painter, int open, Spot lit) const {
    const std::vector<SDL_JoystickID> gamepads = connectedGamepads();
    const std::vector<PlayerDevices> devices = assignDevices(m_choices, m_controls, gamepads);
    for (int player = 0; player < m_choices.player_count; player++) {
        const SDL_FRect tab = tabRect(player);
        const bool is_lit = lit == Spot{Part::TAB, player};
        const bool is_open = player == open;
        painter.box(tab, is_lit ? ROW_IN_USE : is_open ? PANEL_HEADING : ROW_LIGHT);
        if (is_open) {
            painter.box({tab.x, tab.y, tab.w, EDGE}, RED);
        }

        TextStyle name = NAME_TEXT;
        name.color = is_open || is_lit ? CREAM : DIM;
        const float width = (player > 0 ? crossRect(player).x : tab.x + tab.w) - INSET - tab.x - INSET / 2;
        painter.textInside(langText("race.player", {{"n", std::to_string(player + 1)}}), {tab.x + INSET, tab.y + EDGE, width, tab.h * NAME_PART - EDGE}, name, false);
        const PlayerDevices& his = devices[static_cast<std::size_t>(player)];
        TextStyle device = DEVICE_TEXT;
        device.color = his.hasNone() ? ORANGE : is_lit ? CREAM : DIM;
        const float top = tab.y + tab.h * NAME_PART;
        const float device_width = tab.w - 2 * INSET;
        painter.text(fitText(his.hasNone() ? langText("settings.controls.no_device") : devicesText(his, gamepads), device_width, device), tab.x + INSET, top + 4, device);
        if (player > 0) {
            painter.choiceButton("X", crossRect(player), lit == Spot{Part::CROSS, player} ? ButtonLook::WAITING : ButtonLook::PLAIN);
        }
    }
    if (canAdd()) {
        painter.choiceButton("+ " + langText("settings.controls.add_player"), addRect(), lit.part == Part::ADD ? ButtonLook::CHOSEN : ButtonLook::PLAIN);
    }
}
