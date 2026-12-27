#include "model_picture.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr float NEAREST = 0.05f;  // what is closer to the camera isn't drawn

}  // namespace

ModelPicture::ModelPicture(int size)
    : m_size(size), m_pixels(std::size_t(4) * size * size), m_depths(std::size_t(1) * size * size, std::numeric_limits<float>::max()) {}

void ModelPicture::clear() {
    std::ranges::fill(m_pixels, std::uint8_t(0));
    std::ranges::fill(m_depths, std::numeric_limits<float>::max());
}

void ModelPicture::look(const Vec3f& eye, float half_view) {
    m_eye = eye;
    m_scale = static_cast<float>(m_size) / 2 / half_view;
    m_axes.x = RR_vec3Negate(eye);
    RR_vec3Normalize(m_axes.x);
    m_axes.y = RR_vec3Cross(m_axes.x, {0, 0, 1});
    RR_vec3Normalize(m_axes.y);
    m_axes.z = RR_vec3Cross(m_axes.y, m_axes.x);
}

ModelPicture::Point ModelPicture::project(const Vec3f& point) const {
    const Vec3f from_eye = RR_vec3Sub(point, m_eye);
    const float depth = RR_vec3Dot(from_eye, m_axes.x);
    const float divide = std::max(depth, NEAREST);
    const float middle = static_cast<float>(m_size) / 2;
    return {middle + RR_vec3Dot(from_eye, m_axes.y) / divide * m_scale, middle - RR_vec3Dot(from_eye, m_axes.z) / divide * m_scale, depth};
}

void ModelPicture::draw(const Model& model, const FindTexture& find_texture, const Quat& rotation, const Vec3f& place) {
    if (model.levels.empty()) {
        return;
    }
    const DetailLevel& level = model.levels.front();
    for (const ModelPart& part : level.parts) {
        const Texture* texture = part.texture.empty() ? nullptr : find_texture(part.texture);
        if (texture != nullptr && (texture->width <= 0 || texture->height <= 0 || texture->pixels.size() < texture->frameBytes())) {
            texture = nullptr;
        }
        for (std::uint32_t i = 0; i + 2 < part.index_count; i += 3) {
            Corner corners[3];
            for (std::uint32_t c = 0; c < 3; c++) {
                const Vertex& vertex = level.vertices[level.indices[part.first_index + i + c]];
                const Vec3f at = RR_vec3Add(RR_quatRotate(rotation, placeAtRest(level, part.bone, vertex.position)), place);
                corners[c] = {project(at), vertex.u, vertex.v};
            }
            triangle(corners[0], corners[1], corners[2], texture);
        }
    }
}

void ModelPicture::triangle(const Corner& a, const Corner& b, const Corner& c, const Texture* texture) {
    if (a.point.depth < NEAREST || b.point.depth < NEAREST || c.point.depth < NEAREST) {
        return;
    }
    // Counterclockwise from its front, with y down.
    const float area = (b.point.x - a.point.x) * (c.point.y - a.point.y) - (c.point.x - a.point.x) * (b.point.y - a.point.y);
    if (area >= -1e-6f) {
        return;
    }
    const auto within = [this](float value) { return static_cast<int>(std::clamp(value, 0.0f, static_cast<float>(m_size))); };
    const int left = within(std::floor(std::min({a.point.x, b.point.x, c.point.x})));
    const int right = within(std::ceil(std::max({a.point.x, b.point.x, c.point.x})));
    const int top = within(std::floor(std::min({a.point.y, b.point.y, c.point.y})));
    const int bottom = within(std::ceil(std::max({a.point.y, b.point.y, c.point.y})));
    const auto part = [&area](const Point& from, const Point& to, float x, float y) {
        return ((to.x - from.x) * (y - from.y) - (x - from.x) * (to.y - from.y)) / area;
    };
    const auto wrap = [](int value, int size, bool repeats) { return repeats ? ((value % size) + size) % size : std::clamp(value, 0, size - 1); };
    for (int y = top; y < bottom; y++) {
        for (int x = left; x < right; x++) {
            const float at_x = static_cast<float>(x) + 0.5f;
            const float at_y = static_cast<float>(y) + 0.5f;
            const float of_a = part(b.point, c.point, at_x, at_y) / a.point.depth;
            const float of_b = part(c.point, a.point, at_x, at_y) / b.point.depth;
            const float of_c = part(a.point, b.point, at_x, at_y) / c.point.depth;
            if (of_a < 0 || of_b < 0 || of_c < 0) {
                continue;
            }
            const float depth = 1 / (of_a + of_b + of_c);
            const std::size_t pixel = std::size_t(1) * y * m_size + x;
            if (depth >= m_depths[pixel]) {
                continue;
            }
            float color[4] = {255, 255, 255, 255};
            if (texture != nullptr) {
                // Between four of the texture's pixels, or they show as squares.
                const float u = (of_a * a.u + of_b * b.u + of_c * c.u) * depth * static_cast<float>(texture->width) - 0.5f;
                const float v = (of_a * a.v + of_b * b.v + of_c * c.v) * depth * static_cast<float>(texture->height) - 0.5f;
                const float across = u - std::floor(u);
                const float down = v - std::floor(v);
                std::ranges::fill(color, 0.0f);
                for (int corner = 0; corner < 4; corner++) {
                    const int column = wrap(static_cast<int>(std::floor(u)) + corner % 2, texture->width, texture->repeats);
                    const int row = wrap(static_cast<int>(std::floor(v)) + corner / 2, texture->height, texture->repeats);
                    const float weight = (corner % 2 != 0 ? across : 1 - across) * (corner / 2 != 0 ? down : 1 - down);
                    const std::uint8_t* const from = &texture->pixels[4 * (std::size_t(1) * row * texture->width + column)];
                    for (int i = 0; i < 4; i++) {
                        color[i] += weight * from[i];
                    }
                }
                if (color[3] < 128) {
                    continue;
                }
            }
            for (int i = 0; i < 3; i++) {
                m_pixels[4 * pixel + i] = static_cast<std::uint8_t>(std::lround(color[i]));
            }
            m_pixels[4 * pixel + 3] = 255;
            m_depths[pixel] = depth;
        }
    }
}

