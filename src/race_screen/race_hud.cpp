#include "race_hud.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include "assets/asset_names.hpp"
#include "core/lang.hpp"
#include "game/race/race.hpp"
#include "game/race/rules.hpp"
#include "menu_style.hpp"

namespace {

constexpr float MPH_PER_MPS = 2.237f;  // Bike::speedometer is in metres per second

struct Result {
    RiderId id;
    const Rider* rider;
};

// Who has finished comes first, by time; then the others as they are on the road, and last who is out.
std::vector<Result> resultsOf(const World& world) {
    std::vector<Result> results;
    for (const auto [id, rider] : world.riders) {
        results.push_back({id, &rider});
    }
    const auto rank = [](const Result& result) {
        const RacerInfo& info = result.rider->info;
        const int group = info.finished ? 0 : info.wrecked || info.busted ? 2 : 1;
        return std::pair(group, info.finished ? info.race_time : result.rider->order);
    };
    std::ranges::stable_sort(results, {}, rank);
    return results;
}

std::string resultText(const Rider& rider) {
    if (rider.info.finished) {
        return raceTimeText(rider.info.race_time);
    }
    return langText(rider.info.wrecked ? "race.hud.wrecked" : "race.results.not_finished");
}

}  // namespace

std::string raceTimeText(int hundredths) {
    return std::format("{}:{:02}.{:02}", hundredths / 6000, hundredths / 100 % 60, hundredths % 100);
}

void drawRaceHud(MenuPainter& painter, const World& world, const Rider& rider, const SDL_FRect& area) {
    const float size = std::max(area.h / SCREEN_HEIGHT, 0.6f);  // smaller in a split screen
    const float margin = 44 * size;
    const float left = area.x + margin;
    const float right = area.x + area.w - margin;
    const float top = area.y + margin;
    const float bottom = area.y + area.h - margin;
    const auto style = [&](float height) { return TextStyle{height * size, height * size * 0.16f, 0, CREAM}; };

    painter.text(std::format("{}/{}", rider.order + 1, world.riders.size()), left, top, style(52));
    const TrackKind* const track = world.content.tracks.find(world.track);
    if (track != nullptr && track->path && track->path->start != 0) {
        const int laps = lapsAfterFirst(*track->path, world.rules.mode) + 1;
        const std::string lap = langText("race.hud.lap", {{"n", std::to_string(std::min(rider.info.lap + 1, laps))}, {"all", std::to_string(laps)}});
        painter.text(lap, left, top + 78 * size, style(30));
    }

    const bool is_done = !rider.info.racing && world.race.phase != RacePhase::COUNTDOWN;
    const int time = is_done ? rider.info.race_time : static_cast<int>(world.race.time * 100);
    painter.textRight(raceTimeText(time), right, top, style(40));

    const int speed = static_cast<int>(std::max(rider.machine.speedometer, 0.0f) * MPH_PER_MPS);
    const std::string unit = langText("race.hud.mph");
    painter.textRight(unit, right, bottom - 28 * size, style(28));
    painter.textRight(std::to_string(speed), right - textWidth(unit, style(28)) - 18 * size, bottom - 72 * size, style(72));

    const float health = rider.machine.max_health > 0 ? std::clamp(rider.machine.health / rider.machine.max_health, 0.0f, 1.0f) : 0;
    const SDL_FRect bar = {left, bottom - 22 * size, 260 * size, 22 * size};
    painter.text(langText("race.hud.bike"), left, bar.y - 40 * size, style(24));
    painter.box({bar.x - 4, bar.y - 4, bar.w + 8, bar.h + 8}, OUTLINE);
    painter.box({bar.x, bar.y, bar.w * health, bar.h}, health > 0.3f ? CREAM : RED);

    if (is_done && world.race.phase == RacePhase::RACING) {
        painter.textCentered(langText(rider.info.finished ? "race.hud.finished" : "race.hud.wrecked"),
                             {area.x, area.y + area.h * 0.25f, area.w, 60 * size}, style(60));
    }
}

void drawCountdown(OverlayPainter& painter, const World& world, const Drawing& drawing, float width) {
    constexpr float UNITS_PER_ROW = SCREEN_HEIGHT / Overlay::ORIGINAL_ROWS;
    int number = 0;
    switch (countdownSign(world)) {
        case CountdownSign::THREE: number = SPRITE_COUNTDOWN_3; break;
        case CountdownSign::TWO: number = SPRITE_COUNTDOWN_2; break;
        case CountdownSign::ONE: number = SPRITE_COUNTDOWN_1; break;
        default: return;  // the original has no sign for the start itself
    }
    const TextId id = baseId(AssetKind::SPRITE, number);
    if (const Texture* const sprite = drawing.assets.sprites.find(id)) {
        const float w = static_cast<float>(sprite->width) * UNITS_PER_ROW;
        const float h = static_cast<float>(sprite->height) * UNITS_PER_ROW;
        painter.picture(drawing.uploaded.sprite(id), {(width - w) / 2, (SCREEN_HEIGHT - h) / 2, w, h});
    }
}

void drawResults(MenuPainter& painter, const World& world, std::span<const RiderId> own, float width) {
    constexpr float PANEL_WIDTH = 1000, ROW_HEIGHT = 58, INSET = 34, TOP = 200;
    constexpr std::size_t MOST_ROWS = 10;
    constexpr TextStyle TITLE = {44, 7.5f, 0, CREAM};
    const std::vector<Result> results = resultsOf(world);
    const std::size_t shown = std::min(results.size(), MOST_ROWS);
    const float left = (width - PANEL_WIDTH) / 2;
    const float height = 190 + static_cast<float>(shown) * ROW_HEIGHT;
    painter.box({left, TOP, PANEL_WIDTH, height}, {0.03f, 0.015f, 0.015f, 0.80f});
    painter.text(langText("race.results.title"), left + INSET, TOP + 30, TITLE);
    for (std::size_t i = 0; i < shown; i++) {
        const auto& [id, rider] = results[i];
        const bool is_own = std::ranges::find(own, id) != own.end();
        const float y = TOP + 110 + static_cast<float>(i) * ROW_HEIGHT;
        const TextStyle style = {27, 4.4f, 0, is_own ? CREAM : DIM};
        painter.text(std::to_string(i + 1), left + INSET, y, style);
        painter.text(fitText(rider->name, 540, style), left + INSET + 90, y, style);
        painter.textRight(resultText(*rider), left + PANEL_WIDTH - INSET, y, style);
    }
    painter.text(langText("race.results.go_on"), left + INSET, TOP + height - 50, {19, 2.8f, 0, DIM});
}
