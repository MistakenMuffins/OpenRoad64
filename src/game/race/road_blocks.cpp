#include "game/race/road_blocks.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

#include "game/core/numbers.hpp"
#include "game/physics/static_things.hpp"

namespace {

constexpr float PIECE = 2;     // metres: a long wall is cut into such pieces along the road, as it may stand askew
constexpr float LAYER = 1;     // and one that slants also in its height
constexpr int MOST_LAYERS = 12;  // what is higher up no car can touch
constexpr float FLOOR_NORMAL = 0.5f;  // a triangle whose normal points up or down more than this is a roof or a floor, not a wall

struct Range {
    float from = 0, to = 0;
    void take(float value) {
        from = RR_minF(from, value);
        to = RR_maxF(to, value);
    }
    bool isNear(const Range& other) const {
        constexpr float SAME = 0.3f;  // metres
        return std::fabs(from - other.from) < SAME && std::fabs(to - other.to) < SAME;
    }
};

// Collects the blocks of one curve.
class CurveBlocks {
public:
    CurveBlocks(const RoadMap& roads, int curve) : m_roads(roads), m_curve(curve), m_shape(roads.curve(curve).shape), m_length(roads.curve(curve).length) {
        const RoadCurve& own = roads.curve(curve);
        m_widest = RR_maxF(reachOf(own.at_a), reachOf(own.at_b));
        m_x = around(m_shape.a.x, m_shape.b.x, m_shape.c.x);
        m_y = around(m_shape.a.y, m_shape.b.y, m_shape.c.y);
    }

    const Range& x() const { return m_x; }
    const Range& y() const { return m_y; }

    void addPost(const Post& post) {
        if (!isInside(post.place, post.place, post.radius)) {
            return;
        }
        begin();
        for (const float side : {-1.0f, 0.0f, 1.0f}) {
            for (const float end : {-1.0f, 0.0f, 1.0f}) {
                take({post.place.x + side * post.radius, post.place.y + end * post.radius, post.place.z}, post.height);
            }
        }
        finish();
    }

    void addWall(const Wall& wall) {
        if (wall.kind == WallKind::TRIANGLE) {
            addTriangle(wall);
            return;
        }
        if (!isInside(wall.a, wall.b, wall.thickness)) {
            return;
        }
        begin();
        takeLine(wall.a, wall.b, wall.height);
        if (wall.kind == WallKind::BOX) {
            Vec3f along = RR_vec3Sub(wall.a, wall.b);
            RR_vec3Normalize(along);
            const Vec3f back = RR_vec3Scale(RR_vec3Cross({0, 0, 1}, along), -wall.thickness);
            takeLine(RR_vec3Add(wall.a, back), RR_vec3Add(wall.b, back), wall.height);
        }
        finish();
    }

    std::vector<RoadBlock> run() {
        const auto is_on_road = [&](const RoadBlock& block) {
            constexpr float AT_EDGE = 0.4f;  // metres, that no lane comes near to
            const RoadSides sides = m_roads.sidesAt({m_curve, block.from}, false);
            return block.left < sides.right - AT_EDGE && block.right > -sides.left + AT_EDGE;
        };
        dropCovered();
        for (RoadBlock& block : m_blocks) {
            block.is_on_road = is_on_road(block);
        }
        std::ranges::stable_sort(m_blocks, {}, [](const RoadBlock& block) { return std::pair(!block.is_on_road, block.from); });
        return std::move(m_blocks);
    }

private:
    struct Piece {
        bool is_there = false;
        Range side, height;
    };

    // Walls have two sides, and things stand in each other: whatever is within another block says nothing new.
    void dropCovered() {
        constexpr float NEARLY = 0.1f;
        const auto covers = [](const RoadBlock& a, const RoadBlock& b) {
            return a.from <= b.from && a.to >= b.to && a.left < b.left + NEARLY && a.right > b.right - NEARLY && a.bottom < b.bottom + NEARLY && a.top > b.top - NEARLY;
        };
        std::vector<RoadBlock> kept;
        for (const RoadBlock& block : m_blocks) {
            if (std::ranges::none_of(kept, [&](const RoadBlock& other) { return covers(other, block); })) {
                std::erase_if(kept, [&](const RoadBlock& other) { return covers(block, other); });
                kept.push_back(block);
            }
        }
        m_blocks = std::move(kept);
    }

