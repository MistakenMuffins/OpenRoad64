// What of a drawn road is seen: the road itself with one of the game's pictures, its mouths, and the banks beside it, on
// which the picture and the light of the ground around go on.
#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>

#include "road_looks.hpp"
#include "road_maker.hpp"
#include "world_rays.hpp"

namespace {

// Old asphalt with its lines, as coarse as the original's pictures.
Texture roadPicture(const WorldRoad& road) {
    constexpr int WIDTH = 64, HEIGHT = 32;
    Texture picture;
    picture.width = WIDTH;
    picture.height = HEIGHT;
    picture.pixels.reserve(static_cast<std::size_t>(WIDTH) * HEIGHT * 4);
    const float metres = road.width / WIDTH;  // of a pixel
    const float line = std::max(0.16f, metres * 0.6f);  // half a line's width
    std::uint32_t noise = 77;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            noise = noise * 1664525u + 1013904223u;
            const float from_middle = (static_cast<float>(x) + 0.5f) * metres - road.width / 2;
            const float off = std::fabs(from_middle);
            const bool is_edge = road.has_edge_lines && std::fabs(off - (road.width / 2 - 0.5f)) < line;
            const bool is_middle = road.middle == MiddleLine::DOUBLE ? off > line && off < 3 * line
                                                                     : road.middle != MiddleLine::NONE && off < line && (road.middle == MiddleLine::SOLID || y < HEIGHT / 2);
            const LightColor& color = is_edge ? LightColor{225, 225, 220} : is_middle ? road.line_color : road.color;
            const int grain = static_cast<int>(noise >> 28) - 8;
            for (const std::uint8_t part : {color.red, color.green, color.blue}) {
                picture.pixels.push_back(static_cast<std::uint8_t>(std::clamp(part + grain, 0, 255)));
            }
            picture.pixels.push_back(255);
        }
    }
    return picture;
}

using Light = std::array<std::uint8_t, 3>;
constexpr Light ROAD_LIGHT = {198, 198, 195};  // what the corners of nearly all of the game's roads have
constexpr float ABOVE_OLD_ROAD = 0.02f;        // metres: enough at any distance, as the depths are that fine
constexpr float LINE_ABOVE_ROAD = 0.015f;
constexpr float FIRST_U = 0.004f, LAST_U = 0.992f;  // across the picture, as the game's own roads, or the other edge would show

Vec2f flat(const Vec3f& place) { return {place.x, place.y}; }

class RoadMeshMaker {
public:
    RoadMeshMaker(const WorldMap& map, const WorldRoad& road, const RoadShape& shape) : m_map(map), m_road(road), m_shape(shape), m_look(lookOf(road)), m_rows(rowsOf(shape)) {
        const Vec3f& start = m_rows.front().across.front();
        m_mesh.origin = start;
        m_mesh.curves = shape.curves;
        for (const auto& [mouth, is_start] : {std::pair(&shape.start_mouth, true), std::pair(&shape.end_mouth, false)}) {
            if (*mouth) {
                const Vec2f begin = {(*mouth)->place.x + (*mouth)->out.x * (*mouth)->depth, (*mouth)->place.y + (*mouth)->out.y * (*mouth)->depth};
                const Vec2f middle = {((*mouth)->place.x + begin.x) / 2, ((*mouth)->place.y + begin.y) / 2};
                const Bezier2 straight = is_start ? Bezier2{(*mouth)->place, begin, middle} : Bezier2{begin, (*mouth)->place, middle};
                m_mesh.curves.insert(is_start ? m_mesh.curves.begin() : m_mesh.curves.end(), straight);
            }
        }
    }

    RoadMesh make() {
        addBanks(true);
        addBanks(false);
        addLanes();
        if (m_shape.start_mouth) {
            addMouth(*m_shape.start_mouth, m_shape.sections.front(), true);
        }
        if (m_shape.end_mouth) {
            addMouth(*m_shape.end_mouth, m_shape.sections.back(), false);
        }
        for (const auto& [picture, indices] : m_banks) {
            addPart(indices, picture, false);
        }
        finishNormals();
        return std::move(m_mesh);
    }

private:
    using Indices = std::vector<std::uint32_t>;

