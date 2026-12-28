#include "menu_art.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <utility>

#include "assets/asset_names.hpp"
#include "assets/new_pictures.hpp"
#include "core/json.hpp"
#include "debug/log.hpp"
#include "menu_style.hpp"

namespace {

constexpr float PAGE = 320;  // units of the original's screen, in the middle of a wider window
constexpr float NEW_WIDTH = VIEW_HEIGHT * 16 / 9;  // of the new pictures, which are 3840x2160
constexpr float UNIT = SCREEN_HEIGHT / VIEW_HEIGHT;

// The original has its words painted into its pictures. They are taken out, as ours come from the language files.
enum class Letters { NONE, YELLOW, BLACK };
struct PaintedWords {
    SpriteNumber sprite;
    Letters letters;
    SDL_Rect area;  // where they are looked for
};
constexpr PaintedWords PAINTED[] = {
    {SPRITE_MAIN_MENU, Letters::BLACK, {118, 86, 120, 100}},
    {SPRITE_MULTIPLAYER_BACKDROP, Letters::YELLOW, {140, 12, 160, 44}},
    {SPRITE_OPTIONS_BACKDROP, Letters::YELLOW, {140, 12, 160, 44}},
    {SPRITE_THRASH_BACKDROP, Letters::YELLOW, {140, 12, 160, 44}},
    {SPRITE_BIG_GAME_HEADING, Letters::YELLOW, {24, 9, 116, 33}},
    {SPRITE_BIKE_SHOP_HEADING, Letters::YELLOW, {24, 9, 116, 33}},
};

struct OriginalBackdrop {
    SpriteNumber sprite;
    float strip;             // so much of its edges goes on, mirrored, beside it in a wider window
    BackdropPlaces places;
    std::optional<SpriteNumber> heading = {};  // painted over it, in the middle of HEADING_MIDDLE
};
constexpr SDL_FPoint HEADING_MIDDLE = {227.5f, 37};
constexpr DrawRect HINTS = {208, 203, 88, 23};
const OriginalBackdrop BACKDROPS[] = {
    {SPRITE_MAIN_MENU, 53, {}},
    {SPRITE_MULTIPLAYER_BACKDROP, 18, {DrawRect{149, 22, 141, 26}, HINTS}},
    {SPRITE_OPTIONS_BACKDROP, 18, {DrawRect{168, 22, 128, 26}, HINTS}},
    {SPRITE_THRASH_BACKDROP, 18, {DrawRect{166, 22, 127, 26}, HINTS}},
    {SPRITE_BIG_GAME_BACKDROP, 18, {DrawRect{166, 22, 127, 26}, HINTS}, SPRITE_BIG_GAME_HEADING},
};

const OriginalBackdrop* originalBackdrop(const TextId& id) {
    const auto found = std::ranges::find_if(BACKDROPS, [&id](const OriginalBackdrop& backdrop) { return baseId(backdrop.sprite) == id; });
    return found != std::end(BACKDROPS) ? found : nullptr;
}

// Fills what `is_hole` marks with the colours around it.
void fillHoles(Texture& picture, const std::vector<bool>& is_hole) {
    constexpr int ROUNDS = 400;
    const int width = picture.width;
    const auto count = static_cast<std::size_t>(width) * static_cast<std::size_t>(picture.height);
    std::vector<float> colors(3 * count);
    float sum[3] = {};
    std::vector<std::size_t> holes;
    for (std::size_t i = 0; i < count; i++) {
        if (is_hole[i]) {
            holes.push_back(i);
        }
        for (std::size_t c = 0; c < 3; c++) {
            colors[3 * i + c] = picture.pixels[4 * i + c];
            sum[c] += is_hole[i] ? 0 : colors[3 * i + c];
        }
    }
    if (holes.empty() || holes.size() == count) {
        return;
    }
    for (const std::size_t i : holes) {
        for (std::size_t c = 0; c < 3; c++) {
            colors[3 * i + c] = sum[c] / static_cast<float>(count - holes.size());
        }
    }
    for (int round = 0; round < ROUNDS; round++) {
        for (const std::size_t i : holes) {
            const int x = static_cast<int>(i) % width;
            const int y = static_cast<int>(i) / width;
            const std::size_t beside[] = {x > 0 ? i - 1 : i, x + 1 < width ? i + 1 : i, y > 0 ? i - static_cast<std::size_t>(width) : i,
                                          y + 1 < picture.height ? i + static_cast<std::size_t>(width) : i};
            for (std::size_t c = 0; c < 3; c++) {
                float total = 0;
                for (const std::size_t other : beside) {
                    total += colors[3 * other + c];
                }
                colors[3 * i + c] = total / 4;
            }
        }
    }
    for (const std::size_t i : holes) {
        for (std::size_t c = 0; c < 3; c++) {
            picture.pixels[4 * i + c] = static_cast<std::uint8_t>(std::clamp(std::lround(colors[3 * i + c]), 0L, 255L));
        }
    }
}

void takeWordsOut(Texture& picture, const PaintedWords& words) {
    constexpr int AROUND = 2;  // pixels, as the letters' edges are mixed with what is behind them
    const auto at = [&picture](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(x); };
    std::vector<bool> is_hole(static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height));
    const int right = std::min(words.area.x + words.area.w, picture.width);
    const int bottom = std::min(words.area.y + words.area.h, picture.height);
    for (int y = words.area.y; y < bottom; y++) {
        for (int x = words.area.x; x < right; x++) {
            const std::uint8_t* const pixel = &picture.pixels[4 * at(x, y)];
            const bool is_yellow = pixel[0] > 120 && pixel[1] > 100 && pixel[0] - pixel[2] > 35;
            const bool is_black = std::max({pixel[0], pixel[1], pixel[2]}) < 95;
            if (words.letters == Letters::YELLOW ? !is_yellow : !is_black) {
                continue;
            }
            for (int near_y = std::max(y - AROUND, 0); near_y <= std::min(y + AROUND, picture.height - 1); near_y++) {
                for (int near_x = std::max(x - AROUND, 0); near_x <= std::min(x + AROUND, picture.width - 1); near_x++) {
                    is_hole[at(near_x, near_y)] = true;
                }
            }
        }
    }
    fillHoles(picture, is_hole);
}

