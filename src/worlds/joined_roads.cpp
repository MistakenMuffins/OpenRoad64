#include "joined_roads.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "game/race/bezier2.hpp"
#include "road_maker.hpp"

namespace {

// From one point of a road to the next. `node` and `control` have the widths and all else that the network keeps there.
struct Piece {
    Bezier2 curve;
    RoadNode node, control;
};

// Where a road is cut, or one of its ends: the curve and how far along it.
struct Cut {
    std::size_t curve = 0;
    float t = 0;
    bool operator==(const Cut&) const = default;
};
bool isBefore(const Cut& a, const Cut& b) { return a.curve != b.curve ? a.curve < b.curve : a.t < b.t; }

struct Line {
    std::vector<Piece> pieces;
    RoadNode last;
    RoadNode start_junction, end_junction;
    std::optional<Piece> before, behind;  // more road beyond its ends
    bool is_added = false;
    std::vector<Cut> cuts;
    int first_road = 0;  // its number in the new network; the pieces between the cuts follow

    float length() const { return lengthTo({pieces.size(), 0}); }
    float lengthTo(const Cut& cut) const {
        float sum = 0;
        for (std::size_t i = 0; i < std::min(cut.curve, pieces.size()); i++) {
            sum += RR_bezier2LengthRough(pieces[i].curve);
        }
        return cut.curve < pieces.size() ? sum + cut.t * RR_bezier2LengthRough(pieces[cut.curve].curve) : sum;
    }
    // Not beyond its ends.
    Cut cutAt(float dist) const {
        for (std::size_t i = 0; i < pieces.size(); i++) {
            const float length = RR_bezier2LengthRough(pieces[i].curve);
            if (dist < length) {
                return {i, std::max(dist / length, 0.0f)};
            }
            dist -= length;
        }
        return {pieces.size(), 0};
    }
    Vec2f pointAt(const Cut& cut) const { return cut.curve < pieces.size() ? RR_bezier2Point(pieces[cut.curve].curve, cut.t) : pieces.back().curve.b; }
};

// The end of a line, or a place where it is cut: there other roads may begin.
struct Place {
    std::size_t line = 0;
    Cut cut;
};

// A short road that leads from one place to another.
struct Corner {
    Place from, to;
    Bezier2 curve;
    RoadNode node;
};

Vec2f between(const Vec2f& a, const Vec2f& b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }
Bezier2 firstPart(const Bezier2& curve, float t) {
    return {curve.a, RR_bezier2Point(curve, t), between(curve.a, curve.c, t)};
}
Bezier2 lastPart(const Bezier2& curve, float t) {
    return {RR_bezier2Point(curve, t), curve.b, between(curve.c, curve.b, t)};
}

std::vector<Line> linesOf(const RoadNetwork& roads) {
    std::vector<Line> lines;
    const auto node = [&](int number) { return roads.nodes[static_cast<std::size_t>(number)]; };
    const auto pos = [&](int number) { return Vec2f{node(number).x, node(number).y}; };
    for (std::size_t i = 0; i + 1 < roads.ends.size(); i += 2) {
        const int first = roads.ends[i], last = roads.ends[i + 1];
        Line& line = lines.emplace_back();
        for (int number = first; number + 2 <= last; number += 2) {
            line.pieces.push_back({{pos(number), pos(number + 2), pos(number + 1)}, node(number), node(number + 1)});
        }
        line.last = node(last);
        line.start_junction = node(first - 1);
        line.end_junction = node(last + 1);
    }
    return lines;
}

Line lineOf(const RoadShape& shape) {
    Line line;
    line.is_added = true;
    line.last = line.start_junction = line.end_junction = nodeOfWidth(shape.half_width * 2);
    line.start_junction.type = line.end_junction.type = RoadNodeType::JUNCTION;
    for (const Bezier2& curve : shape.curves) {
        line.pieces.push_back({curve, line.last, line.last});
    }
    return line;
}

class Joiner {
public:
    Joiner(const RoadNetwork& game, std::span<const LaidRoad> laid) : m_lines(linesOf(game)), m_game_lines(m_lines.size()) {
        for (const LaidRoad& road : laid) {
            if (!road.shape->curves.empty()) {
                m_lines.push_back(lineOf(*road.shape));
                m_shapes.push_back(road.shape.get());
            }
        }
        for (std::size_t i = 0; i < m_shapes.size(); i++) {
            const std::size_t line = m_game_lines + i;
            if (m_shapes[i]->is_loop) {
                m_meetings.push_back({startOf(line), endOf(line)});
            } else {
                joinEnd(line, false);
                joinEnd(line, true);
            }
        }
    }

