#include "game/cars/car_blocks.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "game/core/numbers.hpp"

namespace {

// How high the road is at each spot, along the ground from the car on: so a bridge above it is no wall, however near. It goes only as
// far as somebody asks.
class RoadHeights {
public:
    RoadHeights(const CarSelf& self, const CarRoad& road) : m_ground(self.ride.ground), m_spots(road.spots()) { m_heights[0] = self.car.body.pos_next.z; }

    float at(std::size_t spot) {
        constexpr float ABOVE = 1.5f;  // metres, from where it looks down
        for (; m_known < spot; m_known++) {
            const Vec2f& middle = m_spots[m_known + 1].middle;
            GroundPoint point;
            point.x = middle.x * GROUND_UNITS_PER_METRE;
            point.y = middle.y * GROUND_UNITS_PER_METRE;
            point.z = (m_heights[m_known] + ABOVE) * GROUND_UNITS_PER_METRE;
            m_heights[m_known + 1] = RR_objUpdateGround(m_ground, point) ? point.z / GROUND_UNITS_PER_METRE : m_heights[m_known];
        }
        return m_heights[spot];
    }

private:
    const Ground& m_ground;
    std::span<const CarSpot> m_spots;
    std::array<float, CarRoad::MOST_SPOTS> m_heights;
    std::size_t m_known = 0;
};

}  // namespace

std::vector<BlockAhead> blocksAhead(const CarSelf& self, const CarRoad& road, float metres, bool with_shoulders) {
    constexpr float LOW = 0.4f;  // metres: its wheels roll over that
    std::vector<BlockAhead> found;
    RoadHeights heights(self, road);
    const float behind = -self.car.length * 0.5f;
    const std::span<const CarSpot> spots = road.spots();
    for (const CarPiece& piece : road.pieces()) {
        if (piece.dist > metres) {
            break;
        }
        const float length = self.roads.curve(piece.curve).length;
        for (const RoadBlock& block : self.roads.blocks(piece.curve)) {
            if (!block.is_on_road && !with_shoulders) {
                break;
            }
            const float one = piece.dist + (block.from - piece.t) * (piece.is_against ? -length : length);
            const float other = piece.dist + (block.to - piece.t) * (piece.is_against ? -length : length);
            const float from = RR_minF(one, other);
            const float to = RR_maxF(one, other);
            if (to < behind || from > metres || from > road.length()) {
                continue;
            }
            std::size_t spot = 0;
            while (spot + 1 < spots.size() && spots[spot + 1].dist < from) {
                spot++;
            }
            const float ground = heights.at(spot);
            if (block.bottom > ground + self.car.height || block.top < ground + LOW) {
                continue;
            }
            const float offset = (block.left + block.right) * (piece.is_against ? -0.5f : 0.5f);
            found.push_back({(from + to) * 0.5f, (to - from) * 0.5f, offset, (block.right - block.left) * 0.5f, spots[spot]});
        }
    }
    return found;
}
