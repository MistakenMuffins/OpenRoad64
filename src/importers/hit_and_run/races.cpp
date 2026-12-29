#include "races.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <queue>
#include <string_view>

using namespace p3d;

namespace {

constexpr float FOREVER = std::numeric_limits<float>::max();
constexpr float SHORTEST = 320;            // metres: with less it is no race for us
constexpr float NARROWEST = 8, WIDEST = 20;
constexpr float POINT_DISTANCE = 12;       // metres between the points of a race
constexpr std::size_t MOST_POINTS = 480;
constexpr int SMOOTHINGS = 3;
constexpr float FARTHEST_FROM_ROAD = 60;   // what must be collected further away is on a short cut

// --- The roads ---

struct Street {
    std::string start, end;  // the names of its crossings
    std::vector<Vec3f> inner, outer;  // its two edges. The road for the other way has the same inner one
    float width() const {
        float sum = 0;
        for (std::size_t i = 0; i < inner.size(); i++) {
            sum += RR_vec3Distance(inner[i], outer[i]);
        }
        return inner.empty() ? 0 : sum / static_cast<float>(inner.size());
    }
};

struct Piece {
    std::array<Vec3f, 4> corners;  // inner start, inner end, outer end, outer start
    Vec3f start() const { return RR_vec3Scale(RR_vec3Add(corners[0], corners[3]), 0.5f); }
    Vec3f end() const { return RR_vec3Scale(RR_vec3Add(corners[1], corners[2]), 0.5f); }
};

struct RoadMap {
    std::map<std::string, Vec3f> crossings;
    std::vector<Street> streets;
};

RoadMap readRoads(const Level& level, bool with_short_cuts) {
    RoadMap map;
    std::map<std::string, std::array<Vec3f, 4>> shapes;
    for (const File& file : level.files()) {
        for (const Chunk& chunk : file.chunks()) {
            Reader reader(chunk.data);
            if (chunk.kind == ROAD_SHAPE) {
                const std::string name = reader.name();
                reader.take(12);
                const Vec3f a = reader.vec(), b = reader.vec(), c = reader.vec();
                shapes[name] = {Vec3f{}, a, b, c};
            } else if (chunk.kind == CROSSING) {
                const std::string name = reader.name();
                map.crossings[name] = reader.vec();
            }
        }
    }
    for (const File& file : level.files()) {
        for (const Chunk& chunk : file.chunks()) {
            if (chunk.kind != ROAD) {
                continue;
            }
            Reader reader(chunk.data);
            reader.name();
            reader.u32();
            Street street;
            street.start = reader.name();
            street.end = reader.name();
            const auto from = map.crossings.find(street.start);
            constexpr std::uint32_t SHORT_CUT = 1 << 16;  // through gardens and garages
            reader.u32();
            const bool is_short_cut = (reader.u32() & SHORT_CUT) != 0;
            if (from == map.crossings.end() || !map.crossings.contains(street.end) || (is_short_cut && !with_short_cuts)) {
                continue;
            }
            std::vector<Piece> pieces;
            for (const Chunk& part : chunk.parts) {
                if (part.kind != ROAD_PIECE) {
                    continue;
                }
                Reader values(part.data);
                values.name();
                const auto shape = shapes.find(values.name());
                const Matrix place = readMatrix(values), scale = readMatrix(values), both = scale.then(place);
                if (shape != shapes.end()) {
                    Piece& piece = pieces.emplace_back();
                    std::ranges::transform(shape->second, piece.corners.begin(), [&](const Vec3f& corner) { return both.place(corner); });
                }
            }
            // They aren't in order.
            Vec3f here = from->second;
            while (!pieces.empty()) {
                const auto next = std::ranges::min_element(pieces, {}, [&](const Piece& piece) { return RR_vec3DistanceSq(piece.start(), here); });
                street.inner.push_back(next->corners[0]);
                street.outer.push_back(next->corners[3]);
                if (pieces.size() == 1) {
                    street.inner.push_back(next->corners[1]);
                    street.outer.push_back(next->corners[2]);
                }
                here = next->end();
                pieces.erase(next);
            }
            if (!street.inner.empty()) {
                map.streets.push_back(std::move(street));
            }
        }
    }
    return map;
}

float distanceToLine(const Vec3f& place, const std::vector<Vec3f>& line) {
    float nearest = FOREVER;
    for (std::size_t i = 0; i + 1 < line.size(); i++) {
        const Vec3f way = RR_vec3Sub(line[i + 1], line[i]);
        const float part = std::clamp(RR_vec3Dot(RR_vec3Sub(place, line[i]), way) / std::max(RR_vec3LengthSq(way), 1e-6f), 0.0f, 1.0f);
        nearest = std::min(nearest, RR_vec3Distance(place, RR_vec3Add(line[i], RR_vec3Scale(way, part))));
    }
    return nearest;
}

// --- The way over them ---

class RoadGraph {
public:
    explicit RoadGraph(const RoadMap& map) {
        std::map<std::string, std::size_t> crossings;
        for (const auto& [name, place] : map.crossings) {
            crossings[name] = addNode(place, 0);
        }
        std::vector<bool> is_done(map.streets.size());
        for (std::size_t i = 0; i < map.streets.size(); i++) {
            if (is_done[i]) {
                continue;
            }
            const Street& street = map.streets[i];
            const auto other = std::ranges::find_if(map.streets, [&](const Street& back) {
                constexpr float SAME = 2;
                return back.start == street.end && back.end == street.start && &back != &street &&
                       std::ranges::all_of(street.inner, [&](const Vec3f& place) { return distanceToLine(place, back.inner) < SAME; });
            });
            float width = street.width();
            std::vector<Vec3f> line = street.inner;
            if (other != map.streets.end()) {
                is_done[static_cast<std::size_t>(other - map.streets.begin())] = true;
                width += other->width();
            } else {
                for (std::size_t k = 0; k < line.size(); k++) {
                    line[k] = RR_vec3Scale(RR_vec3Add(street.inner[k], street.outer[k]), 0.5f);
                }
            }
            addLine(crossings[street.start], crossings[street.end], line, width);
        }
    }

