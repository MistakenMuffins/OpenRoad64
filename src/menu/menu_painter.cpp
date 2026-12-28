#include "menu_painter.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "menu_art.hpp"
#include "menu_style.hpp"

namespace {
constexpr TextStyle BUTTON_TEXT = {18, 3.0f, 0, DIM, false};
constexpr TextStyle HINT_TEXT = {17, 2.8f, 0, DIM, false};
constexpr float BUTTON_INSET = 14;  // on both sides of its text
}  // namespace

void MenuPainter::textCentered(const std::string& label, const SDL_FRect& place, const TextStyle& style) {
    text(label, place.x + (place.w - textWidth(label, style)) / 2, place.y + (place.h - style.height) / 2, style);
}

void MenuPainter::textRight(const std::string& label, float right, float y, const TextStyle& style) {
    text(label, right - textWidth(label, style), y, style);
}

float MenuPainter::lines(const std::string& long_text, float x, float y, float width, float line_height, const TextStyle& style) {
    float height = 0;
    for (const std::string& line : linesOf(long_text, style, width)) {
        text(line, x, y + height, style);
        height += line_height;
    }
    return height;
}

void MenuPainter::textInside(const std::string& label, const SDL_FRect& place, const TextStyle& wanted, bool is_centered) {
    const TextStyle style = styleThatFits(label, place.w, wanted);
    std::vector<std::string> lines = {label};
    constexpr float ROUNDING = 0.5f;  // a text made to fit can be wider by less than this
    if (textWidth(label, style) > place.w + ROUNDING) {
        lines = linesOf(label, style, place.w);
        for (std::size_t i = 2; i < lines.size(); i++) {
            lines[1] += " " + lines[i];
        }
        lines.resize(std::min<std::size_t>(lines.size(), 2));
    }
    const float line_height = style.height * 1.35f;
    float top = place.y + (place.h - style.height - static_cast<float>(lines.size() - 1) * line_height) / 2;
    for (const std::string& line : lines) {
        const std::string shown = fitText(line, place.w + ROUNDING, style);
        text(shown, is_centered ? place.x + (place.w - textWidth(shown, style)) / 2 : place.x, top, style);
        top += line_height;
    }
}

void MenuPainter::highlight(const SDL_FRect& rect) {
    box(rect, {RED.r, RED.g, RED.b, 0.24f});
    box({rect.x, rect.y, 8.0f, rect.h}, RED);
}

void MenuPainter::sign(const SDL_FRect& rect, float slant, SDL_FColor color) {
    const DrawColor plain = {color.r, color.g, color.b, color.a};
    const DrawnCorner top_left = {rect.x, rect.y, 0, 0, plain};
    const DrawnCorner top_right = {rect.x + rect.w, rect.y, 0, 0, plain};
    const DrawnCorner bottom_right = {rect.x + rect.w - slant, rect.y + rect.h, 0, 0, plain};
    const DrawnCorner bottom_left = {rect.x, rect.y + rect.h, 0, 0, plain};
    triangles({std::nullopt, {top_left, top_right, bottom_right, top_left, bottom_right, bottom_left}});
}

void MenuPainter::choiceButton(const std::string& label, const SDL_FRect& rect, ButtonLook look) {
    const SDL_FColor color = look == ButtonLook::CHOSEN    ? CREAM
                             : look == ButtonLook::WAITING ? RED
                             : look == ButtonLook::POINTED ? BUTTON_POINTED
                                                           : BUTTON;
    TextStyle style = BUTTON_TEXT;
    style.color = look == ButtonLook::CHOSEN ? ON_CREAM : look == ButtonLook::PLAIN ? DIM : CREAM;
    box(rect, color);
    textInside(label, {rect.x + BUTTON_INSET / 2, rect.y, rect.w - BUTTON_INSET, rect.h}, style, true);
}

constexpr float KEY_INSET = 10, KEY_GAP = 6, TEXT_GAP = 12, HINT_GAP = 36;

float hintWidth(const Hint& hint) {
    float width = TEXT_GAP - KEY_GAP + textWidth(hint.text, HINT_TEXT) + HINT_GAP;
    for (const std::string& key : hint.keys) {
        width += textWidth(key, HINT_TEXT) + KEY_INSET * 2 + KEY_GAP;
    }
    return width;
}

void MenuPainter::hintLine(const std::vector<Hint>& hints, const SDL_FRect& rect) {
    constexpr float KEY_HEIGHT = 32;
    TextStyle style = HINT_TEXT;
    const float text_top = rect.y + (rect.h - style.height) / 2;
    float x = rect.x;
    for (const Hint& hint : hints) {
        for (const std::string& key : hint.keys) {
            const SDL_FRect plate = {x, rect.y + (rect.h - KEY_HEIGHT) / 2, textWidth(key, style) + KEY_INSET * 2, KEY_HEIGHT};
            box(plate, BUTTON_POINTED);
            style.color = CREAM;
            textCentered(key, plate, style);
            x += plate.w + KEY_GAP;
        }
        x += TEXT_GAP - KEY_GAP;
        style.color = DIM;
        text(hint.text, x, text_top, style);
        x += textWidth(hint.text, style) + HINT_GAP;
    }
}

