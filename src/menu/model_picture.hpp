// A picture of a model, drawn by the processor: for the few models in the launcher's menus, where there is no race's renderer.
//
//     ModelPicture picture(640);
//     picture.clear();
//     picture.look({5, 0, 0}, 0.36f);
//     picture.draw(*bike, textures, turn, {});
//
// The camera looks at 0, 0, 0 with z up. Lengths are in metres.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "assets/model.hpp"
#include "assets/texture.hpp"

class ModelPicture {
public:
    using FindTexture = std::function<const Texture*(const TextId&)>;
    struct Point {
        float x = 0, y = 0;  // pixels from the top left corner
        float depth = 0;     // metres from the camera; behind it if below 0
    };
    struct Color {
        std::uint8_t red = 255, green = 255, blue = 255;
    };

    explicit ModelPicture(int size);  // as wide as it is high

    void clear();  // see-through
    // `half_view` is the tangent of the angle from the middle to an edge.
    void look(const Vec3f& eye, float half_view);
    void draw(const Model& model, const FindTexture& texture, const Quat& rotation, const Vec3f& place);
    // Over everything, but only where the model isn't in front. `width` in pixels.
    void line(const Vec3f& from, const Vec3f& to, float width, Color color, float nearer);
    // A flat picture that stands at that place, `size` pixels high, over everything.
    void stand(const Texture& picture, const Vec3f& place, float size);
    Point project(const Vec3f& point) const;

    int size() const { return m_size; }
    const std::vector<std::uint8_t>& pixels() const { return m_pixels; }  // red, green, blue, alpha

private:
    struct Corner {
        Point point;
        float u = 0, v = 0;
    };
    void mix(int x, int y, const float* color, float cover);  // over what is there; color from 0 to 255
    void triangle(const Corner& a, const Corner& b, const Corner& c, const Texture* texture);

    int m_size;
    float m_scale = 1;
    Vec3f m_eye = {1, 0, 0};
    Axes m_axes;  // x away from the camera, y to the right, z up
    std::vector<std::uint8_t> m_pixels;
    std::vector<float> m_depths;
};