    std::size_t nearest(const Vec3f& place) const {
        std::size_t best = 0;
        float distance = FOREVER;
        for (std::size_t i = 0; i < m_nodes.size(); i++) {
            if (const float here = RR_vec3DistanceSq(m_nodes[i].place, place); here < distance && !m_nodes[i].next.empty()) {
                distance = here;
                best = i;
            }
        }
        return best;
    }
    const Vec3f& placeOf(std::size_t node) const { return m_nodes[node].place; }
    float widthAt(std::size_t node) const { return m_nodes[node].width; }

    // The nodes behind `from` up to `to`. Whoever came from `before` doesn't like to turn around. Empty if there is no way.
    std::vector<std::size_t> way(std::size_t from, std::size_t to, std::size_t before) const {
        constexpr float TURNING_AROUND = 200;  // metres
        std::vector<float> distances(m_nodes.size(), FOREVER);
        std::vector<std::size_t> came_from(m_nodes.size(), m_nodes.size());
        std::priority_queue<std::pair<float, std::size_t>, std::vector<std::pair<float, std::size_t>>, std::greater<>> open;
        distances[from] = 0;
        open.emplace(0.0f, from);
        while (!open.empty()) {
            const auto [distance, node] = open.top();
            open.pop();
            if (distance > distances[node] || node == to) {
                continue;
            }
            for (const std::size_t next : m_nodes[node].next) {
                const float there = distance + RR_vec3Distance(m_nodes[node].place, m_nodes[next].place) + (node == from && next == before ? TURNING_AROUND : 0);
                if (there < distances[next]) {
                    distances[next] = there;
                    came_from[next] = node;
                    open.emplace(there, next);
                }
            }
        }
        std::vector<std::size_t> nodes;
        for (std::size_t node = to; node != from; node = came_from[node]) {
            if (node == m_nodes.size()) {
                return {};
            }
            nodes.push_back(node);
        }
        std::ranges::reverse(nodes);
        return nodes;
    }

private:
    struct Node {
        Vec3f place;
        float width;  // 0 on a crossing
        std::vector<std::size_t> next;
    };
    std::size_t addNode(const Vec3f& place, float width) {
        m_nodes.push_back({place, width, {}});
        return m_nodes.size() - 1;
    }
    void addLine(std::size_t start, std::size_t end, const std::vector<Vec3f>& line, float width) {
        constexpr float STEP = 6;
        std::size_t before = start;
        const auto add = [&](std::size_t node) {
            m_nodes[before].next.push_back(node);
            m_nodes[node].next.push_back(before);
            before = node;
        };
        for (std::size_t i = 0; i < line.size(); i++) {
            const Vec3f way = i + 1 < line.size() ? RR_vec3Sub(line[i + 1], line[i]) : Vec3f{};
            const int steps = std::max(1, static_cast<int>(RR_vec3Length(way) / STEP));
            for (int step = 0; step < steps; step++) {
                add(addNode(RR_vec3Add(line[i], RR_vec3Scale(way, static_cast<float>(step) / static_cast<float>(steps))), width));
            }
        }
        add(end);
    }

