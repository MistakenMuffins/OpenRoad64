// Pictures and letters for the launcher's menus, drawn with SDL: the original's from the player's ROM, or the new ones of
// Settings::graphics_style. Everything is asked for by name, and a name without a new picture gives the original's.
//
// art/new_graphics.json says what the new graphics are, with files from the art folder. Places are in the units of a menu:
// 240 high, and 0 to 320 across the middle of the window.
//
//     "pictures": { "base:sprite_arena_1": "Menu/arena_1.png" }           takes the place of one picture, at its size
//     "backdrops": { "base:sprite_thrash_backdrop": {
//         "layers": [ { "file": "Menu/sign.png" },                        as high as the window, from the middle
//                     { "file": "Menu/frame.png", "squeeze": true },      narrower in a narrow window, so that all is seen
//                     { "file": "Menu/logo.png", "place": [84, 14, 160, 56] } ],
//         "heading": [x, y, width, height], "hints": [...],               where the words go
//         "marks_selected": true } }                                      a dark box behind the selected row
#pragma once
#include <SDL3/SDL.h>

#include <future>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "assets/texture.hpp"
#include "core/text_id.hpp"
#include "game_font.hpp"
#include "menu_models.hpp"
#include "menu_painter.hpp"
#include "settings/settings.hpp"

struct BackdropPlaces {
    std::optional<DrawRect> heading, hints;
    bool marks_selected = false;
};

class MenuArt : public ScreenKnowledge {
public:
    MenuArt(std::string folder, const Settings& settings);  // the settings have to stay
    ~MenuArt() { dropRenderer(); }
    MenuArt(const MenuArt&) = delete;
    MenuArt& operator=(const MenuArt&) = delete;

    void takePictures(Assets assets, const Content& content);  // the ROM's
    void useRenderer(SDL_Renderer* renderer) { m_renderer = renderer; }
    void dropRenderer();  // before it is destroyed

    // --- What a script may ask ---
    float textWidth(const std::string& text, const TextLook& look) const override;
    float fontSize(DrawFont font) const override;
    bool hasPictures() const override { return m_sprites.size() > 0; }
    std::optional<Size> pictureSize(const TextId& picture) const override;  // the original's, for a new one too

    // --- For the painter ---
    GameFont& font() { return m_font; }
    // Null if there is none. `rider` sits on it if it is a bike; see DrawnPicture.
    SDL_Texture* picture(const TextId& id, int rider = 0);
    void drawBackdrop(const TextId& id, float width, float scale);  // layout units, and pixels for each of them
    BackdropPlaces places(const TextId& id, float width) const;

private:
    struct Layer {
        std::string file;
        std::optional<DrawRect> place;
        bool is_squeezed = false;
    };
    struct NewBackdrop {
        std::vector<Layer> layers;
        BackdropPlaces places;
    };
    bool isNew() const { return static_cast<GraphicsStyle>(m_settings.graphics_style) == GraphicsStyle::NEW; }
    const NewBackdrop* newBackdrop(const TextId& id) const;
    void readNewGraphics();
    void loadAhead(const std::string& file);
    SDL_Texture* file(const std::string& name);
    SDL_Texture* original(const TextId& id);
    SDL_Texture* model(const TextId& id, int rider);
    void drawOriginalBackdrop(const TextId& id, float width, float scale);
    void drawNewBackdrop(const NewBackdrop& backdrop, float width, float scale);

    std::string m_folder;
    const Settings& m_settings;
    SDL_Renderer* m_renderer = nullptr;
    GameFont m_font;
    ContentList<Texture> m_sprites;
    MenuModels m_models;
    SDL_Texture* m_model = nullptr;  // the last one drawn
    std::map<TextId, std::string> m_new_pictures;
    std::map<TextId, NewBackdrop> m_new_backdrops;
    std::set<std::string> m_missing;  // files that can't be used; told once
    std::map<std::string, std::future<SDL_Surface*>> m_loading;  // large files are read beside the program
    std::map<std::string, SDL_Texture*> m_files;
    std::map<TextId, SDL_Texture*> m_originals;
};