    std::uint32_t add(const Vec3f& place, float u, float v, const Light& light) {
        m_mesh.vertices.push_back({RR_vec3Sub(place, m_mesh.origin), {0, 0, 0}, u, v});
        m_mesh.colors.insert(m_mesh.colors.end(), {light[0], light[1], light[2], 255});
        return static_cast<std::uint32_t>(m_mesh.vertices.size() - 1);
    }
    void addPart(const Indices& indices, const TextId& picture, bool is_road, Texture painted = {}) {
        if (!indices.empty()) {
            m_mesh.parts.push_back({static_cast<std::uint32_t>(m_mesh.indices.size()), static_cast<std::uint32_t>(indices.size()), picture, std::move(painted), is_road});
            m_mesh.indices.insert(m_mesh.indices.end(), indices.begin(), indices.end());
        }
    }
    // Rows of numbers of vertices, from left to right.
    static void join(const Indices& from, const Indices& to, Indices& indices) {
        for (const std::array<RowCorner, 3>& corners : trianglesBetween(from.size(), to.size())) {
            for (std::size_t i = 3; i-- > 0;) {  // counterclockwise
                indices.push_back((corners[i].is_second ? to : from)[corners[i].number]);
            }
        }
    }

    // Beside another road it is as light as that.
    Light lightAt(float dist) const {
        constexpr float FADE = 40;  // metres
        Light light = ROAD_LIGHT;
        const auto blend = [&](const Light& other, float away) {
            const float share = std::clamp(1 - away / FADE, 0.0f, 1.0f);
            for (std::size_t i = 0; i < light.size(); i++) {
                light[i] = static_cast<std::uint8_t>(static_cast<float>(light[i]) + (static_cast<float>(other[i]) - static_cast<float>(light[i])) * share);
            }
        };
        if (m_shape.start_mouth) {
            blend(m_shape.start_mouth->light, dist + m_shape.start_mouth->depth);
        }
        if (m_shape.end_mouth) {
            blend(m_shape.end_mouth->light, m_shape.length + m_shape.end_mouth->depth - dist);
        }
        return light;
    }

    Indices addLaneRow(const RoadRow& row, float lift = 0) {
        const float width = RR_vec2Distance(flat(row.across.front()), flat(row.across.back()));
        Indices numbers;
        for (const Vec3f& place : row.across) {
            const float part = RR_vec2Distance(flat(row.across.front()), flat(place)) / width;
            numbers.push_back(add({place.x, place.y, place.z + lift}, FIRST_U + (LAST_U - FIRST_U) * part, -row.dist / ROAD_PICTURE_LENGTH, lightAt(row.dist)));
        }
        return numbers;
    }

    // From one mouth to the other. Where it goes on from the end of a road there is no place without lines.
    void addLanes() {
        const std::size_t skipped = m_shape.start_mouth && !m_shape.start_mouth->is_end ? m_shape.start_mouth->rows.size() : 0;
        const std::size_t behind = m_rows.size() - (m_shape.end_mouth && !m_shape.end_mouth->is_end ? m_shape.end_mouth->rows.size() : 0);
        Indices before, indices;
        for (std::size_t i = skipped; i < behind; i++) {
            Indices numbers = addLaneRow(m_rows[i]);
            if (!before.empty()) {
                join(before, numbers, indices);
            }
            before = std::move(numbers);
        }
        const bool is_painted = m_look == RoadLook::PAINTED;
        addPart(indices, is_painted ? TextId() : baseId(infoOf(m_look).picture), true, is_painted ? roadPicture(m_road) : Texture());
    }

