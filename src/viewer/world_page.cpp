#include "world_page.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include "core/lang.hpp"
#include "menu/menu_style.hpp"

namespace {

constexpr int VIEW_COUNTS[] = {1, 2, 4};
constexpr const char* DRAW_DISTANCES[] = {"viewer.world.distance.original", "viewer.world.distance.further", "viewer.world.distance.no_limit"};

std::string shownOrHidden(bool is_shown) { return langText(is_shown ? "viewer.world.shown" : "viewer.world.hidden"); }

}  // namespace

WorldPage::WorldPage(ViewerShared& shared) : ViewerPage(shared), m_eyes(1) {
    m_sky.background.panorama.strips = shared.drawing.uploaded.sky;
    goToTrack(0);
}

void WorldPage::goToTrack(int number) {
    const Assets& assets = m_shared.drawing.assets;
    if (number < 0 || number >= static_cast<int>(assets.tracks.size())) {
        return;
    }
    const TrackPlace& start = assets.tracks[number].value.start;
    Eye& eye = m_eyes[m_chosen];
    eye.track = number;
    eye.camera.goTo(assets.world, start);
    eye.area = assets.world.areaAt(start.x, start.y);
}

void WorldPage::split(int view_count) {
    // New ones begin where the chosen one is.
    m_eyes.resize(view_count, Eye(m_eyes[m_chosen]));
    m_chosen = std::min(m_chosen, view_count - 1);
}

void WorldPage::changeDrawDistance(int direction) {
    // One for all windows, as it is a setting of the renderer.
    Renderer& renderer = *m_shared.drawing.renderer;
    RenderSettings settings = renderer.settings();
    constexpr int COUNT = static_cast<int>(std::size(DRAW_DISTANCES));
    settings.draw_distance = static_cast<DrawDistance>((static_cast<int>(settings.draw_distance) + direction + COUNT) % COUNT);
    renderer.setSettings(settings);
}

// --- The menu ---

std::vector<ViewerRow> WorldPage::rows() {
    const Assets& assets = m_shared.drawing.assets;
    const Eye& eye = m_eyes[m_chosen];
    const int track_count = static_cast<int>(assets.tracks.size());
    const int view_count = static_cast<int>(m_eyes.size());

    ViewerRow track = {langText("viewer.world.track"), "-", {}};
    if (track_count > 0) {
        track.value = assets.tracks[eye.track].value.title;
        track.change = [this, track_count, now = eye.track](int direction) { goToTrack((now + direction + track_count) % track_count); };
    }
    const auto change_views = [this, view_count](int direction) {
        constexpr int COUNT = static_cast<int>(std::size(VIEW_COUNTS));
        const int now = static_cast<int>(std::ranges::find(VIEW_COUNTS, view_count) - std::begin(VIEW_COUNTS));
        split(VIEW_COUNTS[(now + direction + COUNT) % COUNT]);
    };
    ViewerRow chosen = {langText("viewer.world.steered_view"), std::to_string(m_chosen + 1), {}};
    if (view_count > 1) {
        chosen.change = [this, view_count](int direction) { m_chosen = (m_chosen + direction + view_count) % view_count; };
    }
    const auto distance = static_cast<int>(m_shared.drawing.renderer->settings().draw_distance);
    return {
        std::move(track),
        {langText("viewer.world.speed"), langText("viewer.world.metres_a_second", {{"speed", std::format("{:.0f}", FlyCamera::SPEEDS[eye.camera.speed])}}),
         [this](int direction) { m_eyes[m_chosen].camera.changeSpeed(direction); }},
        {langText("viewer.world.views"), std::to_string(view_count), change_views},
        std::move(chosen),
        {langText("viewer.world.distance"), langText(DRAW_DISTANCES[distance]), [this](int direction) { changeDrawDistance(direction); }},
        {langText("viewer.world.fog"), shownOrHidden(m_has_fog), [this](int) { m_has_fog = !m_has_fog; }},
        {langText("viewer.world.other_areas"), shownOrHidden(m_shows_other_areas), [this](int) { toggleOtherAreas(); }},
        {langText("viewer.world.new_window"), "", [this](int) { wants_window = true; }, false},
        {langText("viewer.world.close_window"), "", [this](int) { wants_close = true; }, false},
    };
}

std::string WorldPage::help(InputDevice device) const {
    switch (device) {
        case InputDevice::MOUSE: return langText("viewer.world.help.mouse");
        case InputDevice::KEYBOARD: return langText("viewer.world.help.keyboard");
        case InputDevice::GAMEPAD: break;
    }
    return langText("viewer.world.help.gamepad");
}

