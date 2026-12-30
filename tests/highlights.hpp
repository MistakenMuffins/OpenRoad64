// What is highlighted in a menu, by name: "row 3", "box 0", "tab 2" and so on. Found in what the menu really draws.
#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include "menu/menu_style.hpp"
#include "menu/script_menu.hpp"
#include "menu/settings_menu.hpp"

class BoxRecorder : public MenuPainter {
public:
    struct Box {
        SDL_FRect rect;
        SDL_FColor color;
    };
    std::vector<Box> boxes;

    void box(const SDL_FRect& rect, SDL_FColor color) override { boxes.push_back({rect, color}); }
    void text(const std::string&, float, float, const TextStyle&) override {}
    void clipTo(const SDL_FRect&) override {}
    void clipToAll() override {}
    void triangles(const DrawnTriangles&) override {}

    bool has(const SDL_FRect& rect, const SDL_FColor& color) const {
        return std::ranges::any_of(boxes, [&](const Box& drawn) { return SDL_RectsEqualFloat(&drawn.rect, &rect) && isSame(drawn.color, color); });
    }
    static bool isSame(const SDL_FColor& a, const SDL_FColor& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }
};

inline std::vector<std::string> highlightsOf(SettingsMenu& menu) {
    BoxRecorder drawn;
    menu.draw(drawn);
    std::vector<std::string> found;
    const auto look = [&](const std::string& name, const SDL_FRect& rect, const SDL_FColor& color) {
        if (drawn.has(rect, color)) {
            found.push_back(name);
        }
    };
    for (int tab = 0; tab < TAB_COUNT; tab++) {
        const SDL_FRect rect = menu.tabRect(tab);
        look("tab " + std::to_string(tab), {rect.x, rect.y, 8, rect.h}, CREAM);
    }
    for (int row = 0; row < 60; row++) {
        look("row " + std::to_string(row), menu.rowRect(row), ROW_IN_USE);
    }
    for (int player = 0; player < MAX_SCREEN_PLAYERS; player++) {
        look("player " + std::to_string(player), menu.playerTabs().tabRect(player), ROW_IN_USE);
        look("cross " + std::to_string(player), menu.playerTabs().crossRect(player), RED);
    }
    look("close", menu.closeRect(), RED);
    look("add", menu.playerTabs().addRect(), CREAM);
    look("back", menu.backRect(), CREAM);
    const SDL_FRect bar = menu.scrollBarRect();
    if (std::ranges::any_of(drawn.boxes, [&](const BoxRecorder::Box& box) { return box.rect.x == bar.x && box.rect.w == bar.w && BoxRecorder::isSame(box.color, CREAM); })) {
        found.push_back("scroll bar");
    }
    return found;
}

inline std::vector<std::string> highlightsOf(ScriptMenu& page) {
    BoxRecorder drawn;
    page.draw(drawn);
    const SDL_FColor color = {RED.r, RED.g, RED.b, 0.24f};
    std::vector<std::string> found;
    for (int row = 0; row < static_cast<int>(page.rows().size()); row++) {
        const SDL_FRect rect = page.rowRect(row);
        const SDL_FRect narrower = {rect.x, rect.y, rect.w - MENU_SCROLL_BAR_WIDTH, rect.h};
        if (drawn.has(rect, color) || drawn.has(narrower, color)) {
            found.push_back("row " + std::to_string(row));
        }
    }
    if (drawn.has(page.closeRect(), color)) {
        found.push_back("close");
    }
    return found;
}
