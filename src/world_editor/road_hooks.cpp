// The World Editor's part for the ends of roads: near another road they snap to its edge, and leave it straight from there.
#include <algorithm>
#include <cmath>

#include "core/lang.hpp"
#include "world_editor.hpp"

namespace {

constexpr float ON_ROAD = 30, BESIDE_ROAD = 8;  // metres to the edge: from the middle of a road, and from beside it

bool isEnd(const WorldRoad& road, std::size_t point) { return !road.is_loop && (point == 0 || point + 1 == road.points.size()); }

// Whether the road is hooked onto the other one, or onto one that is.
bool leansOn(const std::vector<WorldRoad>& roads, const WorldRoad& road, const std::string& other) {
    std::vector<const WorldRoad*> found = {&road};
    for (std::size_t i = 0; i < found.size(); i++) {
        for (const std::optional<RoadHook>* const hook : {&found[i]->start_hook, &found[i]->end_hook}) {
            if (!*hook || (*hook)->road.empty()) {
                continue;
            }
            if ((*hook)->road == other) {
                return true;
            }
            const auto next = std::ranges::find(roads, (*hook)->road, &WorldRoad::name);
            if (next != roads.end() && std::ranges::find(found, &*next) == found.end()) {
                found.push_back(&*next);
            }
        }
    }
    return false;
}

// Where another road leaves the same edge, both would cut each other's lines: then beside it, on the side where the mouse is.
std::optional<MouthPlan> mouthBeside(const WorldMap& map, const std::vector<LaidRoad>& others, std::size_t own, const RoadEdge& edge, float half_width) {
    constexpr float SAME_EDGE = 1, GAP = 0.5f;  // metres
    std::optional<MouthPlan> plan = possibleMouth(map, edge, half_width);
    for (const bool is_moved : {false, true}) {
        for (const LaidRoad& road : others) {
            for (const std::optional<RoadMouth>* const mouth : {&road.shape->start_mouth, &road.shape->end_mouth}) {
                if (!plan || !*mouth || road.number == own) {
                    continue;
                }
                RoadEdge beside = plan->edge();
                const std::vector<Vec3f>& begin = (*mouth)->rows.front().across;
                const float left = beside.nearestTo(begin.front()), right = beside.nearestTo(begin.back());
                const bool is_same = std::max(RR_vec3Distance(beside.pointAt(left), begin.front()), RR_vec3Distance(beside.pointAt(right), begin.back())) < SAME_EDGE;
                if (!is_same || beside.at + plan->reach() <= left || beside.at - plan->reach() >= right) {
                    continue;
                }
                beside.at = beside.at < (left + right) / 2 ? left - plan->reach() - GAP : right + plan->reach() + GAP;
                plan = is_moved || beside.is_end ? std::nullopt : possibleMouth(map, beside, half_width);
            }
        }
    }
    return plan;
}

}  // namespace

std::vector<LaidRoad> WorldEditor::ownLaidRoads() const {
    std::vector<LaidRoad> own;
    std::ranges::copy_if(m_drawing.worlds.laid, std::back_inserter(own), [&](const LaidRoad& road) { return road.mod == m_document.mod(); });
    return own;
}

// The nearest road that an end of the chosen one can leave. `reach` in metres; nothing: as for the mouse.
std::optional<WorldEditor::HookSpot> WorldEditor::hookNear(const Vec3f& place, std::optional<float> reach) const {
    if (!m_selection.road) {
        return std::nullopt;
    }
    const std::vector<WorldRoad>& roads = m_document.world().roads;
    const WorldRoad& road = roads[*m_selection.road];
    const std::vector<LaidRoad> own = ownLaidRoads();
    std::optional<HookSpot> best;
    float least = 1e9f;
    const auto take = [&](const std::optional<RoadEdge>& edge, const std::string& name) {
        const float away = edge ? RR_vec2Distance(RR_vec3ToVec2(edge->pointAt(edge->at)), RR_vec3ToVec2(place)) : least;
        if (away >= least) {
            return;
        }
        // A new road will be as wide as the one that it leaves.
        const float width = road.points.size() < 2 && !road.start_hook ? std::clamp(edge->width, WorldRoad::NARROWEST, WorldRoad::WIDEST) : road.width;
        if (const std::optional<MouthPlan> plan = mouthBeside(m_drawing.assets.world, own, *m_selection.road, *edge, width / 2)) {
            least = away;
            best = {*plan, name};
        }
    };
    for (const LaidRoad& laid : own) {
        if (laid.number != *m_selection.road && laid.number < roads.size() && !leansOn(roads, roads[laid.number], road.name)) {
            take(edgeOfRoad(laid, place, reach.value_or(m_pointed.road == laid.number ? ON_ROAD : BESIDE_ROAD)), laid.name);
        }
    }
    take(edgeOfGame(m_drawing.assets.world, place, reach.value_or(isOnGameRoad(m_drawing.assets.world, place) ? ON_ROAD : BESIDE_ROAD)), "");
    return best;
}