    std::vector<Node> m_nodes;
};

// Where the way runs into a side road and straight back again, that part is left out.
void removeSpurs(std::vector<std::size_t>& nodes, bool is_loop) {
    for (std::size_t i = 0; i < nodes.size();) {
        const std::size_t count = nodes.size();
        if (count < 3) {
            return;
        }
        const std::size_t next = (i + 1) % count, after = (i + 2) % count;
        const bool is_inside = is_loop || i + 2 < count;
        if (is_inside && (nodes[i] == nodes[next] || nodes[i] == nodes[after])) {
            nodes.erase(nodes.begin() + static_cast<std::ptrdiff_t>(next));
            i = i > 2 ? i - 2 : 0;
        } else {
            i++;
        }
    }
}

// The same for a way that goes there on one side of the road and back on the other: what has to be collected there lies on a
// short cut that isn't a road, and nobody can turn around in the middle of a race.
void removeHairpins(std::vector<Vec3f>& line) {
    constexpr float WIDTH = 12, TIP = 45;  // metres
    const auto isBeside = [&](std::size_t a, std::size_t b) {
        const Vec3f there = RR_vec3Sub(line[a + 1], line[a]), back = RR_vec3Sub(line[b], line[b - 1]);
        return RR_vec3Distance(line[a], line[b]) < WIDTH && RR_vec3Dot(there, back) < -0.7f * RR_vec3Length(there) * RR_vec3Length(back);
    };
    for (std::size_t i = 0; i + 2 < line.size(); i++) {
        float passed = RR_vec3Distance(line[i], line[i + 1]);
        for (std::size_t k = i + 2; k < line.size() && passed < TIP; k++) {
            passed += RR_vec3Distance(line[k - 1], line[k]);
            if (!isBeside(i, k)) {
                continue;
            }
            std::size_t first = i, last = k;
            while (first > 0 && last + 1 < line.size() && (isBeside(first - 1, last) || isBeside(first, last + 1) || isBeside(first - 1, last + 1))) {
                const bool is_far_ahead = isBeside(first, last + 1), is_far_behind = isBeside(first - 1, last);
                first -= !is_far_ahead || is_far_behind ? 1 : 0;
                last += !is_far_behind || is_far_ahead ? 1 : 0;
            }
            line.erase(line.begin() + static_cast<std::ptrdiff_t>(first) + 1, line.begin() + static_cast<std::ptrdiff_t>(last) + 1);
            i = first > 0 ? first - 1 : 0;
            break;
        }
    }
}

float lengthOf(const std::vector<Vec3f>& line, bool is_loop) {
    float length = 0;
    for (std::size_t i = 0; i + (is_loop ? 0 : 1) < line.size(); i++) {
        length += RR_vec3Distance(line[i], line[(i + 1) % line.size()]);
    }
    return length;
}

// Points in even distances, on a line whose corners are rounded.
std::vector<Vec3f> rounded(std::vector<Vec3f> line, bool is_loop) {
    const float length = lengthOf(line, is_loop);
    const std::size_t count = std::clamp<std::size_t>(static_cast<std::size_t>(length / POINT_DISTANCE), 4, MOST_POINTS);
    if (is_loop) {
        line.push_back(line.front());
    }
    std::vector<Vec3f> points;
    const float step = length / static_cast<float>(is_loop ? count : count - 1);
    float passed = 0;
    for (std::size_t i = 0; i + 1 < line.size() && points.size() < count; i++) {
        const float here = RR_vec3Distance(line[i], line[i + 1]);
        for (float wanted = static_cast<float>(points.size()) * step; points.size() < count && wanted < passed + here; wanted = static_cast<float>(points.size()) * step) {
            points.push_back(RR_vec3Add(line[i], RR_vec3Scale(RR_vec3Sub(line[i + 1], line[i]), (wanted - passed) / here)));
        }
        passed += here;
    }
    if (!is_loop && points.size() < count) {
        points.push_back(line.back());
    }
    for (int round = 0; round < SMOOTHINGS; round++) {
        const std::vector<Vec3f> old = points;
        for (std::size_t i = 0; i < old.size(); i++) {
            if (is_loop || (i > 0 && i + 1 < old.size())) {
                const Vec3f sides = RR_vec3Add(old[(i + old.size() - 1) % old.size()], old[(i + 1) % old.size()]);
                points[i] = RR_vec3Add(RR_vec3Scale(old[i], 0.5f), RR_vec3Scale(sides, 0.25f));
            }
        }
    }
    return points;
}

// A loop can begin anywhere: where the road is straight, as the riders stand in rows before the start.
void startOnStraight(std::vector<Vec3f>& loop) {
    constexpr std::size_t BEHIND = 5, AHEAD = 4;  // points
    if (loop.size() <= BEHIND + AHEAD) {
        return;
    }
    std::size_t best = 0;
    float most = 0;
    for (std::size_t i = 0; i < loop.size(); i++) {
        const Vec3f &from = loop[(i + loop.size() - BEHIND) % loop.size()], &to = loop[(i + AHEAD) % loop.size()];
        if (const float reach = std::hypot(to.x - from.x, to.z - from.z); reach > most + 0.5f) {
            most = reach;
            best = i;
        }
    }
    std::ranges::rotate(loop, loop.begin() + static_cast<std::ptrdiff_t>(best));
}

// --- The game's scripts ---

std::string scriptOf(GameDisc& disc, const std::string& name) {
    if (!disc.has(name)) {
        return "";
    }
    const std::vector<std::uint8_t> bytes = disc.read(name);
    std::string script;
    bool is_comment = false;
    for (std::size_t i = 0; i < bytes.size(); i++) {
        is_comment = bytes[i] != '\n' && (is_comment || (bytes[i] == '/' && i + 1 < bytes.size() && bytes[i + 1] == '/'));
        if (!is_comment) {
            script.push_back(static_cast<char>(bytes[i]));
        }
    }
    return script;
}

// What stands in the quotes behind each `command(`.
std::vector<std::string> namesBehind(const std::string& script, std::string_view command) {
    std::vector<std::string> names;
    for (std::size_t at = script.find(command); at != std::string::npos; at = script.find(command, at + 1)) {
        const std::size_t open = script.find_first_not_of(" \t(", at + command.size());
        if (open == std::string::npos || script[open] != '"') {
            continue;
        }
        const std::size_t close = script.find('"', open + 1);
        if (close != std::string::npos) {
            names.push_back(script.substr(open + 1, close - open - 1));
        }
    }
    return names;
}

void addLocators(const std::vector<Chunk>& chunks, std::map<std::string, Vec3f>& places) {
    for (const Chunk& chunk : chunks) {
        if (chunk.kind == LOCATOR && chunk.data.size() > 16) {
            places[Reader(chunk.data).name()] = Reader(chunk.data.last(16)).vec();
        }
        addLocators(chunk.parts, places);
    }
}

std::map<std::string, Vec3f> locatorsOf(GameDisc& disc, const std::string& load_script) {
    std::map<std::string, Vec3f> places;
    for (std::string file : namesBehind(load_script, "LoadP3DFile")) {
        std::ranges::transform(file, file.begin(), [](unsigned char c) { return c == '\\' ? '/' : static_cast<char>(std::tolower(c)); });
        if (disc.has(file)) {
            addLocators(File(disc.read(file)).chunks(), places);
        }
    }
    return places;
}

// Over the roads that `graph` has. Null if that is too short for a race.
std::optional<StreetRace> raceOver(const RoadGraph& graph, const std::vector<Vec3f>& stops, bool is_loop) {
    std::vector<std::size_t> nodes;
    for (const Vec3f& stop : stops) {
        const std::size_t node = graph.nearest(stop);
        if (RR_vec3Distance(graph.placeOf(node), stop) < FARTHEST_FROM_ROAD && (nodes.empty() || nodes.back() != node)) {
            nodes.push_back(node);
        }
    }
    if (nodes.size() < 2) {
        return std::nullopt;
    }
    if (is_loop) {
        nodes.push_back(nodes.front());
    }
    std::vector<std::size_t> way = {nodes.front()};
    for (std::size_t i = 0; i + 1 < nodes.size(); i++) {
        const std::vector<std::size_t> part = graph.way(nodes[i], nodes[i + 1], way.size() > 1 ? way[way.size() - 2] : way.front());
        way.insert(way.end(), part.begin(), part.end());
    }
    if (is_loop && way.size() > 1) {
        way.pop_back();  // is the first one again
    }
    removeSpurs(way, is_loop);
    std::vector<Vec3f> line;
    std::vector<float> widths;
    for (const std::size_t node : way) {
        line.push_back(graph.placeOf(node));
        if (graph.widthAt(node) > 0) {
            widths.push_back(graph.widthAt(node));
        }
    }
    removeHairpins(line);
    if (is_loop && !line.empty()) {  // and what lies over the start
        std::ranges::rotate(line, line.begin() + static_cast<std::ptrdiff_t>(line.size() / 2));
        removeHairpins(line);
    }
    if (line.size() < 4 || widths.empty() || lengthOf(line, is_loop) < SHORTEST) {
        return std::nullopt;
    }
    std::ranges::sort(widths);
    StreetRace race;
    race.is_loop = is_loop;
    race.width = std::clamp(widths[widths.size() / 4], NARROWEST, WIDEST);  // most of the way is at least that wide
    race.way = rounded(std::move(line), is_loop);
    if (is_loop) {
        startOnStraight(race.way);
    }
    return race;
}

}  // namespace