    void addMouth(const RoadMouth& mouth, const RoadSection& first, bool is_start) {
        if (mouth.is_end) {
            return;
        }
        const Vec2f to_left = {-mouth.out.y, mouth.out.x};
        const bool is_dirt = mouth.onto == RoadLook::DIRT, is_painted = mouth.onto == RoadLook::PAINTED;
        const auto addPlace = [&](const Vec3f& place, float lift) {
            const Vec2f way = RR_vec2Sub(flat(place), mouth.place);
            const float ahead = RR_vec2Dot(way, mouth.out), left = RR_vec2Dot(way, to_left);
            // Of a dirt road the inner part of its picture, as there is none without its edges.
            const float u = is_dirt ? std::clamp(0.5f - left / (m_shape.half_width * 2), 0.2f, 0.8f) : -left / PLAIN_PICTURE_WIDTH;
            return add({place.x, place.y, place.z + lift}, u, -ahead / ROAD_PICTURE_LENGTH, lightInMouth(mouth, flat(place), is_start));
        };
        const auto addRow = [&](const std::vector<Vec3f>& row, float lift) {
            Indices numbers;
            std::ranges::transform(row, std::back_inserter(numbers), [&](const Vec3f& place) { return addPlace(place, lift); });
            return numbers;
        };
        Indices indices;
        Indices before = addRow(mouth.over.back(), ABOVE_OLD_ROAD);
        const auto goOn = [&](const std::vector<Vec3f>& row, float lift) {
            Indices numbers = addRow(row, lift);
            join(before, numbers, indices);
            before = std::move(numbers);
        };
        for (std::size_t i = mouth.over.size() - 1; i-- > 0;) {
            goOn(mouth.over[i], ABOVE_OLD_ROAD);
        }
        for (std::size_t i = 0; i < mouth.rows.size(); i++) {
            goOn(mouth.rows[i].across, ABOVE_OLD_ROAD * (1 - static_cast<float>(i) / static_cast<float>(mouth.rows.size())));
        }
        std::vector<Vec3f> last = rowOf(first, m_shape.half_width).across;
        if (!is_start) {
            std::ranges::reverse(last);
        }
        goOn(last, 0);
        WorldRoad plain;
        plain.color = mouth.onto_paint;
        plain.middle = MiddleLine::NONE;
        plain.has_edge_lines = false;
        addPart(indices, is_painted ? TextId() : baseId(is_dirt ? infoOf(RoadLook::DIRT).picture : PLAIN_ASPHALT), true, is_painted ? roadPicture(plain) : Texture());
        addEdgeLine(mouth, indices, mouth.left_line, true, is_start);
        addEdgeLine(mouth, indices, mouth.right_line, false, is_start);
    }

    // The strip along a round corner, cut along these triangles and just above them. It begins as the old road's edge line and
    // ends as the new one's.
    void addEdgeLine(const RoadMouth& mouth, const Indices& below, const std::vector<std::array<Vec2f, 2>>& line, bool is_left, bool is_start) {
        const float scale = infoOf(RoadLook::TWO_LANES).width;  // metres that the picture is wide
        const float usual = (infoOf(RoadLook::PLAIN_WITH_EDGES).edge_line - FIRST_U) * scale;
        const float edge_line = infoOf(m_look).edge_line, from_edge = is_left == is_start ? edge_line - FIRST_U : LAST_U - (1 - edge_line);
        const float further_in = from_edge * m_shape.half_width * 2 - usual;  // where the road itself begins
        std::vector<std::array<StripCorner, 2>> strip;
        float dist = 0;
        for (std::size_t i = 0; i < line.size(); i++) {
            const auto& [outer, inner] = line[i];
            dist += i > 0 ? RR_vec2Distance(line[i - 1][0], outer) : 0;
            const Vec2f in = RR_vec2Sub(inner, outer);
            const float width = RR_vec2Length(in), shift = further_in * static_cast<float>(i) / static_cast<float>(line.size() - 1) / width;
            const auto corner = [&](float part, float u) {
                return StripCorner{{outer.x + in.x * (part + shift), outer.y + in.y * (part + shift)}, is_left ? u : 1 - u, -dist / ROAD_PICTURE_LENGTH};
            };
            strip.push_back({corner(0, FIRST_U), corner(1, FIRST_U + width / scale)});
        }
        Indices indices;
        for (std::size_t i = 0; i + 1 < strip.size(); i++) {
            const std::vector<StripCorner> piece = {strip[i][0], strip[i][1], strip[i + 1][1], strip[i + 1][0]};
            for (std::size_t j = 0; j + 2 < below.size(); j += 3) {
                addCut(piece, {below[j], below[j + 1], below[j + 2]}, mouth, is_start, indices);
            }
        }
        addPart(indices, baseId(EDGE_LINES), true);
    }