bool WorldEditor::snapsToRoads() const { return m_snaps && (SDL_GetModState() & SDL_KMOD_ALT) == 0; }

// Where the next point would be hooked, or the one that is moved.
void WorldEditor::updateHookMark() {
    m_hook.reset();
    if (m_draws_road && m_selection.road && m_has_pointer && snapsToRoads()) {
        const std::vector<RoadPoint>& points = m_document.world().roads[*m_selection.road].points;
        const std::optional<Vec3f> place = groundUnder(m_pointer);
        constexpr float SHORTEST_ROAD = 30;  // or the second point would be hooked beside the first one
        if (place && (points.empty() || RR_vec3Distance(points.back().position, *place) > SHORTEST_ROAD)) {
            m_hook = hookNear(*place);
        }
    } else if (const std::optional<std::size_t> end = movedEnd()) {
        const WorldRoad& road = m_document.world().roads[*m_selection.road];
        if (*end == 0 ? road.start_hook : road.end_hook) {
            m_hook = hookNear(road.points[*end].position);
        }
    }
}

// The first or last point of a road, if it alone is moved across the ground.
std::optional<std::size_t> WorldEditor::movedEnd() const {
    const bool is_one = m_operation && m_operation->tool == Tool::MOVE && m_operation->axis != Axis::Z && m_selection.road && m_selection.points.size() == 1;
    if (!is_one || !isEnd(m_document.world().roads[*m_selection.road], *m_selection.points.begin())) {
        return std::nullopt;
    }
    return *m_selection.points.begin();
}

// The end that is moved snaps to a road, or lets go of it. `world`: with the point where the mouse has it.
void WorldEditor::snapMovedEnd(WorldFile& world) const {
    const std::optional<std::size_t> end = movedEnd();
    if (!end || !snapsToRoads() || !m_operation->typed.empty()) {
        return;
    }
    WorldRoad& road = world.roads[*m_selection.road];
    const WorldRoad& before = m_operation->before.roads[*m_selection.road];
    if (RR_vec3Distance(road.points[*end].position, before.points[*end].position) == 0) {
        return;  // not moved yet
    }
    if (const std::optional<HookSpot> spot = hookNear(road.points[*end].position)) {
        spot->hook(road, *end == 0, (*end == 0 ? before.start_hook : before.end_hook).value_or(RoadHook()).straight);
    }
}

void WorldEditor::HookSpot::hook(WorldRoad& of, bool is_start, float straight) const {
    const RoadEdge& edge = plan.edge();
    (is_start ? of.points.front() : of.points.back()) = {edge.pointAt(edge.at), 0};
    (is_start ? of.start_hook : of.end_hook) = RoadHook{road, straight};
}

// If the second point is on the other side of the old road, the first one goes there too.
void WorldEditor::turnHook(WorldRoad& road) const {
    if (!road.start_hook || road.points.size() != 2) {
        return;
    }
    constexpr float FURTHER = 2;  // metres beyond the other edge
    const Vec3f from = road.points[0].position, to = road.points[1].position;
    const Vec2f way = {to.x - from.x, to.y - from.y};
    const std::optional<HookSpot> now = hookNear(from);
    if (!now || RR_vec2Dot(way, now->plan.out()) >= 0) {
        return;
    }
    const Vec2f& out = now->plan.out();
    const float across = now->plan.edge().width + FURTHER;
    const std::optional<HookSpot> other = hookNear({from.x - out.x * across, from.y - out.y * across, from.z});
    if (other && RR_vec2Dot(way, other->plan.out()) > 0) {
        other->hook(road, true, road.start_hook->straight);
    }
}