SDL_Surface* loadSurface(const std::string& path) {
    SDL_Surface* const loaded = SDL_LoadPNG(path.c_str());
    SDL_Surface* picture = loaded != nullptr ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(loaded);
    // Or the white that Photoshop leaves under see-through parts shows round the edges.
    if (picture != nullptr && !SDL_PremultiplySurfaceAlpha(picture, false)) {
        SDL_DestroySurface(picture);
        picture = nullptr;
    }
    return picture;
}

std::optional<DrawRect> readRect(const Json* json) {
    const Json::List* const list = json != nullptr ? json->as<Json::List>() : nullptr;
    if (list == nullptr || list->size() != 4) {
        return std::nullopt;
    }
    float numbers[4] = {};
    for (std::size_t i = 0; i < 4; i++) {
        const double* const number = (*list)[i].as<double>();
        numbers[i] = number != nullptr ? static_cast<float>(*number) : 0;
    }
    return DrawRect{numbers[0], numbers[1], numbers[2], numbers[3]};
}

bool isTrue(const Json* json) {
    const bool* const value = json != nullptr ? json->as<bool>() : nullptr;
    return value != nullptr && *value;
}

// How much narrower than the new pictures the window is.
float squeeze(float width) { return std::min(width / UNIT / NEW_WIDTH, 1.0f); }

DrawRect squeezed(const DrawRect& rect, float by) { return {PAGE / 2 + (rect.x - PAGE / 2) * by, rect.y, rect.width * by, rect.height}; }

}  // namespace

MenuArt::MenuArt(std::string folder, const Settings& settings) : m_folder(std::move(folder)), m_settings(settings), m_font(m_folder + "/fonts") { readNewGraphics(); }

void MenuArt::readNewGraphics() {
    const std::filesystem::path folder(std::u8string(m_folder.begin(), m_folder.end()));
    m_new_pictures = hudPictures(folder);
    const std::optional<Json> json = ::readNewGraphics(folder);
    if (!json) {
        return;
    }
    m_new_pictures.merge(newPictures(*json));
    const Json* const found = json->find("backdrops");
    const Json::Object* const entries = found != nullptr ? found->as<Json::Object>() : nullptr;
    for (std::size_t entry = 0; entries != nullptr && entry < entries->size(); entry++) {
        const auto& [name, value] = (*entries)[entry];
        const std::optional<TextId> id = TextId::parse(name);
        if (!id) {
            LOG_WARNING("menu", "art/new_graphics.json: '{}' is no name of a picture", name);
            continue;
        }
        NewBackdrop backdrop;
        backdrop.places = {readRect(value.find("heading")), readRect(value.find("hints")), isTrue(value.find("marks_selected"))};
        const Json* const layers = value.find("layers");
        const Json::List* const list = layers != nullptr ? layers->as<Json::List>() : nullptr;
        for (std::size_t i = 0; list != nullptr && i < list->size(); i++) {
            const Json& layer = (*list)[i];
            backdrop.layers.push_back({artFileName(layer.find("file")), readRect(layer.find("place")), isTrue(layer.find("squeeze"))});
        }
        m_new_backdrops[*id] = std::move(backdrop);
    }
}