    struct StripCorner {
        Vec2f place;
        float u, v;
    };
    // What of a piece of the strip lies on this triangle.
    void addCut(std::vector<StripCorner> piece, const std::array<std::uint32_t, 3>& triangle, const RoadMouth& mouth, bool is_start, Indices& indices) {
        std::array<Vec3f, 3> corners;
        std::ranges::transform(triangle, corners.begin(), [&](std::uint32_t number) { return RR_vec3Add(m_mesh.vertices[number].position, m_mesh.origin); });
        const auto areaOf = [](const Vec2f& a, const Vec2f& b, const Vec2f& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
        const float area = areaOf(flat(corners[0]), flat(corners[1]), flat(corners[2]));
        if (area < 0.001f) {
            return;
        }
        for (std::size_t side = 0; side < 3; side++) {
            const Vec2f from = flat(corners[side]), to = flat(corners[(side + 1) % 3]);
            std::vector<StripCorner> inside;
            for (std::size_t i = 0; i < piece.size(); i++) {
                const StripCorner &a = piece[i], &b = piece[(i + 1) % piece.size()];
                const float in_a = areaOf(from, to, a.place), in_b = areaOf(from, to, b.place);
                if (in_a >= 0) {
                    inside.push_back(a);
                }
                if ((in_a >= 0) != (in_b >= 0)) {
                    const float part = in_a / (in_a - in_b);
                    inside.push_back({{a.place.x + (b.place.x - a.place.x) * part, a.place.y + (b.place.y - a.place.y) * part}, a.u + (b.u - a.u) * part, a.v + (b.v - a.v) * part});
                }
            }
            piece = std::move(inside);
            if (piece.size() < 3) {
                return;
            }
        }
        Indices numbers;
        for (const StripCorner& corner : piece) {
            const float by_1 = areaOf(flat(corners[2]), flat(corners[0]), corner.place) / area, by_2 = areaOf(flat(corners[0]), flat(corners[1]), corner.place) / area;
            const float height = corners[0].z + (corners[1].z - corners[0].z) * by_1 + (corners[2].z - corners[0].z) * by_2;
            numbers.push_back(add({corner.place.x, corner.place.y, height + LINE_ABOVE_ROAD}, corner.u, corner.v, lightInMouth(mouth, corner.place, is_start)));
        }
        const bool is_clockwise = areaOf(piece[0].place, piece[1].place, piece[2].place) + areaOf(piece[0].place, piece[piece.size() - 2].place, piece.back().place) < 0;
        for (std::size_t i = 1; i + 1 < numbers.size(); i++) {
            indices.insert(indices.end(), {numbers[0], numbers[is_clockwise ? i + 1 : i], numbers[is_clockwise ? i : i + 1]});
        }
    }
    Light lightInMouth(const RoadMouth& mouth, const Vec2f& place, bool is_start) const {
        const float ahead = RR_vec2Dot(RR_vec2Sub(place, mouth.place), mouth.out);
        return lightAt(is_start ? ahead - mouth.depth : m_shape.length + mouth.depth - ahead);
    }

    // The ground that a piece of a bank ends in.
    std::optional<GroundPicture> groundBeside(const Vec2f& foot, float height) const {
        const std::optional<WorldHit> hit = standsOn(m_map, foot.x, foot.y, height);
        const bool is_ground = hit && !hit->part->texture.empty() && hit->part->surface != Surface::BUILDING && !groundRoadOf(hit->part->texture).is_road;
        return is_ground ? hit->picture() : std::nullopt;
    }

    void addBanks(bool is_left) {
        struct Bank {
            Vec3f edge;
            Vec2f out;
            const RoadSection::Side* side;
            Vec2f placeAt(float part) const { return {edge.x + out.x * side->run * part, edge.y + out.y * side->run * part}; }
        };
        const auto bankOf = [&](const RoadRow& row) { return is_left ? Bank{row.across.front(), row.left_out, &row.left} : Bank{row.across.back(), row.right_out, &row.right}; };
        std::vector<std::optional<GroundPicture>> grounds;
        for (std::size_t i = 0; i + 1 < m_rows.size(); i++) {
            const Bank a = bankOf(m_rows[i]), b = bankOf(m_rows[i + 1]);
            const Vec2f foot = {(a.placeAt(1).x + b.placeAt(1).x) / 2, (a.placeAt(1).y + b.placeAt(1).y) / 2};
            grounds.push_back(groundBeside(foot, std::max(a.edge.z, b.edge.z)));
        }
        // Where there is none, as beside a bridge, it is that of a piece before or behind it.
        const auto fill = [](auto first, auto last) {
            for (auto next = first; next != last; ++next) {
                *next = *next || next == first ? *next : *std::prev(next);
            }
        };
        fill(grounds.begin(), grounds.end());
        fill(grounds.rbegin(), grounds.rend());
        std::map<std::pair<std::size_t, std::size_t>, Vec3f> normals;  // by row and corner: pieces with other pictures have corners of their own
        const std::size_t first_vertex = m_mesh.vertices.size();
        std::vector<std::pair<std::size_t, std::size_t>> places;
        for (std::size_t i = 0; i + 1 < m_rows.size(); i++) {
            GroundPicture ground = grounds[i].value_or(GroundPicture());
            if (!grounds[i]) {
                ground.u_way = {0.125f, 0};
                ground.v_way = {0, -0.125f};
                ground.color = ground.darkest = ground.brightest = {180, 180, 180};
            }
            const std::array<Bank, 2> banks = {bankOf(m_rows[i]), bankOf(m_rows[i + 1])};
            std::array<Indices, 2> numbers;
            const std::array<float, 2> base = ground.placeAt(flat(banks[0].edge));
            for (std::size_t j = 0; j < 2; j++) {
                for (std::size_t corner = 0; corner < SIDE_CORNERS.size(); corner++) {
                    const Vec2f place = banks[j].placeAt(SIDE_CORNERS[corner].out);
                    const std::array<float, 2> uv = ground.placeAt(place);
                    numbers[j].push_back(add({place.x, place.y, sideHeight(*banks[j].side, SIDE_CORNERS[corner].out)}, uv[0] - std::floor(base[0]), uv[1] - std::floor(base[1]), ground.colorAt(place)));
                    places.push_back({i + j, corner});
                }
            }
            Indices& indices = m_banks[ground.texture];
            const std::size_t first = indices.size();
            if (is_left) {
                std::ranges::reverse(numbers[0]);
                std::ranges::reverse(numbers[1]);
            }
            join(numbers[0], numbers[1], indices);
            for (std::size_t j = first; j < indices.size(); j += 3) {
                const Vec3f normal = normalOf(indices[j], indices[j + 1], indices[j + 2]);
                for (std::size_t k = j; k < j + 3; k++) {
                    Vec3f& sum = normals[places[indices[k] - first_vertex]];
                    sum = RR_vec3Add(sum, normal);
                }
            }
        }
        for (std::size_t i = 0; i < places.size(); i++) {
            m_mesh.vertices[first_vertex + i].normal = normals[places[i]];
        }
        m_with_normals = m_mesh.vertices.size();
    }

    Vec3f normalOf(std::uint32_t a, std::uint32_t b, std::uint32_t c) const {
        const Vec3f& corner = m_mesh.vertices[a].position;
        return RR_vec3Cross(RR_vec3Sub(m_mesh.vertices[b].position, corner), RR_vec3Sub(m_mesh.vertices[c].position, corner));
    }

    // Of all but the banks. Where the lanes and a mouth meet, both have the same ones, or one would see the seam.
    void finishNormals() {
        const auto keyOf = [&](std::uint32_t corner) {
            const Vec3f& place = m_mesh.vertices[corner].position;
            return std::array{place.x, place.y, place.z};
        };
        std::map<std::array<float, 3>, Vec3f> sums;
        for (std::size_t i = 0; i + 2 < m_mesh.indices.size(); i += 3) {
            const std::uint32_t* const corners = &m_mesh.indices[i];
            const Vec3f normal = normalOf(corners[0], corners[1], corners[2]);
            for (std::size_t j = 0; j < 3 && corners[0] >= m_with_normals; j++) {
                Vec3f& sum = sums[keyOf(corners[j])];
                sum = RR_vec3Add(sum, normal);
            }
        }
        for (std::size_t i = m_with_normals; i < m_mesh.vertices.size(); i++) {
            m_mesh.vertices[i].normal = sums[keyOf(static_cast<std::uint32_t>(i))];
        }
        for (Vertex& vertex : m_mesh.vertices) {
            RR_vec3Normalize(vertex.normal);
            vertex.normal = vertex.normal.z > 0.05f ? vertex.normal : Vec3f{0, 0, 1};  // folded in a sharp bend
        }
    }

    const WorldMap& m_map;
    const WorldRoad& m_road;
    const RoadShape& m_shape;
    RoadLook m_look;
    std::vector<RoadRow> m_rows;
    std::map<TextId, Indices> m_banks;
    std::size_t m_with_normals = 0;  // so many vertices have theirs
    RoadMesh m_mesh;
};

}  // namespace

RoadMesh meshOfRoad(const WorldMap& map, const WorldRoad& road, const RoadShape& shape) { return shape.sections.size() < 2 ? RoadMesh() : RoadMeshMaker(map, road, shape).make(); }