// The next point of a road that is drawn. At its first hook it becomes a road as the one that it leaves, and with a hook at
// its end it is done. False: there is no road to hook it onto.
bool WorldEditor::addHookedPoint() {
    updateHookMark();
    if (!m_hook) {
        return false;
    }
    const HookSpot spot = *m_hook;
    bool is_done = false;
    changeRoad([&](WorldRoad& road) {
        const bool is_start = road.points.empty();
        is_done = !is_start;
        if (!road.start_hook) {
            const RoadEdge& edge = spot.plan.edge();
            road.look = edge.look;
            road.color = edge.look == RoadLook::PAINTED ? edge.paint : road.color;
            road.width = is_start ? std::clamp(std::round(edge.width * 2) / 2, WorldRoad::NARROWEST, WorldRoad::WIDEST) : road.width;
        }
        road.points.emplace_back();
        spot.hook(road, is_start, RoadHook::USUAL);
        turnHook(road);
    });
    if (is_done) {
        stopInHand();
    }
    return true;
}

// With one click: both ends to the roads near them, or, if they already are hooked, both free.
void WorldEditor::hookEnds() {
    if (!m_selection.road || m_document.world().roads[*m_selection.road].points.size() < 2) {
        m_message = langText("world.choose_road");
        return;
    }
    finish(true);
    stopInHand();
    constexpr float REACH = 40;
    const WorldRoad& now = m_document.world().roads[*m_selection.road];
    const bool lets_go = now.start_hook || now.end_hook;
    const std::optional<HookSpot> start = hookNear(now.points.front().position, REACH), end = hookNear(now.points.back().position, REACH);
    if (now.is_loop || (!lets_go && !start && !end)) {
        m_message = langText("world.no_road_near");
        return;
    }
    changeRoad([&](WorldRoad& road) {
        road.start_hook.reset();
        road.end_hook.reset();
        if (start && !lets_go) {
            start->hook(road, true, RoadHook::USUAL);
        }
        if (end && !lets_go) {
            end->hook(road, false, RoadHook::USUAL);
        }
    });
}

// Before one clicks: the round corners on the road's edge, and the way that goes straight from there.
void WorldEditor::addHookMark(LineDrawer& lines) const {
    if (!m_hook) {
        return;
    }
    constexpr DrawColor DARK = {0.05f, 0.03f, 0.02f, 0.8f}, MARK = {0.3f, 1, 0.35f, 1};
    constexpr int STEPS = 8;
    constexpr float ABOVE = 0.3f, HEAD = 4;  // metres
    const MouthPlan& plan = m_hook->plan;
    const auto draw = [&](Vec3f from, Vec3f to) {
        from.z += ABOVE;
        to.z += ABOVE;
        const std::optional<SDL_FPoint> a = m_camera.onScreen(from), b = m_camera.onScreen(to);
        if (a && b) {
            lines.line(*a, *b, 9, DARK);
            lines.line(*a, *b, 5, MARK);
        }
    };
    for (int i = 0; i < STEPS; i++) {
        const float now = static_cast<float>(i) / STEPS, next = static_cast<float>(i + 1) / STEPS;
        for (const bool is_left : {true, false}) {
            const Vec2f a = plan.corner(now, is_left), b = plan.corner(next, is_left);
            const float height = plan.onEdge(is_left ? 0.0f : 1.0f).z;
            draw({a.x, a.y, height}, {b.x, b.y, height});
        }
        draw(plan.onEdge(now), plan.onEdge(next));
    }
    const float middle = plan.edge().pointAt(plan.edge().at).z;
    const auto from = [&](float out, float left) { return Vec3f{plan.place().x + plan.out().x * out - plan.out().y * left, plan.place().y + plan.out().y * out + plan.out().x * left, middle}; };
    const float tip = std::max(RoadHook::USUAL, plan.depth() + HEAD);
    draw(from(0, 0), from(tip, 0));
    draw(from(tip - HEAD, HEAD * 0.6f), from(tip, 0));
    draw(from(tip - HEAD, -HEAD * 0.6f), from(tip, 0));
}