std::vector<SDL_FRect> choiceRects(const std::vector<std::string>& choices, const SDL_FRect& row) {
    constexpr float HEIGHT = 38, GAP = 4, LEAST_WIDTH = 48;
    std::vector<SDL_FRect> rects(choices.size());
    float right = row.x + row.w;
    for (std::size_t i = choices.size(); i-- > 0;) {
        const float width = std::max(textWidth(choices[i], BUTTON_TEXT) + BUTTON_INSET * 2, LEAST_WIDTH);
        rects[i] = {right - width, row.y + (row.h - HEIGHT) / 2, width, HEIGHT};
        right -= width + GAP;
    }
    return rects;
}

TextStyle sharpStyle(const TextLook& look) {
    return {look.size, look.size * 0.16f, 0, {look.color.red, look.color.green, look.color.blue, look.color.alpha}};
}

void MenuPainter::originalText(const DrawnText& drawn) { text(drawn.text, drawn.x, drawn.y, sharpStyle(drawn.look)); }

void MenuPainter::gameText(const DrawnText& drawn) { text(drawn.text, drawn.x, drawn.y, sharpStyle(drawn.look)); }

void MenuPainter::backdrop(const TextId& /*picture*/, float width) { box({0, 0, width, SCREEN_HEIGHT}, PLATE_DARK); }

void MenuPainter::drawList(const DrawList& list, const SDL_FRect& area) {
    const float scale = area.h / VIEW_HEIGHT;
    const auto toLayout = [&](const DrawRect& rect) {
        return DrawRect{area.x + rect.x * scale, area.y + rect.y * scale, rect.width * scale, rect.height * scale};
    };
    clipTo(area);
    for (const auto& entry : list) {
        if (const auto* const drawn_box = std::get_if<DrawnBox>(&entry)) {
            const DrawRect rect = toLayout(drawn_box->rect);
            const DrawColor& color = drawn_box->color;
            box({rect.x, rect.y, rect.width, rect.height}, {color.red, color.green, color.blue, color.alpha});
        } else if (const auto* const drawn_text = std::get_if<DrawnText>(&entry)) {
            DrawnText drawn = *drawn_text;
            drawn.x = area.x + drawn.x * scale;
            drawn.y = area.y + drawn.y * scale;
            drawn.look.size *= scale;
            if (drawn.look.font == DrawFont::SHARP) {
                text(drawn.text, drawn.x, drawn.y, sharpStyle(drawn.look));
            } else if (drawn.look.font == DrawFont::GAME) {
                gameText(drawn);
            } else {
                originalText(drawn);
            }
        } else if (const auto* const drawn_picture = std::get_if<DrawnPicture>(&entry)) {
            DrawnPicture drawn = *drawn_picture;
            drawn.rect = toLayout(drawn.rect);
            picture(drawn);
        } else if (const auto* const drawn_triangles = std::get_if<DrawnTriangles>(&entry)) {
            DrawnTriangles drawn = *drawn_triangles;
            for (DrawnCorner& corner : drawn.corners) {
                corner.x = area.x + corner.x * scale;
                corner.y = area.y + corner.y * scale;
            }
            triangles(drawn);
        } else if (const auto* const clip = std::get_if<DrawnClip>(&entry)) {
            // Never beyond the view's own part of the window.
            SDL_FRect inside = area;
            if (clip->rect) {
                const DrawRect rect = toLayout(*clip->rect);
                const SDL_FRect wanted = {rect.x, rect.y, rect.width, rect.height};
                if (!SDL_GetRectIntersectionFloat(&area, &wanted, &inside)) {
                    inside = {area.x, area.y, 0, 0};
                }
            }
            clipTo(inside);
        }
    }
    clipToAll();
}

std::vector<std::string> linesOf(const std::string& text, const TextStyle& style, float width) {
    std::vector<std::string> lines;
    std::istringstream words(text);
    for (std::string word; words >> word;) {
        if (!lines.empty() && textWidth(lines.back() + " " + word, style) <= width) {
            lines.back() += " " + word;
        } else {
            lines.push_back(word);
        }
    }
    return lines;
}

TextStyle styleThatFits(const std::string& text, float width, TextStyle style) {
    constexpr float SMALLEST = 0.75f;
    const float size = std::clamp(width / std::max(textWidth(text, style), 1.0f), SMALLEST, 1.0f);
    style.height *= size;
    style.thickness *= size;
    return style;
}

void removeLastLetter(std::string& text) {
    const char* end = text.c_str() + text.size();
    SDL_StepBackUTF8(text.c_str(), &end);
    text.resize(static_cast<std::size_t>(end - text.c_str()));
}

std::string fitText(std::string text, float width, const TextStyle& style) {
    if (textWidth(text, style) <= width) {
        return text;
    }
    while (!text.empty() && textWidth(text + "...", style) > width) {
        removeLastLetter(text);
    }
    return text + "...";
}