    JoinedRoads run() {
        for (Line& line : m_lines) {
            line.first_road = static_cast<int>(m_network.ends.size() / 2);
            addLine(line);
        }
        keepGameJunctions();
        for (const Corner& corner : m_corners) {
            const int road = static_cast<int>(m_network.ends.size() / 2);
            begin();
            add(corner.node, RoadNodeType::ROAD_START, corner.curve.a);
            add(corner.node, RoadNodeType::CONTROL_POINT, corner.curve.c);
            finish(corner.node, corner.curve.b, true);
            meet(corner.from, road * 2);
            meet(corner.to, road * 2 + 1);
        }
        for (const auto& [a, b] : m_meetings) {
            for (const int end : endsAt(b)) {
                meet(a, end);
            }
        }
        return {std::make_shared<const RoadNetwork>(std::move(m_network)), std::move(m_is_added), std::move(m_free_ends)};
    }

private:
    Place startOf(std::size_t line) const { return {line, {0, 0}}; }
    Place endOf(std::size_t line) const { return {line, {m_lines[line].pieces.size(), 0}}; }

    // --- Where the drawn roads end ---

    void joinEnd(std::size_t line, bool is_end) {
        constexpr float FROM_EDGE = 25, FROM_FREE_END = 15;  // metres to the middle of the other road
        const RoadShape& shape = *m_shapes[line - m_game_lines];
        const std::optional<RoadMouth>& mouth = is_end ? shape.end_mouth : shape.start_mouth;
        const Bezier2 curve = is_end ? shape.curves.back() : shape.curves.front();
        const Vec2f end = is_end ? curve.b : curve.a;
        Vec2f out = RR_bezier2Tangent(curve, is_end ? 1.0f : 0.0f);  // away from this road
        out = is_end ? out : Vec2f{-out.x, -out.y};
        std::optional<Place> other;
        float least = mouth ? FROM_EDGE : FROM_FREE_END;
        const Vec2f from = mouth ? mouth->place : end;
        for (std::size_t i = 0; i < m_lines.size(); i++) {
            for (std::size_t number = 0; i != line && number < m_lines[i].pieces.size(); number++) {
                const Bezier2& there = m_lines[i].pieces[number].curve;
                if (RR_bezier2DistanceRough(there, from) >= least) {
                    continue;
                }
                const float t = nearestOn(there, from);
                if (const float dist = RR_vec2Distance(RR_bezier2Point(there, t), from); dist < least) {
                    least = dist;
                    other = Place{i, {number, t}};
                }
            }
        }
        if (other) {
            joinTo(is_end ? endOf(line) : startOf(line), end, *other);
        } else {
            goFurther(m_lines[line], is_end, end, out);
            m_free_ends.push_back(end);
        }
    }

    // Where nothing goes on. The riders look for their way behind a finish too, and stand in rows before a start.
    static void goFurther(Line& line, bool is_end, const Vec2f& end, const Vec2f& out) {
        constexpr float HALF = 50;
        const Vec2f middle = {end.x + out.x * HALF, end.y + out.y * HALF}, far = {end.x + out.x * 2 * HALF, end.y + out.y * 2 * HALF};
        (is_end ? line.behind : line.before) = Piece{is_end ? Bezier2{end, far, middle} : Bezier2{far, end, middle}, line.last, line.last};
    }