    static float reachOf(const RoadSides& sides) { return RR_maxF(sides.left + sides.left_side, sides.right + sides.right_side); }
    Range around(float a, float b, float c) const { return {std::min({a, b, c}) - m_widest, std::max({a, b, c}) + m_widest}; }
    bool isInside(const Vec3f& a, const Vec3f& b, float more) const {
        return RR_minF(a.x, b.x) - more < m_x.to && RR_maxF(a.x, b.x) + more > m_x.from && RR_minF(a.y, b.y) - more < m_y.to && RR_maxF(a.y, b.y) + more > m_y.from;
    }

    void addTriangle(const Wall& wall) {
        Vec3f normal = RR_vec3Cross(RR_vec3Sub(wall.b, wall.a), RR_vec3Sub(wall.c, wall.a));
        RR_vec3Normalize(normal);
        const float size = RR_maxF(RR_vec3Distance(wall.a, wall.b), RR_vec3Distance(wall.a, wall.c));
        if (std::fabs(normal.z) > FLOOR_NORMAL || !isInside(wall.a, wall.a, size)) {
            return;
        }
        // Slanting ones reach over a road that leads through below: so each height has blocks of its own.
        const Range heights = {std::min({wall.a.z, wall.b.z, wall.c.z}), std::max({wall.a.z, wall.b.z, wall.c.z})};
        const int layers = std::clamp(static_cast<int>((heights.to - heights.from) / LAYER + 0.99f), 1, MOST_LAYERS);
        std::size_t before = m_blocks.size();
        for (int i = 0; i < layers; i++) {
            const Range layer = {heights.from + static_cast<float>(i) * LAYER, i + 1 < layers ? heights.from + static_cast<float>(i + 1) * LAYER : heights.to};
            const std::size_t first = m_blocks.size();
            begin();
            takePart(wall, layer);
            finish();
            if (isSameAsBelow(before, first)) {
                for (std::size_t k = before; k < first; k++) {
                    m_blocks[k].top = layer.to;
                }
                m_blocks.resize(first);
            } else {
                before = first;
            }
        }
    }

    // Whether the blocks from `first` on stand on those from `below` on.
    bool isSameAsBelow(std::size_t below, std::size_t first) const {
        if (m_blocks.size() - first != first - below) {
            return false;
        }
        for (std::size_t i = 0; first + i < m_blocks.size(); i++) {
            const RoadBlock& low = m_blocks[below + i];
            const RoadBlock& high = m_blocks[first + i];
            if (low.from != high.from || low.to != high.to || !Range{low.left, low.right}.isNear({high.left, high.right})) {
                return false;
            }
        }
        return true;
    }

    // The part of a triangle between two heights: its outline there.
    void takePart(const Wall& wall, const Range& heights) {
        std::vector<Vec3f> corners = {wall.a, wall.b, wall.c};
        const auto cut = [&](float height, float side) {
            std::vector<Vec3f> left;
            for (std::size_t i = 0; i < corners.size(); i++) {
                const Vec3f& p = corners[i];
                const Vec3f& q = corners[(i + 1) % corners.size()];
                const float p_in = (p.z - height) * side;
                const float q_in = (q.z - height) * side;
                if (p_in >= 0) {
                    left.push_back(p);
                }
                if ((p_in >= 0) != (q_in >= 0)) {
                    left.push_back(RR_vec3Lerp(p, q, p_in / (p_in - q_in)));
                }
            }
            corners = left;
        };
        cut(heights.from, 1);
        cut(heights.to, -1);
        for (std::size_t i = 0; i < corners.size(); i++) {
            takeLine(corners[i], corners[(i + 1) % corners.size()], 0);
        }
    }

    void begin() { m_pieces.assign(static_cast<std::size_t>(m_length / PIECE) + 1, {}); }

    void takeLine(const Vec3f& from, const Vec3f& to, float height) {
        constexpr float STEP = 0.5f;  // metres
        const int steps = static_cast<int>(RR_minF(RR_vec3Distance(from, to) / STEP, 10000)) + 1;
        for (int i = 0; i <= steps; i++) {
            take(RR_vec3Lerp(from, to, static_cast<float>(i) / static_cast<float>(steps)), height);
        }
    }

