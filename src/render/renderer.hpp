// Draws scenes with Vulkan, into any number of windows and into pictures without a window.
//
//     RendererStart start = Renderer::create({});
//     if (!start.renderer) { show langText(start.problem_key, ...); }
//     const WindowId window = renderer.addWindow(sdl_window, true);
//     ...each frame:
//     renderer.draw(frames);
//
// Models and textures are given once and then named by their ID. They can be removed at any time:
// their memory is freed when the graphics card is done with them. Use it from one thread only.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "assets/model.hpp"
#include "assets/texture.hpp"
#include "assets/texture_windows.hpp"
#include "overlay.hpp"
#include "scene.hpp"

struct SDL_Window;

using WindowId = Id<struct RenderWindow>;
using ImageId = Id<struct RenderImage>;

enum class TextureFilter : std::uint8_t {
    N64,     // between three pixels, which gives the original's diamond shapes
    SMOOTH,  // between four
    SHARP,   // shows the pixels
};

enum class DrawDistance : std::uint8_t {
    N64,
    FURTHER,   // three times as far, the fog too
    NO_LIMIT,  // with a little haze far away
};

constexpr float ORIGINAL_ASPECT = 4 / 3.0f;
constexpr float FILLS_WINDOW = 0;

// What the player can choose. May be changed at any time.
struct RenderSettings {
    int internal_resolution = 0;  // times the N64's 240 rows; 0 follows the window
    int anti_aliasing = 4;        // samples; 0 is off. The card may have fewer
    float aspect_ratio = ORIGINAL_ASPECT;  // of the picture, with bars around it. FILLS_WINDOW: none
    TextureFilter texture_filter = TextureFilter::N64;
    bool smooth_distance = true;  // smaller pictures of textures for far away, so they don't shimmer
    int anisotropy = 16;          // for smooth_distance: keeps roads sharp; 1 is off
    DrawDistance draw_distance = DrawDistance::N64;
    float detail_distance = 1;    // times the distances at which models get simpler
    // Ours. Without them the light is the original's.
    bool has_sunlight = false;    // Scene::sunlight on everything that faces it, and the colours of the sky
    bool has_shadows = false;     // made of blocks
    bool has_halos = true;        // Light::halo
    bool operator==(const RenderSettings&) const = default;
};

// The part of a window that shows something, in the same units as its size: all of it, or as much as has that shape.
// Screens are only roughly 21:9, so a window of nearly that shape is filled.
struct PictureArea {
    int left = 0, top = 0, width = 0, height = 0;
};
PictureArea pictureAreaIn(int width, int height, float aspect_ratio);

struct RendererOptions {
    // Developer builds only: let the Vulkan validation layer check everything, if there is one.
    bool validation = true;
    bool check_synchronization = false;  // finds more, but is slow
};

// The picture for a part of a model.
struct PartPicture {
    static constexpr int OWN = -1;
    TextureId texture;  // none: only the light's colour
    int slot = OWN;     // or: number `slot` of the instance's texture set
};

struct ModelOptions {
    std::function<PartPicture(const ModelPart&)> picture_of;  // must be there
    // From which distance on the second level is used, then the third and so on, in metres. With too
    // few, the remaining levels are only drawn when an instance asks for them.
    std::vector<float> level_distances;
};

// Triangles that don't move by themselves, such as a piece of the track.
struct Mesh {
    struct Part {
        std::uint32_t first_index = 0;
        std::uint32_t index_count = 0;
        PartPicture picture;
        bool is_road = false;  // it shines when it is wet
        // The alpha of the corners' colours isn't one, but a number from 1 to 255, the same all over a building: it chooses
        // which of its windows are lit.
        bool has_seed = false;
    };
    std::vector<Vertex> vertices;
    std::vector<std::uint8_t> colors;  // RGBA for each vertex, multiplied with the texture; empty: white
    std::vector<std::uint32_t> indices;
    std::vector<Part> parts;
};

struct Picture {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;  // RGBA, row by row from the top
};

// What to draw into one window or image. Set one of the two.
struct Frame {
    WindowId window;
    ImageId image;
    std::vector<View> views;
    const Overlay* overlay = nullptr;
};

enum class DrawResult : std::uint8_t {
    DRAWN,
    NOTHING_TO_SHOW,  // all windows are minimised: sleep a little
    LOST,             // the card stopped working. Make a new renderer; the log says more
};

// How the last draw() went.
struct RenderStats {
    double cpu_ms = 0;    // of draw(), without waiting
    double wait_ms = 0;   // for the card or the screen
    int windows_drawn = 0;
    std::uint64_t instances_drawn = 0;  // in all views together
    std::uint64_t triangles_drawn = 0;
    std::uint64_t memory_used = 0;      // bytes on the graphics card, by models, textures and pictures
    std::uint64_t memory_reserved = 0;
    std::uint64_t frames_finished = 0;

    // Developer builds only. The times are of the newest frame that is finished.
    struct Pass {
        std::string name;
        double gpu_ms = 0;
    };
    std::vector<Pass> passes;
    int validation_messages = 0;  // since the start
};

class Renderer;

struct RendererStart {
    std::unique_ptr<Renderer> renderer;  // null if it can't work here
    std::string problem_key;             // then: for langText(), with {reason}
    std::string reason;                  // names, not translated
};

class Renderer {
public:
    // SDL's video part must be running, and must outlive the renderer.
    static RendererStart create(const RendererOptions& options);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    std::string cardName() const;
    void setSettings(const RenderSettings& settings);
    const RenderSettings& settings() const;

    // --- What there is to draw. These log an error and return no ID if something is wrong with it ---

    TextureId addTexture(const Texture& texture, std::string_view name);
    ModelId addModel(const Model& model, const ModelOptions& options, std::string_view name);
    ModelId addMesh(const Mesh& mesh, std::string_view name);
    // Pictures for the slots of a model, such as all of one rider's skin.
    TextureSetId addTextureSet(std::span<const TextureId> textures);
    // For Scene::windows, of all pictures that have some. `width` and `height`: of the original's, in which the windows are
    // measured.
    struct PictureWindows {
        TextureId texture;
        int width = 1, height = 1;
        const TextureWindows* windows = nullptr;
    };
    WindowTable windowTable(std::span<const PictureWindows> pictures) const;
    void remove(TextureId id);
    void remove(ModelId id);
    void remove(TextureSetId id);

    // --- Where to draw ---

    // The window must have been made with SDL_WINDOW_VULKAN and stay until it is removed here. No ID if
    // it can't be drawn to; the log says why. Its size may change at any time.
    WindowId addWindow(SDL_Window* window, bool vsync);
    void setVsync(WindowId id, bool vsync);
    void remove(WindowId id);

    // For screenshots and tests.
    ImageId addImage(int width, int height);
    void remove(ImageId id);
    // What was drawn last. Waits for the card.
    Picture readImage(ImageId id);

    // Draws all frames and shows them together. A window whose screen isn't ready for another picture
    // yet is left out this time, so a slow screen doesn't hold back the others; draw() only waits if
    // that is so for all of them.
    DrawResult draw(std::span<const Frame> frames);

    const RenderStats& stats() const;
    // Until everything drawn so far is finished.
    void waitUntilIdle();

private:
    struct Parts;
    explicit Renderer(std::unique_ptr<Parts> parts);
    std::unique_ptr<Parts> m_parts;
};
