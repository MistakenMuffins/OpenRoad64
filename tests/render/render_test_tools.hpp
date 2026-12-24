// What the renderer's tests share: a renderer that reports every problem, simple shapes, and pixels.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "../check_test.hpp"
#include "debug/log.hpp"
#include "render/renderer.hpp"

// Shows the renderer's log and counts what shouldn't be there.
class LogWatch {
public:
    LogWatch() {
        m_listener = addLogListener([this](const LogRecord& record) {
            if (record.level >= LOG_LEVEL_WARNING) {
                m_problems++;
            }
            if (record.level >= LOG_LEVEL_INFO) {
                std::printf("      %.*s\n", static_cast<int>(record.text.size()), record.text.data());
            }
        });
    }
    ~LogWatch() { removeLogListener(m_listener); }
    int problems() const { return m_problems; }
    // For a test that causes some on purpose.
    int takeProblems() { return m_problems.exchange(0); }

private:
    int m_listener;
    std::atomic<int> m_problems = 0;
};

inline std::unique_ptr<Renderer> startRenderer(bool check_synchronization = true) {
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("no SDL: %s\n", SDL_GetError());
        std::exit(1);
    }
    RendererStart start = Renderer::create({.validation = true, .check_synchronization = check_synchronization});
    if (!start.renderer) {
        std::printf("no renderer: %s (%s)\n", start.problem_key.c_str(), start.reason.c_str());
        std::exit(1);
    }
    std::printf("card: %s\n", start.renderer->cardName().c_str());
    return std::move(start.renderer);
}

using Pixel = std::array<int, 3>;

inline Pixel pixelOf(const Picture& picture, int x, int y) {
    const std::uint8_t* const p = &picture.pixels[(std::size_t(y) * picture.width + x) * 4];
    return {p[0], p[1], p[2]};
}

inline bool isNear(const Pixel& a, const Pixel& b, int tolerance) {
    return std::abs(a[0] - b[0]) <= tolerance && std::abs(a[1] - b[1]) <= tolerance && std::abs(a[2] - b[2]) <= tolerance;
}
inline Pixel pixelOf(const Rgba& c) {
    return {static_cast<int>(std::lround(c.red * 255)), static_cast<int>(std::lround(c.green * 255)), static_cast<int>(std::lround(c.blue * 255))};
}

// As above, and says so if it is something else.
inline bool isPixel(const Picture& picture, int x, int y, const Pixel& wanted, int tolerance = 1) {
    const Pixel found = pixelOf(picture, x, y);
    const bool is_right = isNear(found, wanted, tolerance);
    if (!is_right) {
        std::printf("      at %d,%d: %d %d %d instead of %d %d %d\n", x, y, found[0], found[1], found[2], wanted[0], wanted[1], wanted[2]);
    }
    return is_right;
}

inline void savePicture(const Picture& picture, const std::string& path) {
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << picture.width << ' ' << picture.height << "\n255\n";
    for (std::size_t i = 0; i < picture.pixels.size(); i += 4) {
        file.write(reinterpret_cast<const char*>(&picture.pixels[i]), 3);
    }
}

// One color for all, without a texture.
inline Mesh plainMesh(const std::vector<Vec3f>& corners) {
    Mesh mesh;
    for (const Vec3f& corner : corners) {
        mesh.indices.push_back(static_cast<std::uint32_t>(mesh.vertices.size()));
        mesh.vertices.push_back({corner, {0, -1, 0}, 0, 0});
    }
    mesh.parts = {{0, static_cast<std::uint32_t>(mesh.indices.size()), {}}};
    return mesh;
}

// 1 x 1, upright and facing south: seen by a camera that looks along y.
inline Mesh wallMesh(TextureId texture = {}, float repeats = 1) {
    Mesh mesh;
    mesh.vertices = {{{-0.5f, 0, -0.5f}, {0, -1, 0}, 0, repeats},
                     {{0.5f, 0, -0.5f}, {0, -1, 0}, repeats, repeats},
                     {{0.5f, 0, 0.5f}, {0, -1, 0}, repeats, 0},
                     {{-0.5f, 0, 0.5f}, {0, -1, 0}, 0, 0}};
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.parts = {{0, 6, {texture, PartPicture::OWN}}};
    return mesh;
}

inline Texture plainTexture(int width, int height, const std::vector<std::uint8_t>& pixels, DrawMode mode = DrawMode::SOLID) {
    Texture texture;
    texture.width = width;
    texture.height = height;
    texture.pixels = pixels;
    texture.draw_mode = mode;
    return texture;
}

// 90 degrees each way, so x / y goes from -1 to 1 across a square picture.
inline Camera squareCamera() {
    Camera camera;
    camera.view_angle = 90;
    camera.stretch = 1;
    camera.far_limit = 0;
    return camera;
}

// Draws one view of a scene to an image.
class Canvas {
public:
    Canvas(Renderer& renderer, int width, int height) : m_renderer(renderer), m_image(renderer.addImage(width, height)) {}
    ~Canvas() { m_renderer.remove(m_image); }

    Picture draw(const Scene& scene, const Camera& camera) { return draw({View{&scene, nullptr, camera}}); }
    Picture draw(std::vector<View> views, const Overlay* overlay = nullptr) {
        const Frame frame = {{}, m_image, std::move(views), overlay};
        expectDrawn(m_renderer.draw({&frame, 1}));
        return m_renderer.readImage(m_image);
    }
    ImageId id() const { return m_image; }

private:
    static void expectDrawn(DrawResult result) {
        if (result != DrawResult::DRAWN) {
            expect(false, "a frame was drawn");
        }
    }
    Renderer& m_renderer;
    ImageId m_image;
};
