#include "menu_painter.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "menu_style.hpp"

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

void MenuPainter::highlight(const SDL_FRect& rect) {
    box(rect, {RED.r, RED.g, RED.b, 0.24f});
    box({rect.x, rect.y, 8.0f, rect.h}, RED);
}

TextStyle sharpStyle(const TextLook& look) {
    return {look.size, look.size * 0.16f, 0, {look.color.red, look.color.green, look.color.blue, look.color.alpha}};
}

void MenuPainter::originalText(const DrawnText& drawn) { text(drawn.text, drawn.x, drawn.y, sharpStyle(drawn.look)); }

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

std::string fitText(std::string text, float width, const TextStyle& style) {
    if (textWidth(text, style) <= width) {
        return text;
    }
    while (!text.empty() && textWidth(text + "...", style) > width) {
        const char* end = text.c_str() + text.size();
        SDL_StepBackUTF8(text.c_str(), &end);  // a letter can be several bytes
        text.resize(end - text.c_str());
    }
    return text + "...";
}

void ScreenPainter::box(const SDL_FRect& rect, SDL_FColor color) {
    const SDL_FRect pixels = {rect.x * m_scale, rect.y * m_scale, rect.w * m_scale, rect.h * m_scale};
    SDL_SetRenderDrawColorFloat(m_renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(m_renderer, &pixels);
}

void ScreenPainter::text(const std::string& text, float x, float y, const TextStyle& style) {
    TextStyle outline = style;
    outline.thickness += OUTLINE_WIDTH;
    outline.color = OUTLINE;
    drawText(m_renderer, text, x, y, outline, m_scale);
    drawText(m_renderer, text, x, y, style, m_scale);
}

void ScreenPainter::clipTo(const SDL_FRect& rect) {
    const auto pixel = [this](float position) { return static_cast<int>(std::lround(position * m_scale)); };
    const SDL_Rect pixels = {pixel(rect.x), pixel(rect.y), pixel(rect.x + rect.w) - pixel(rect.x), pixel(rect.y + rect.h) - pixel(rect.y)};
    SDL_SetRenderClipRect(m_renderer, &pixels);
}

void ScreenPainter::triangles(const DrawnTriangles& triangles) {
    if (triangles.picture) {
        return;  // it comes from the ROM
    }
    std::vector<SDL_Vertex> corners;
    for (const DrawnCorner& corner : triangles.corners) {
        const DrawColor& color = corner.color;
        corners.push_back({{corner.x * m_scale, corner.y * m_scale}, {color.red, color.green, color.blue, color.alpha}, {}});
    }
    SDL_RenderGeometry(m_renderer, nullptr, corners.data(), static_cast<int>(corners.size()), nullptr, 0);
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
