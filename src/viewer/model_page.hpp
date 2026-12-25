// The page with one model, texture or sprite at a time, and its name.
#pragma once

#include "rider_preview.hpp"
#include "viewer_page.hpp"

class ModelPage : public ViewerPage {
public:
    explicit ModelPage(ViewerShared& shared);

    std::vector<ViewerRow> rows() override;
    std::string help(InputDevice device) const override;
    void draw(PageCanvas& canvas, float rows_end) override;
    void update(float seconds, const CameraPush& push, bool moves) override;
    bool pressKey(const SDL_KeyboardEvent& key) override;
    bool pressButton(SDL_GamepadButton button) override;
    void click(SDL_FPoint, const SDL_FRect&) override {}
    void drag(float across, float down, bool moves) override;
    void wheel(float steps) override;
    void pointInMenu(SDL_FPoint mouse, float rows_end, float page_height) override;
    void clickInMenu() override;
    void wheelInMenu(int steps) override { step(steps); }

    void step(int count);                  // through what the filter shows, round the end
    void show(AssetKind kind, int number);  // or the nearest one that the filter shows
    // Null if the filter leaves nothing.
    const ListedAsset* shown() const;
    const RiderPreview& preview() const { return m_preview; }
    int shownCount() const { return static_cast<int>(m_found.size()); }

    static SDL_FRect listRect(int line, float rows_end);

private:
    void applyFilter();
    void startSearch();
    void startNumber(const std::string& first_digit);
    void startRename();
    void confirmName();
    void undoName();
    void tellChange(const NameChange& change, const char* done_key);
    const Model* shownModel() const;
    bool isPerson(const Model& model) const;
    AnimNumber shownAnimation() const;
    ModelNumber shownModelNumber() const;
    void addPreviewRows(std::vector<ViewerRow>& rows);
    int listStart(int lines) const;
    void drawModel(PageCanvas& canvas, const Model& model, const SDL_FRect& place);
    void drawTexture(PageCanvas& canvas, const Texture* texture, TextureId id, const SDL_FRect& place);
    void drawFacts(PageCanvas& canvas);
    void drawList(PageCanvas& canvas, float rows_end);

    AssetFilter m_filter;
    std::vector<int> m_found;  // the numbers that the filter shows
    int m_place = 0;           // in m_found
    int m_pointed = -1;        // the line of the list under the mouse
    int m_list_start = 0;      // and what it began with then
    int m_level = Instance::BY_DISTANCE;
    int m_skin = 0;
    OrbitCamera m_camera;
    Scene m_scene;
    RiderPreview m_preview;
};
