// The page that flies through the world, in one, two or four views.
#pragma once

#include "viewer_page.hpp"

class WorldPage : public ViewerPage {
public:
    explicit WorldPage(ViewerShared& shared);
    WorldPage(const WorldPage& other) = default;  // for another window: with the same cameras

    std::vector<ViewerRow> rows() override;
    std::string help(InputDevice device) const override;
    void draw(PageCanvas& canvas, float rows_end) override;
    void update(float seconds, const CameraPush& push, bool moves) override;
    bool pressKey(const SDL_KeyboardEvent& key) override;
    bool pressButton(SDL_GamepadButton button) override;
    bool usesLeftStick() const override { return true; }
    void click(SDL_FPoint mouse, const SDL_FRect& area) override;
    void drag(float across, float down, bool moves) override;
    void wheel(float steps) override;

    // One camera, and where it is.
    struct Eye {
        FlyCamera camera;
        int track = 0;   // jumped to last
        ShownArea area;  // that track's. Flying elsewhere doesn't change it
    };
    void goToTrack(int track);
    void split(int view_count);  // 1, 2 or 4
    const std::vector<Eye>& eyes() const { return m_eyes; }
    int chosenView() const { return m_chosen; }
    bool showsOtherAreas() const { return m_shows_other_areas; }

    static SDL_FRect viewRect(int view, int view_count, const SDL_FRect& area);

private:
    void changeDrawDistance(int direction);
    void toggleOtherAreas() { m_shows_other_areas = !m_shows_other_areas; }
    void chooseNextView() { m_chosen = (m_chosen + 1) % static_cast<int>(m_eyes.size()); }
    void drawFacts(PageCanvas& canvas);

    std::vector<Eye> m_eyes;
    int m_chosen = 0;  // the view that is steered
    bool m_has_fog = true;
    bool m_shows_other_areas = false;
    Scene m_sky;  // the fog and what is behind everything; the things are in ViewerShared::worlds
};
