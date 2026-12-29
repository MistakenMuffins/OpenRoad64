#include "editor_controls.hpp"

#include <algorithm>
#include <cmath>

#include "menu/menu_style.hpp"

namespace {

constexpr TextStyle SMALL = {17, 2.8f, 0, CREAM, false};

}  // namespace

const EditorControl* controlAt(const std::vector<EditorControl>& controls, SDL_FPoint mouse) {
    const auto found = std::ranges::find_if(controls, [&](const EditorControl& control) { return SDL_PointInRectFloat(&mouse, &control.rect); });
    return found != controls.end() ? &*found : nullptr;
}

int directionAt(const EditorControl& control, SDL_FPoint mouse) {
    constexpr float BACK_PART = 0.25f;  // of a choice's width: a click there goes back
    return control.kind == EditorControl::Kind::CHOICE && mouse.x < control.rect.x + control.rect.w * BACK_PART ? -1 : 1;
}

const EditorControl& controlBeside(const std::vector<EditorControl>& controls, const EditorControl& now, int across, int down) {
    const auto middleOf = [](const SDL_FRect& rect) { return SDL_FPoint{rect.x + rect.w / 2, rect.y + rect.h / 2}; };
    const SDL_FPoint from = middleOf(now.rect);
    const EditorControl* nearest = &now;
    float least = 1e9f;
    for (const EditorControl& other : controls) {
        const SDL_FPoint to = middleOf(other.rect);
        const float ahead = across != 0 ? (to.x - from.x) * static_cast<float>(across) : (to.y - from.y) * static_cast<float>(down);
        const float aside = std::abs(across != 0 ? to.y - from.y : to.x - from.x);
        if (ahead > 2 && (across == 0 || aside < 4) && ahead * 10 + aside < least) {
            least = ahead * 10 + aside;
            nearest = &other;
        }
    }
    return *nearest;
}

void drawControl(MenuPainter& painter, const EditorControl& control, bool is_focused, const std::string& placeholder) {
    const SDL_FRect& rect = control.rect;
    TextStyle style = SMALL;
    switch (control.kind) {
        case EditorControl::Kind::SLIDER:
            painter.box({rect.x, rect.y + 24, rect.w, 14}, is_focused ? BUTTON_POINTED : BUTTON);
            painter.box({rect.x, rect.y + 24, rect.w * control.value, 14}, ORANGE);
            painter.box({rect.x + (rect.w - 8) * control.value, rect.y + 20, 8, 22}, CREAM);
            painter.text(control.label, rect.x, rect.y, SMALL);
            break;
        case EditorControl::Kind::ROW:
            if (control.is_on || is_focused) {
                painter.box(rect, control.is_on ? CREAM : BUTTON_POINTED);
            }
            style.color = control.is_on ? ON_CREAM : CREAM;
            painter.textInside(control.label, {rect.x + 10, rect.y, rect.w - 20, rect.h}, style, false);
            break;
        case EditorControl::Kind::TEXT: {
            painter.box(rect, control.is_on || is_focused ? BUTTON_POINTED : BUTTON);
            const bool is_empty = control.label.empty() && !control.is_on;
            style.color = is_empty ? DIM : CREAM;
            painter.textInside(is_empty ? placeholder : control.label + (control.is_on ? "_" : ""), {rect.x + 12, rect.y, rect.w - 24, rect.h}, style, false);
            break;
        }
        default: painter.choiceButton(control.label, rect, control.is_on ? ButtonLook::CHOSEN : is_focused ? ButtonLook::POINTED : ButtonLook::PLAIN); break;
    }
}

void drawKeyHints(MenuPainter& painter, const std::vector<Hint>& hints, const SDL_FRect& area) {
    const float width = area.w - 32;
    std::vector<std::vector<Hint>> rows(1);
    float x = 0;
    for (const Hint& hint : hints) {
        if (x > 0 && x + hintWidth(hint) > width) {
            rows.emplace_back();
            x = 0;
        }
        x += hintWidth(hint);
        rows.back().push_back(hint);
    }
    const float height = 40 * static_cast<float>(rows.size()) + 8;
    float y = area.y + area.h - height;
    painter.box({area.x, y, area.w, height}, {PLATE_DARK.r, PLATE_DARK.g, PLATE_DARK.b, 0.75f});
    y += 4;
    for (const std::vector<Hint>& row : rows) {
        painter.hintLine(row, {area.x + 16, y, width, 40});
        y += 40;
    }
}

void LineDrawer::line(SDL_FPoint a, SDL_FPoint b, float width, const DrawColor& color) {
    const float length = std::hypot(a.x - b.x, a.y - b.y);
    if (length < 0.01f) {
        return;
    }
    const SDL_FPoint aside = {-(b.y - a.y) / length * width / 2, (b.x - a.x) / length * width / 2};
    quad({a.x + aside.x, a.y + aside.y}, {b.x + aside.x, b.y + aside.y}, {b.x - aside.x, b.y - aside.y}, {a.x - aside.x, a.y - aside.y}, color);
}

void LineDrawer::diamond(SDL_FPoint at, float size, const DrawColor& color) { quad({at.x, at.y - size}, {at.x + size, at.y}, {at.x, at.y + size}, {at.x - size, at.y}, color); }

void LineDrawer::quad(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_FPoint d, const DrawColor& color) {
    triangle(a, b, c, color);
    triangle(a, c, d, color);
}

void LineDrawer::triangle(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, const DrawColor& color) {
    for (const SDL_FPoint& corner : {a, b, c}) {
        m_shapes.corners.push_back({corner.x, corner.y, 0, 0, color});
    }
}

void LineDrawer::paint(MenuPainter& painter) const {
    if (!m_shapes.corners.empty()) {
        painter.triangles(m_shapes);
    }
}