void MenuArt::takePictures(Assets assets, const Content& content) {
    SDL_Renderer* const renderer = m_renderer;
    dropRenderer();
    m_renderer = renderer;
    m_models.take(assets, content);
    m_sprites = std::move(assets.sprites);
    for (const PaintedWords& words : PAINTED) {
        if (Texture* const picture = m_sprites.find(baseId(words.sprite)); picture != nullptr && picture->pixels.size() >= picture->frameBytes()) {
            takeWordsOut(*picture, words);
        }
    }
}

void MenuArt::dropRenderer() {
    m_font.dropPictures();
    for (auto& [name, loading] : m_loading) {
        SDL_DestroySurface(loading.get());
    }
    for (const auto& [name, texture] : m_files) {
        SDL_DestroyTexture(texture);
    }
    for (const auto& [id, texture] : m_originals) {
        SDL_DestroyTexture(texture);
    }
    SDL_DestroyTexture(m_model);
    m_model = nullptr;
    m_loading.clear();
    m_files.clear();
    m_originals.clear();
    m_renderer = nullptr;
}

// --- What a script may ask ---

float MenuArt::textWidth(const std::string& text, const TextLook& look) const {
    return look.font == DrawFont::GAME && m_font.isThere() ? m_font.width(text, look.size) : ScreenKnowledge::textWidth(text, look);
}

float MenuArt::fontSize(DrawFont font) const {
    constexpr float LARGE = 18;  // about as high as the original's large letters
    return font == DrawFont::GAME ? LARGE : ScreenKnowledge::fontSize(font);
}

std::optional<DrawKnowledge::Size> MenuArt::pictureSize(const TextId& id) const {
    if (m_models.has(id)) {
        return Size{m_models.unitsOf(id), m_models.unitsOf(id)};
    }
    const Texture* const found = m_sprites.find(id);
    return found != nullptr ? std::optional(Size{static_cast<float>(found->width), static_cast<float>(found->height)}) : std::nullopt;
}

// --- Pictures ---

void MenuArt::loadAhead(const std::string& name) {
    if (!m_files.contains(name) && !m_loading.contains(name) && !m_missing.contains(name)) {
        m_loading.emplace(name, std::async(std::launch::async, loadSurface, m_folder + "/" + name));
    }
}

// Null if it isn't there: then the original's picture is shown.
SDL_Texture* MenuArt::file(const std::string& name) {
    if (const auto found = m_files.find(name); found != m_files.end()) {
        return found->second;
    }
    if (m_missing.contains(name)) {
        return nullptr;
    }
    loadAhead(name);
    SDL_Surface* const surface = m_loading.at(name).get();
    m_loading.erase(name);
    SDL_Texture* const texture = surface != nullptr ? SDL_CreateTextureFromSurface(m_renderer, surface) : nullptr;
    SDL_DestroySurface(surface);
    if (texture == nullptr) {
        LOG_WARNING("menu", "couldn't use art/{}", name);
        m_missing.insert(name);
        return nullptr;
    }
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    m_files.emplace(name, texture);
    return texture;
}

SDL_Texture* MenuArt::original(const TextId& id) {
    if (const auto found = m_originals.find(id); found != m_originals.end()) {
        return found->second;
    }
    const Texture* const sprite = m_sprites.find(id);
    if (sprite == nullptr || sprite->width <= 0 || sprite->height <= 0 || sprite->pixels.size() < sprite->frameBytes()) {
        return nullptr;
    }
    SDL_Texture* const texture = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, sprite->width, sprite->height);
    if (texture != nullptr) {
        SDL_UpdateTexture(texture, nullptr, sprite->pixels.data(), 4 * sprite->width);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    }
    m_originals.emplace(id, texture);
    return texture;
}

// Drawn anew each time, as it turns.
SDL_Texture* MenuArt::model(const TextId& id, int rider) {
    constexpr double SECOND = 1e9;
    const ModelPicture& picture = m_models.draw(id, rider, static_cast<double>(SDL_GetTicksNS()) / SECOND);
    if (m_model != nullptr && m_model->w != picture.size()) {
        SDL_DestroyTexture(m_model);
        m_model = nullptr;
    }
    if (m_model == nullptr) {
        m_model = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, picture.size(), picture.size());
        SDL_SetTextureBlendMode(m_model, SDL_BLENDMODE_BLEND);
    }
    SDL_UpdateTexture(m_model, nullptr, picture.pixels().data(), 4 * picture.size());
    return m_model;
}

SDL_Texture* MenuArt::picture(const TextId& id, int rider) {
    if (m_models.has(id)) {
        return model(id, rider);
    }
    if (const auto found = m_new_pictures.find(id); isNew() && found != m_new_pictures.end()) {
        if (SDL_Texture* const texture = file(found->second)) {
            return texture;
        }
    }
    return original(id);
}