void ModelPicture::mix(int x, int y, const float* color, float cover) {
    std::uint8_t* const pixel = &m_pixels[4 * (std::size_t(1) * y * m_size + x)];
    const float alpha = pixel[3] / 255.0f;
    const float all = cover + alpha * (1 - cover);
    if (all <= 0) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        pixel[i] = static_cast<std::uint8_t>((color[i] * cover + static_cast<float>(pixel[i]) * alpha * (1 - cover)) / all);
    }
    pixel[3] = static_cast<std::uint8_t>(all * 255);
}

void ModelPicture::stand(const Texture& picture, const Vec3f& place, float size) {
    if (picture.width <= 0 || picture.height <= 0 || picture.pixels.size() < picture.frameBytes()) {
        return;
    }
    const Point foot = project(place);
    const float width = size * static_cast<float>(picture.width) / static_cast<float>(picture.height);
    const auto within = [this](float value) { return static_cast<int>(std::clamp(value, 0.0f, static_cast<float>(m_size))); };
    for (int y = within(foot.y - size); y < within(foot.y); y++) {
        for (int x = within(foot.x - width / 2); x < within(foot.x + width / 2); x++) {
            const int column = std::clamp(static_cast<int>((static_cast<float>(x) + 0.5f - foot.x + width / 2) / width * static_cast<float>(picture.width)), 0, picture.width - 1);
            const int row = std::clamp(static_cast<int>((static_cast<float>(y) + 0.5f - foot.y + size) / size * static_cast<float>(picture.height)), 0, picture.height - 1);
            const std::uint8_t* const from = &picture.pixels[4 * (std::size_t(1) * row * picture.width + column)];
            const float color[] = {static_cast<float>(from[0]), static_cast<float>(from[1]), static_cast<float>(from[2])};
            mix(x, y, color, from[3] / 255.0f);
        }
    }
}

void ModelPicture::line(const Vec3f& from, const Vec3f& to, float width, Color color, float nearer) {
    const Point a = project(from);
    const Point b = project(to);
    if (a.depth < NEAREST || b.depth < NEAREST) {
        return;
    }
    const float across = b.x - a.x;
    const float down = b.y - a.y;
    const float length_sq = std::max(across * across + down * down, 1e-6f);
    const float reach = width / 2 + 1;
    const auto within = [this](float value) { return static_cast<int>(std::clamp(value, 0.0f, static_cast<float>(m_size))); };
    for (int y = within(std::min(a.y, b.y) - reach); y < within(std::max(a.y, b.y) + reach); y++) {
        for (int x = within(std::min(a.x, b.x) - reach); x < within(std::max(a.x, b.x) + reach); x++) {
            const float from_x = static_cast<float>(x) + 0.5f - a.x;
            const float from_y = static_cast<float>(y) + 0.5f - a.y;
            const float along = std::clamp((from_x * across + from_y * down) / length_sq, 0.0f, 1.0f);
            const float cover = std::clamp(width / 2 + 0.5f - std::hypot(from_x - along * across, from_y - along * down), 0.0f, 1.0f);
            const std::size_t pixel = std::size_t(1) * y * m_size + x;
            if (cover <= 0 || a.depth + (b.depth - a.depth) * along - nearer > m_depths[pixel]) {
                continue;
            }
            const float wanted[] = {static_cast<float>(color.red), static_cast<float>(color.green), static_cast<float>(color.blue)};
            mix(x, y, wanted, cover);
        }
    }
}