    void take(const Vec3f& place, float height) {
        constexpr float BEYOND = 0.5f;  // metres past the curve's end
        const Vec2f pos = RR_vec3ToVec2(place);
        if (!isInside(place, place, 0)) {
            return;
        }
        float dist = 0;
        const MapPlace at = m_roads.nearestOn(m_curve, pos, dist);
        const Vec2f along = m_roads.alongAt(at, false);
        const Vec2f way = RR_vec2Sub(pos, m_roads.middleAt(at));
        const float offset = way.x * along.y - way.y * along.x;
        const RoadSides sides = m_roads.sidesAt(at, false);
        if (std::fabs(RR_vec2Dot(way, along)) > BEYOND || offset < -sides.left - sides.left_side || offset > sides.right + sides.right_side) {
            return;
        }
        Piece& piece = m_pieces[std::min(static_cast<std::size_t>(at.t * m_length / PIECE), m_pieces.size() - 1)];
        if (!piece.is_there) {
            piece = {true, {offset, offset}, {place.z, place.z + height}};
        }
        piece.side.take(offset);
        piece.height.take(place.z);
        piece.height.take(place.z + height);
    }

    // Pieces one after the other that are as far beside the middle are one block.
    void finish() {
        RoadBlock* last = nullptr;
        Range last_side;
        for (std::size_t i = 0; i < m_pieces.size(); i++) {
            const Piece& piece = m_pieces[i];
            if (!piece.is_there) {
                last = nullptr;
                continue;
            }
            const float to = RR_minF(static_cast<float>(i + 1) * PIECE / m_length, 1);
            if (last != nullptr && last_side.isNear(piece.side)) {
                last->to = to;
                last->left = RR_minF(last->left, piece.side.from);
                last->right = RR_maxF(last->right, piece.side.to);
                last->bottom = RR_minF(last->bottom, piece.height.from);
                last->top = RR_maxF(last->top, piece.height.to);
                continue;
            }
            m_blocks.push_back({.from = static_cast<float>(i) * PIECE / m_length, .to = to, .left = piece.side.from, .right = piece.side.to, .bottom = piece.height.from, .top = piece.height.to});
            last = &m_blocks.back();
            last_side = piece.side;
        }
    }

    const RoadMap& m_roads;
    int m_curve;
    Bezier2 m_shape;
    float m_length;
    float m_widest = 0;
    Range m_x, m_y;
    std::vector<Piece> m_pieces;  // of the thing that is looked at now
    std::vector<RoadBlock> m_blocks;
};

}  // namespace

std::vector<RoadBlock> blocksOn(const WorldMap& world, const RoadMap& roads, int curve) {
    CurveBlocks blocks(roads, curve);
    if (world.cells.empty()) {
        return {};
    }
    // Several squares can have the same thing.
    std::vector<const void*> seen;
    const auto is_new = [&](const void* thing) {
        if (std::ranges::find(seen, thing) != seen.end()) {
            return false;
        }
        seen.push_back(thing);
        return true;
    };
    for (int x = nearestStaticSquare(world, blocks.x().from); x <= nearestStaticSquare(world, blocks.x().to); x++) {
        for (int y = nearestStaticSquare(world, blocks.y().from); y <= nearestStaticSquare(world, blocks.y().to); y++) {
            const WorldCell& cell = world.cell(x / WorldCell::SQUARES, y / WorldCell::SQUARES);
            if (!cell.exists) {
                continue;
            }
            const CellSquare& square = cell.square(x % WorldCell::SQUARES, y % WorldCell::SQUARES);
            for (const std::uint32_t number : std::span(cell.scenery_numbers).subspan(square.scenery.first, square.scenery.count)) {
                const SceneryItem& item = cell.scenery[number];
                const ObjectKind& kind = world.object_kinds[static_cast<std::size_t>(item.kind)];
                if (!is_new(&item)) {
                    continue;
                }
                if (kind.is_box) {
                    blocks.addWall(boxOf(kind, item.position, item.rotation, item.scale));
                } else {
                    blocks.addPost(postOf(kind, item));
                }
            }
            for (const std::uint32_t number : std::span(cell.wall_numbers).subspan(square.walls.first, square.walls.count)) {
                if (is_new(&cell.walls[number])) {
                    blocks.addWall(cell.walls[number]);
                }
            }
        }
    }
    return blocks.run();
}