void ScreenPainter::box(const SDL_FRect& rect, SDL_FColor color) {
    const SDL_FRect pixels = {rect.x * m_scale, rect.y * m_scale, rect.w * m_scale, rect.h * m_scale};
    SDL_SetRenderDrawColorFloat(m_renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(m_renderer, &pixels);
}

void ScreenPainter::text(const std::string& text, float x, float y, const TextStyle& style) {
    if (style.has_outline) {
        TextStyle outline = style;
        outline.thickness += OUTLINE_WIDTH;
        outline.color = OUTLINE;
        drawText(m_renderer, text, x, y, outline, m_scale);
    }
    drawText(m_renderer, text, x, y, style, m_scale);
}

void ScreenPainter::clipTo(const SDL_FRect& rect) {
    const auto pixel = [this](float position) { return static_cast<int>(std::lround(position * m_scale)); };
    const SDL_Rect pixels = {pixel(rect.x), pixel(rect.y), pixel(rect.x + rect.w) - pixel(rect.x), pixel(rect.y + rect.h) - pixel(rect.y)};
    SDL_SetRenderClipRect(m_renderer, &pixels);
}

void ScreenPainter::triangles(const DrawnTriangles& triangles) {
    SDL_Texture* const texture = triangles.picture && m_art != nullptr ? m_art->picture(*triangles.picture) : nullptr;
    if (triangles.picture && texture == nullptr) {
        return;
    }
    std::vector<SDL_Vertex> corners;
    for (const DrawnCorner& corner : triangles.corners) {
        const DrawColor& color = corner.color;
        corners.push_back({{corner.x * m_scale, corner.y * m_scale}, {color.red, color.green, color.blue, color.alpha}, {corner.u, corner.v}});
    }
    SDL_RenderGeometry(m_renderer, texture, corners.data(), static_cast<int>(corners.size()), nullptr, 0);
}

void ScreenPainter::picture(const DrawnPicture& drawn) {
    SDL_Texture* const texture = m_art != nullptr ? m_art->picture(drawn.picture, drawn.rider) : nullptr;
    if (texture == nullptr) {
        return;
    }
    const float middle_x = (drawn.rect.x + drawn.rect.width / 2) * m_scale;
    const float middle_y = (drawn.rect.y + drawn.rect.height / 2) * m_scale;
    const float right = drawn.rect.width / 2 * m_scale;
    const float down = drawn.rect.height / 2 * m_scale;
    const float cosine = std::cos(drawn.turn);
    const float sine = std::sin(drawn.turn);
    const auto corner = [&](float x, float y, float u, float v) {
        const DrawColor& color = drawn.color;
        return SDL_Vertex{{middle_x + x * cosine - y * sine, middle_y + x * sine + y * cosine}, {color.red, color.green, color.blue, color.alpha}, {u, v}};
    };
    const SDL_Vertex corners[] = {corner(-right, -down, drawn.left, drawn.top), corner(right, -down, drawn.right, drawn.top),
                                  corner(right, down, drawn.right, drawn.bottom), corner(-right, down, drawn.left, drawn.bottom)};
    constexpr int ORDER[] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(m_renderer, texture, corners, 4, ORDER, 6);
}

void ScreenPainter::gameText(const DrawnText& drawn) {
    constexpr float SHADOW = SCREEN_HEIGHT / VIEW_HEIGHT;  // one of the original's pixels, whatever the text's size
    if (m_art == nullptr || !m_art->font().isThere()) {
        MenuPainter::gameText(drawn);
        return;
    }
    const auto draw = [&](float shift, const DrawColor& color) {
        m_art->font().draw(m_renderer, drawn.text, (drawn.x + shift) * m_scale, (drawn.y + shift) * m_scale, drawn.look.size * m_scale,
                           {color.red, color.green, color.blue, color.alpha});
    };
    tellTextWatcher(drawn.text, {drawn.x, drawn.y, m_art->font().width(drawn.text, drawn.look.size), drawn.look.size});
    if (drawn.look.has_shadow) {
        draw(SHADOW, {0, 0, 0, drawn.look.color.alpha});
    }
    draw(0, drawn.look.color);
}

void ScreenPainter::backdrop(const TextId& picture, float width) {
    MenuPainter::backdrop(picture, width);
    if (m_art != nullptr) {
        m_art->drawBackdrop(picture, width, m_scale);
    }
}

float WindowPlace::width() const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(m_window, &width, &height);
    return height > 0 ? static_cast<float>(width) * SCREEN_HEIGHT / static_cast<float>(height) : 0;
}

SDL_FPoint WindowPlace::toLayout(float mouse_x, float mouse_y) const {
    int height = 0;
    SDL_GetWindowSize(m_window, nullptr, &height);
    const float scale = height > 0 ? SCREEN_HEIGHT / static_cast<float>(height) : 0.0f;
    return {mouse_x * scale, mouse_y * scale};
}