// --- Input ---

bool WorldPage::pressKey(const SDL_KeyboardEvent& key) {
    if ((key.mod & SDL_KMOD_CTRL) != 0) {
        return false;
    }
    switch (key.key) {
        case SDLK_1: split(1); return true;
        case SDLK_2: split(2); return true;
        case SDLK_4: split(4); return true;
        case SDLK_V: chooseNextView(); return true;
        case SDLK_G: changeDrawDistance(1); return true;
        case SDLK_F: m_has_fog = !m_has_fog; return true;
        case SDLK_O: toggleOtherAreas(); return true;
        default: return false;
    }
}

bool WorldPage::pressButton(SDL_GamepadButton button) {
    if (button == SDL_GAMEPAD_BUTTON_NORTH) {
        chooseNextView();
        return true;
    }
    if (button == SDL_GAMEPAD_BUTTON_WEST) {
        toggleOtherAreas();
        return true;
    }
    return false;
}

void WorldPage::update(float seconds, const CameraPush& push, bool) { m_eyes[m_chosen].camera.update(seconds, push); }

SDL_FRect WorldPage::viewRect(int view, int view_count, const SDL_FRect& area) {
    const int columns = view_count == 4 ? 2 : 1;  // two are one above the other, as on the N64
    const int rows = view_count == 1 ? 1 : 2;
    const float width = area.w / static_cast<float>(columns);
    const float height = area.h / static_cast<float>(rows);
    return {area.x + static_cast<float>(view % columns) * width, area.y + static_cast<float>(view / columns) * height, width, height};
}

void WorldPage::click(SDL_FPoint mouse, const SDL_FRect& area) {
    const int count = static_cast<int>(m_eyes.size());
    for (int view = 0; view < count; view++) {
        if (isIn(viewRect(view, count, area), mouse)) {
            m_chosen = view;
        }
    }
}

// The world follows the hand.
void WorldPage::drag(float across, float down, bool) {
    constexpr float TURN = 1.6f;  // radians for the height of the page
    m_eyes[m_chosen].camera.turnBy(across * TURN, down * TURN);
}

void WorldPage::wheel(float steps) { m_eyes[m_chosen].camera.changeSpeed(steps > 0 ? 1 : -1); }

// --- Drawing ---

void WorldPage::draw(PageCanvas& canvas, float) {
    m_sky.fog.is_on = m_has_fog;
    m_sky.seconds = m_shared.seconds;
    const int count = static_cast<int>(m_eyes.size());
    for (int number = 0; number < count; number++) {
        const Eye& eye = m_eyes[number];
        const SDL_FRect rect = viewRect(number, count, canvas.area);
        View view;
        view.scene = &m_sky;
        view.only_here = &m_shared.world(m_shows_other_areas ? std::nullopt : eye.area);
        view.camera = eye.camera.look();
        placeView(view, rect, canvas.size);
        canvas.views.push_back(view);
        if (count > 1) {
            addFrame(canvas.overlay, rect, number == m_chosen ? RED : OUTLINE);
        }
    }
    drawFacts(canvas);
}

void WorldPage::drawFacts(PageCanvas& canvas) {
    const RenderStats& stats = m_shared.drawing.renderer->stats();
    double card_ms = 0;
    for (const RenderStats::Pass& pass : stats.passes) {
        card_ms += pass.gpu_ms;
    }
    const Vec3d& eye = m_eyes[m_chosen].camera.eye;
    const std::string lines[] = {
        langText("viewer.world.time", {{"all", std::format("{:.1f}", m_shared.frame_ms)},
                                       {"processor", std::format("{:.1f}", stats.cpu_ms)},
                                       {"card", std::format("{:.1f}", card_ms)}}),
        langText("viewer.world.drawn", {{"things", std::to_string(stats.instances_drawn)}, {"triangles", std::to_string(stats.triangles_drawn)}}),
        langText("viewer.world.position", {{"x", std::format("{:.0f}", eye.x)}, {"y", std::format("{:.0f}", eye.y)}, {"z", std::format("{:.0f}", eye.z)}}),
    };
    float y = 6;
    for (const std::string& line : lines) {
        m_shared.text.add(canvas.overlay, m_shared.text.small, line, canvas.area.x + 8, y, CREAM, canvas.area.w - 16);
        y += LINE_HEIGHT;
    }
}
