// What lies over the picture of a race. In plain text for now: the original's own speedometer and signs come later.
#pragma once

#include <span>

#include "drawing.hpp"
#include "game/world.hpp"
#include "overlay_painter.hpp"

// Speed, place, lap, time and the bike's health, in one player's part of the window.
void drawRaceHud(MenuPainter& painter, const World& world, const Rider& rider, const SDL_FRect& area);

// 3, 2, 1, as large as in the original and in the middle of the whole window.
void drawCountdown(OverlayPainter& painter, const World& world, const Drawing& drawing, float width);

// Everybody's place and time. `own` are the riders of this PC.
void drawResults(MenuPainter& painter, const World& world, std::span<const RiderId> own, float width);

std::string raceTimeText(int hundredths);  // "1:23.45"