    // Round the corner to either side, or straight on where the other road ends too.
    void joinTo(const Place& end, const Vec2f& from, const Place& other) {
        constexpr float SHORTEST = 15, LONGEST = 30;  // metres along the other road
        const Line& line = m_lines[other.line];
        const Vec2f crossing = line.pointAt(other.cut);
        const float round = std::clamp(RR_vec2Distance(from, crossing), SHORTEST, LONGEST);
        const float dist = line.lengthTo(other.cut);
        const float length = line.length();
        const bool goes_on_before = leadsOn(line.start_junction, other.line, 0), goes_on_behind = leadsOn(line.end_junction, other.line, 1);
        const bool is_at_end = (dist <= SHORTEST && !goes_on_before) || (length - dist <= SHORTEST && !goes_on_behind);
        for (const float side : {-1.0f, 1.0f}) {
            const float left = side < 0 ? dist : length - dist;
            if (is_at_end && left > SHORTEST) {
                continue;  // one gets there from the end
            }
            const Place to = left > round + SHORTEST ? cutAt(other.line, dist + side * round) : side < 0 ? startOf(other.line) : endOf(other.line);
            const Vec2f there = line.pointAt(to.cut);
            const auto isBack = [&](const Corner& corner) { return isSame(corner.from, to) && isSame(corner.to, end); };
            if (std::ranges::any_of(m_corners, isBack)) {
                continue;  // two ends that meet
            }
            RoadNode node = line.last;
            node.type = RoadNodeType::POINT;
            node.left_width = std::min({line.last.left_width, m_lines[end.line].last.left_width});
            node.right_width = node.left_width;
            node.lanes = 0;
            node.flags = 0;
            m_corners.push_back({end, to, {from, there, left > round + SHORTEST ? crossing : between(from, there, 0.5f)}, node});
        }
    }

    static bool isSame(const Place& a, const Place& b) { return a.line == b.line && a.cut == b.cut; }
    // Whether anything but this road itself begins at its junction.
    static bool leadsOn(const RoadNode& junction, std::size_t line, int side) {
        return std::ranges::any_of(junction.next_roads, [&](int end) { return end != static_cast<int>(line) * 2 + side; });
    }

    Place cutAt(std::size_t number, float dist) {
        constexpr float SAME = 2;  // metres
        Line& line = m_lines[number];
        for (const Cut& cut : line.cuts) {
            if (std::fabs(line.lengthTo(cut) - dist) < SAME) {
                return {number, cut};
            }
        }
        Cut cut = line.cutAt(dist);
        // Not a hair's breadth from a point, or a piece would have no length.
        constexpr float LEAST_PART = 0.1f;
        cut.t = std::clamp(cut.t, LEAST_PART, 1 - LEAST_PART);
        line.cuts.push_back(cut);
        return {number, cut};
    }

    static float nearestOn(const Bezier2& curve, const Vec2f& place) {
        constexpr int PARTS = 16, HALVINGS = 8;
        const auto away = [&](float t) { return RR_vec2Distance(RR_bezier2Point(curve, t), place); };
        float best = 0;
        for (int i = 1; i <= PARTS; i++) {
            const float t = static_cast<float>(i) / PARTS;
            best = away(t) < away(best) ? t : best;
        }
        float step = 0.5f / PARTS;
        for (int i = 0; i < HALVINGS; i++, step /= 2) {
            for (const float t : {std::max(best - step, 0.0f), std::min(best + step, 1.0f)}) {
                best = away(t) < away(best) ? t : best;
            }
        }
        return best;
    }

    // --- The new network ---

    void begin() {
        RoadNode& junction = m_network.nodes.emplace_back();
        junction.type = RoadNodeType::JUNCTION;
        m_network.ends.push_back(static_cast<int>(m_network.nodes.size()));
    }
    void add(RoadNode node, RoadNodeType type, const Vec2f& place) {
        node.type = type;
        node.x = place.x;
        node.y = place.y;
        node.next_roads.clear();
        m_network.nodes.push_back(std::move(node));
    }
    void finish(const RoadNode& node, const Vec2f& place, bool is_added) {
        add(node, RoadNodeType::ROAD_END, place);
        m_network.ends.push_back(static_cast<int>(m_network.nodes.size()) - 1);
        add(node, RoadNodeType::JUNCTION, place);
        const auto first = static_cast<std::size_t>(m_network.ends[m_network.ends.size() - 2]);
        m_network.nodes[first - 1].x = m_network.nodes[first].x;
        m_network.nodes[first - 1].y = m_network.nodes[first].y;
        m_is_added.push_back(is_added);
    }

