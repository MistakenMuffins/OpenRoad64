// The glowing outline around what is selected: the same model once more, a little fatter and inside out, behind it. So one
// only sees the rim, in the original's coarse shapes. What is cut out of its pictures is cut out of the rim too.
#pragma once

#include <map>

#include "program/drawing.hpp"

class GlowOutlines {
public:
    explicit GlowOutlines(Drawing& drawing) : m_drawing(drawing) {}
    ~GlowOutlines();
    GlowOutlines(const GlowOutlines&) = delete;
    GlowOutlines& operator=(const GlowOutlines&) = delete;

    // For a thing that is drawn as `thing`.
    void add(std::vector<Instance>& to, const TextId& model, const Instance& thing, const Vec3f& eye, const Rgba& color);

private:
    static constexpr int WIDTHS = 6;  // each twice as wide as the one before
    ModelId hull(const TextId& model, int width, bool is_flat);
    TextureId blackOf(const TextId& picture);  // so that the rim only has the color of its glow, and is cut out like the picture

    Drawing& m_drawing;
    std::map<std::pair<TextId, int>, ModelId> m_hulls;
    std::map<TextId, TextureId> m_blacks;
};