std::vector<StreetRace> streetRacesOf(GameDisc& disc, const Level& level, int number) {
    constexpr std::array<const char*, 3> NAMES = {"Time Trial", "Circuit Race", "Checkpoint Race"};
    const RoadGraph streets(readRoads(level, false)), all_ways(readRoads(level, true));
    std::vector<StreetRace> races;
    for (int i = 0; i < static_cast<int>(NAMES.size()); i++) {
        const std::string scripts = std::format("scripts/missions/level0{}/sr{}", number, i + 1);
        const std::string script = scriptOf(disc, scripts + "i.mfk");
        const std::map<std::string, Vec3f> places = locatorsOf(disc, scriptOf(disc, scripts + "l.mfk"));
        const bool is_loop = script.find("SetRaceLaps") != std::string::npos;
        std::vector<std::string> names = namesBehind(script, "AddCollectible");
        if (!is_loop) {
            const std::vector<std::string> starts = namesBehind(script, "SetMissionResetPlayerInCar");
            names.insert(names.begin(), starts.begin(), starts.begin() + (starts.empty() ? 0 : 1));
        }
        std::vector<Vec3f> stops;
        for (const std::string& name : names) {
            if (const auto place = places.find(name); place != places.end()) {
                stops.push_back(place->second);
            }
        }
        std::optional<StreetRace> race = raceOver(streets, stops, is_loop);
        if (!race) {
            race = raceOver(all_ways, stops, is_loop);
        }
        if (race) {
            race->name = NAMES[static_cast<std::size_t>(i)];
            races.push_back(std::move(*race));
        }
    }
    return races;
}