// --- Backdrops ---

// Nothing if one of its files is missing: half of a new one would be worse than the original's.
const MenuArt::NewBackdrop* MenuArt::newBackdrop(const TextId& id) const {
    const auto found = m_new_backdrops.find(id);
    if (!isNew() || found == m_new_backdrops.end() || found->second.layers.empty() ||
        std::ranges::any_of(found->second.layers, [this](const Layer& layer) { return m_missing.contains(layer.file); })) {
        return nullptr;
    }
    return &found->second;
}

BackdropPlaces MenuArt::places(const TextId& id, float width) const {
    if (const NewBackdrop* const backdrop = newBackdrop(id)) {
        BackdropPlaces places = backdrop->places;
        for (std::optional<DrawRect>* const rect : {&places.heading, &places.hints}) {
            if (*rect) {
                *rect = squeezed(**rect, squeeze(width));
            }
        }
        return places;
    }
    const OriginalBackdrop* const backdrop = originalBackdrop(id);
    return backdrop != nullptr ? backdrop->places : BackdropPlaces{DrawRect{166, 22, 127, 26}, HINTS};
}

void MenuArt::drawBackdrop(const TextId& id, float width, float scale) {
    if (const NewBackdrop* const backdrop = newBackdrop(id)) {
        for (const Layer& layer : backdrop->layers) {
            loadAhead(layer.file);
        }
        if (std::ranges::all_of(backdrop->layers, [this](const Layer& layer) { return file(layer.file) != nullptr; })) {
            drawNewBackdrop(*backdrop, width, scale);
            return;
        }
    }
    drawOriginalBackdrop(id, width, scale);
}

void MenuArt::drawNewBackdrop(const NewBackdrop& backdrop, float width, float scale) {
    const float unit = UNIT * scale;
    const float middle = width * scale / 2;
    for (const Layer& layer : backdrop.layers) {
        DrawRect place = layer.place.value_or(DrawRect{PAGE / 2 - NEW_WIDTH / 2, 0, NEW_WIDTH, VIEW_HEIGHT});
        if (layer.is_squeezed) {
            place = squeezed(place, squeeze(width));
        } else if (!layer.place && width / UNIT > NEW_WIDTH) {
            place = {PAGE / 2 - width / UNIT / 2, 0, width / UNIT, VIEW_HEIGHT};  // a very wide window is filled all the same
        }
        const SDL_FRect pixels = {middle + (place.x - PAGE / 2) * unit, place.y * unit, place.width * unit, place.height * unit};
        SDL_RenderTexture(m_renderer, file(layer.file), nullptr, &pixels);
    }
}

void MenuArt::drawOriginalBackdrop(const TextId& id, float width, float scale) {
    SDL_Texture* const texture = original(id);
    if (texture == nullptr) {
        return;
    }
    const float unit = UNIT * scale;
    const float left = (width / UNIT - PAGE) / 2;
    const OriginalBackdrop* const known = originalBackdrop(id);
    if (known != nullptr && left > 0) {
        const float strip = known->strip;
        for (int i = 0; static_cast<float>(i) * strip < left; i++) {
            const auto number = static_cast<float>(i);
            const SDL_FlipMode flip = i % 2 == 0 ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE;
            const SDL_FRect left_edge = {0, 0, strip, VIEW_HEIGHT};
            const SDL_FRect right_edge = {PAGE - strip, 0, strip, VIEW_HEIGHT};
            const SDL_FRect left_place = {(left - (number + 1) * strip) * unit, 0, strip * unit, VIEW_HEIGHT * unit};
            const SDL_FRect right_place = {(left + PAGE + number * strip) * unit, 0, strip * unit, VIEW_HEIGHT * unit};
            SDL_RenderTextureRotated(m_renderer, texture, &left_edge, &left_place, 0, nullptr, flip);
            SDL_RenderTextureRotated(m_renderer, texture, &right_edge, &right_place, 0, nullptr, flip);
        }
    }
    const SDL_FRect place = {left * unit, 0, PAGE * unit, VIEW_HEIGHT * unit};
    SDL_RenderTexture(m_renderer, texture, nullptr, &place);
    if (known != nullptr && known->heading) {
        if (SDL_Texture* const heading = original(baseId(*known->heading))) {
            const auto heading_width = static_cast<float>(heading->w);
            const auto heading_height = static_cast<float>(heading->h);
            const SDL_FRect over = {(left + HEADING_MIDDLE.x - heading_width / 2) * unit, (HEADING_MIDDLE.y - heading_height / 2) * unit, heading_width * unit,
                                    heading_height * unit};
            SDL_RenderTexture(m_renderer, heading, nullptr, &over);
        }
    }
}