    void addLine(Line& line) {
        std::ranges::sort(line.cuts, isBefore);
        begin();
        std::size_t next_cut = 0;
        RoadNodeType type = RoadNodeType::ROAD_START;
        const auto add_piece = [&](const Piece& piece, const Bezier2& curve) {
            add(piece.node, type, curve.a);
            add(piece.control, RoadNodeType::CONTROL_POINT, curve.c);
            type = RoadNodeType::POINT;
        };
        if (line.before) {
            add_piece(*line.before, line.before->curve);
        }
        for (std::size_t i = 0; i < line.pieces.size(); i++) {
            const Piece& piece = line.pieces[i];
            Bezier2 curve = piece.curve;
            float from = 0;
            for (; next_cut < line.cuts.size() && line.cuts[next_cut].curve == i; next_cut++) {
                const float cut = line.cuts[next_cut].t;
                const float t = (cut - from) / (1 - from);
                const Bezier2 before = firstPart(curve, t);
                add_piece(piece, before);
                finish(piece.node, before.b, line.is_added);
                const int road = static_cast<int>(m_network.ends.size() / 2);
                begin();
                next(road * 2 - 1).push_back(road * 2);
                next(road * 2).push_back(road * 2 - 1);
                curve = lastPart(curve, t);
                from = cut;
                type = RoadNodeType::ROAD_START;
            }
            add_piece(piece, curve);
        }
        if (line.behind) {
            add_piece(*line.behind, line.behind->curve);
        }
        finish(line.last, line.behind ? line.behind->curve.b : line.pieces.empty() ? Vec2f{line.last.x, line.last.y} : line.pieces.back().curve.b, line.is_added);
    }

    // The roads that begin where this end is.
    std::vector<int>& next(int end) {
        const int node = m_network.ends[static_cast<std::size_t>(end)] + (end % 2 == 0 ? -1 : 1);
        return m_network.nodes[static_cast<std::size_t>(node)].next_roads;
    }

    // The ends of the roads at a place of a line: two where it is cut.
    std::vector<int> endsAt(const Place& place) const {
        const Line& line = m_lines[place.line];
        const int first = line.first_road * 2;
        if (const auto cut = std::ranges::find(line.cuts, place.cut); cut != line.cuts.end()) {
            const int number = static_cast<int>(cut - line.cuts.begin());
            return {first + number * 2 + 1, first + number * 2 + 2};
        }
        return {place.cut == Cut{0, 0} ? first : first + static_cast<int>(line.cuts.size()) * 2 + 1};
    }

    void link(int from, int to) {
        std::vector<int>& roads = next(from);
        if (from != to && std::ranges::find(roads, to) == roads.end()) {
            roads.push_back(to);
        }
    }

    // From now on this road begins there too.
    void meet(const Place& place, int end) {
        for (const int here : endsAt(place)) {
            std::vector<int> all = next(here);
            all.push_back(here);
            for (const int other : all) {
                link(other, end);
                link(end, other);
            }
        }
    }

    // The game's own junctions, with the new numbers.
    void keepGameJunctions() {
        for (std::size_t i = 0; i < m_game_lines; i++) {
            for (const bool is_end : {false, true}) {
                std::vector<int>& roads = next(endsAt(is_end ? endOf(i) : startOf(i)).front());
                for (const int old : (is_end ? m_lines[i].end_junction : m_lines[i].start_junction).next_roads) {
                    if (old >= 0 && static_cast<std::size_t>(old / 2) < m_game_lines) {
                        const auto other = static_cast<std::size_t>(old / 2);
                        roads.push_back(endsAt(old % 2 == 0 ? startOf(other) : endOf(other)).front());
                    }
                }
            }
        }
    }

    std::vector<Line> m_lines;  // the game's come first
    std::size_t m_game_lines;
    std::vector<const RoadShape*> m_shapes;  // of the others
    std::vector<Corner> m_corners;
    std::vector<std::pair<Place, Place>> m_meetings;
    RoadNetwork m_network;
    std::vector<bool> m_is_added;
    std::vector<Vec2f> m_free_ends;
};

}  // namespace

JoinedRoads joinRoads(const RoadNetwork& game, std::span<const LaidRoad> laid) { return Joiner(game, laid).run(); }
