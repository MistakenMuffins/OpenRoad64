#include "race_menu.hpp"

#include <utility>

#include "core/lang.hpp"
#include "menu_style.hpp"

namespace {
constexpr float PANEL_WIDTH = 760, ROW_HEIGHT = 74, INSET = 34, TITLE_HEIGHT = 120;
constexpr TextStyle TITLE = {44, 7.5f, 0, CREAM};
}  // namespace

RaceMenu::RaceMenu(MenuPlace& place, RaceCamera& camera, Settings& settings, std::string settings_path, bool can_stop, bool can_restart)
    : m_place(place), m_camera(camera), m_settings(settings), m_settings_menu(place, settings, std::move(settings_path)), m_can_stop(can_stop), m_can_restart(can_restart) {}

void RaceMenu::openPage(Page page, int row) {
    m_page = page;
    m_list.select(row);
}

std::vector<MenuRow> RaceMenu::rows() {
    const auto wish = [this](RaceWish wanted) { return [this, wanted](int) { m_wish = wanted; }; };
    if (m_page == Page::CAMERA) {
        return {
            {RowKind::CHOICE, langText("race.camera.height"), "", "", [this](int direction) { tiltCamera(m_camera, direction); }},
            {RowKind::CHOICE, langText("race.camera.distance"), "", "", [this](int direction) { zoomCamera(m_camera, direction); }},
            {RowKind::ACTION, langText("race.camera.reset"), "", "", [this](int) { RR_cameraResetZoom(m_camera, m_settings.bugs); }},
            {RowKind::ACTION, langText("race.camera.done"), "", "", [this](int) { openPage(Page::FIRST, 0); }},
        };
    }
    std::vector<MenuRow> rows = {{RowKind::ACTION, langText("race.pause.go_on"), "", "", wish(RaceWish::GO_ON)}};
    if (m_can_restart) {
        rows.push_back({RowKind::ACTION, langText("race.pause.restart"), "", "", wish(RaceWish::RESTART)});
    }
    rows.push_back({RowKind::ACTION, langText("race.pause.camera"), "", "", [this](int) { openPage(Page::CAMERA, 0); }});
    rows.push_back({RowKind::ACTION, langText("race.pause.settings"), "", "", [this](int) { m_settings_menu.open(); }});
    rows.push_back({RowKind::ACTION, langText("race.pause.leave"), "", "", wish(RaceWish::LEAVE)});
    return rows;
}

// The camera's rows are at the bottom, so that the bike can be seen.
void RaceMenu::placeList() {
    const float height = static_cast<float>(rows().size()) * ROW_HEIGHT;
    const float top = m_page == Page::CAMERA ? SCREEN_HEIGHT - height - 30 : (SCREEN_HEIGHT - height + TITLE_HEIGHT) / 2;
    m_list.place({(m_place.width() - PANEL_WIDTH) / 2, top, PANEL_WIDTH, ROW_HEIGHT, 480});
}

void RaceMenu::handleEvent(const SDL_Event& event) {
    if (m_settings_menu.isOpen()) {
        m_settings_menu.handleEvent(event);
        if (m_settings_menu.wantsQuit()) {
            m_wish = RaceWish::QUIT;
        }
        return;
    }
    placeList();
    const std::vector<MenuRow> all_rows = rows();
    const MenuPress press = m_input.read(event);
    if (press.action == MenuAction::BACK) {
        if (m_page == Page::CAMERA) {
            openPage(Page::FIRST, 0);
        } else {
            m_wish = RaceWish::GO_ON;
        }
    } else if (m_list.act(all_rows, press)) {
        return;
    } else if (event.type == SDL_EVENT_MOUSE_MOTION) {
        m_list.pointAt(all_rows, m_place.toLayout(event.motion.x, event.motion.y));
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
        m_list.click(all_rows, m_place.toLayout(event.button.x, event.button.y));
    } else if (event.type == SDL_EVENT_MOUSE_WHEEL && m_page == Page::CAMERA && event.wheel.y != 0) {
        zoomCamera(m_camera, event.wheel.y > 0 ? -1 : 1);
    }
}

void RaceMenu::draw(MenuPainter& painter) {
    if (m_settings_menu.isOpen()) {
        m_settings_menu.draw(painter);
        return;
    }
    placeList();
    const std::vector<MenuRow> all_rows = rows();
    const SDL_FRect first = m_list.rowRect(0);
    const float title = m_page == Page::CAMERA ? 0 : TITLE_HEIGHT;
    painter.box({first.x, first.y - title, first.w, title + ROW_HEIGHT * static_cast<float>(all_rows.size())}, {0.03f, 0.015f, 0.015f, 0.80f});
    if (m_page == Page::FIRST) {
        painter.text(langText(m_can_stop ? "race.pause.title" : "race.pause.no_stop"), first.x + INSET, first.y - TITLE_HEIGHT + 36, TITLE);
    }
    m_list.draw(painter, all_rows);
}
