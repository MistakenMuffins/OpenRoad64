#include "true_type.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

struct Edge {
    float x0, y0, x1, y1;
};

// A bend from `a` to `b`, pulled towards `c`, as straight pieces.
void addBend(std::vector<Edge>& edges, float ax, float ay, float cx, float cy, float bx, float by) {
    const float bend = std::hypot(ax - 2 * cx + bx, ay - 2 * cy + by);
    const int pieces = std::clamp(static_cast<int>(std::ceil(std::sqrt(bend) * 1.5f)), 1, 24);
    float x = ax, y = ay;
    for (int i = 1; i <= pieces; i++) {
        const float t = static_cast<float>(i) / static_cast<float>(pieces);
        const float s = 1 - t;
        const float next_x = s * s * ax + 2 * s * t * cx + t * t * bx;
        const float next_y = s * s * ay + 2 * s * t * cy + t * t * by;
        edges.push_back({x, y, next_x, next_y});
        x = next_x;
        y = next_y;
    }
}

}  // namespace

TrueTypeFont::Table TrueTypeFont::table(std::string_view name) const {
    const int count = u16(4);
    for (int i = 0; i < count; i++) {
        const std::size_t entry = 12 + 16 * static_cast<std::size_t>(i);
        if (entry + 16 <= m_file.size() && std::string_view(reinterpret_cast<const char*>(m_file.data() + entry), 4) == name) {
            const Table found = {u32(entry + 8), u32(entry + 12)};
            return found.start < m_file.size() ? found : Table{};
        }
    }
    return {};
}

std::optional<TrueTypeFont> TrueTypeFont::read(std::vector<std::uint8_t> file) {
    TrueTypeFont font;
    font.m_file = std::move(file);
    if (font.m_file.size() < 12 || font.u32(0) != 0x00010000) {
        return std::nullopt;
    }
    const Table characters = font.table("cmap");
    const Table head = font.table("head");
    const Table heights = font.table("hhea");
    font.m_places = font.table("loca");
    font.m_shapes = font.table("glyf");
    font.m_widths = font.table("hmtx");
    font.m_glyphs = font.u16(font.table("maxp").start + 4);
    font.m_width_count = font.u16(heights.start + 34);
    font.m_has_long_places = font.u16(head.start + 50) != 0;
    if (characters.size == 0 || head.size == 0 || heights.size == 0 || font.m_places.size == 0 || font.m_shapes.size == 0 || font.m_width_count == 0) {
        return std::nullopt;
    }
    const int count = font.u16(characters.start + 2);
    for (int i = 0; i < count; i++) {
        const std::size_t entry = characters.start + 4 + 8 * static_cast<std::size_t>(i);
        const std::size_t start = characters.start + font.u32(entry + 4);
        const int platform = font.u16(entry);
        if (font.u16(start) == 4 && (platform == 0 || platform == 3)) {  // Unicode, as ranges
            font.m_letters = {start, static_cast<std::size_t>(font.u16(start + 2))};
        }
    }
    Outline capital;
    font.addOutline(font.glyphOf(U'H'), capital, 0);
    float height = 0;
    for (const std::vector<Point>& line : capital) {
        for (const Point& point : line) {
            height = std::max(height, point.y);
        }
    }
    if (font.m_letters.size == 0 || height <= 0) {
        return std::nullopt;
    }
    font.m_capital = height;
    return font;
}

int TrueTypeFont::glyphOf(char32_t letter) const {
    if (letter > 0xFFFF || m_letters.size == 0) {
        return 0;
    }
    const int wanted = static_cast<int>(letter);
    const auto ranges = static_cast<std::size_t>(u16(m_letters.start + 6) / 2);
    const std::size_t ends = m_letters.start + 14;
    const std::size_t starts = ends + 2 * ranges + 2;
    const std::size_t shifts = starts + 2 * ranges;
    const std::size_t offsets = shifts + 2 * ranges;
    for (std::size_t i = 0; i < ranges; i++) {
        if (wanted > u16(ends + 2 * i)) {
            continue;
        }
        const int first = u16(starts + 2 * i);
        if (wanted < first) {
            return 0;
        }
        const int shift = u16(shifts + 2 * i);
        const int offset = u16(offsets + 2 * i);
        int glyph = 0;
        if (offset == 0) {
            glyph = (wanted + shift) & 0xFFFF;
        } else {
            const int found = u16(offsets + 2 * i + static_cast<std::size_t>(offset) + 2 * static_cast<std::size_t>(wanted - first));
            glyph = found == 0 ? 0 : (found + shift) & 0xFFFF;
        }
        return glyph < m_glyphs ? glyph : 0;
    }
    return 0;
}

float TrueTypeFont::advance(int glyph) const {
    const int entry = std::clamp(glyph, 0, m_width_count - 1);  // the last ones all have the same
    return static_cast<float>(u16(m_widths.start + 4 * static_cast<std::size_t>(entry))) / m_capital;
}

void TrueTypeFont::addOutline(int glyph, Outline& outline, int depth) const {
    constexpr int DEEPEST = 5;  // letters made of letters
    if (glyph < 0 || glyph >= m_glyphs || depth > DEEPEST) {
        return;
    }
    const auto number = static_cast<std::size_t>(glyph);
    const auto place = [this](std::size_t of) { return m_has_long_places ? u32(m_places.start + 4 * of) : 2 * static_cast<std::size_t>(u16(m_places.start + 2 * of)); };
    const std::size_t start = m_shapes.start + place(number);
    if (place(number + 1) <= place(number) || start + 10 > m_file.size()) {
        return;  // a space
    }
    const int lines = s16(start);
    lines >= 0 ? addSimple(start + 10, lines, outline) : addComposite(start + 10, outline, depth);
}

void TrueTypeFont::addSimple(std::size_t at, int lines, Outline& outline) const {
    constexpr int ON = 1, SHORT_X = 2, SHORT_Y = 4, REPEAT = 8, SAME_X = 16, SAME_Y = 32;
    if (lines == 0) {
        return;
    }
    std::vector<int> ends;
    for (int i = 0; i < lines; i++, at += 2) {
        ends.push_back(u16(at));
    }
    const auto count = static_cast<std::size_t>(ends.back()) + 1;
    if (!std::ranges::is_sorted(ends) || count > m_file.size()) {
        return;
    }
    at += 2 + static_cast<std::size_t>(u16(at));  // instructions for old screens
    std::vector<int> flags;
    while (flags.size() < count) {
        const int flag = u8(at++);
        const int times = (flag & REPEAT) != 0 ? u8(at++) + 1 : 1;
        flags.insert(flags.end(), static_cast<std::size_t>(times), flag);
    }
    std::vector<Point> points(count);
    const auto readAxis = [&](int is_short, int is_same, float Point::*axis) {
        int value = 0;
        for (std::size_t i = 0; i < count; i++) {
            if ((flags[i] & is_short) != 0) {
                value += (flags[i] & is_same) != 0 ? u8(at) : -u8(at);
                at++;
            } else if ((flags[i] & is_same) == 0) {
                value += s16(at);
                at += 2;
            }
            points[i].*axis = static_cast<float>(value);
            points[i].is_on = (flags[i] & ON) != 0;
        }
    };
    readAxis(SHORT_X, SAME_X, &Point::x);
    readAxis(SHORT_Y, SAME_Y, &Point::y);
    std::size_t first = 0;
    for (const int end : ends) {
        const auto after = static_cast<std::size_t>(end) + 1;
        if (after > first) {
            outline.emplace_back(points.begin() + static_cast<std::ptrdiff_t>(first), points.begin() + static_cast<std::ptrdiff_t>(after));
        }
        first = after;
    }
}

// Such as an A with an accent.
void TrueTypeFont::addComposite(std::size_t at, Outline& outline, int depth) const {
    constexpr int WORDS = 1, IS_SHIFT = 2, ONE_SCALE = 8, MORE = 32, TWO_SCALES = 64, MATRIX = 128;
    constexpr int MOST_PARTS = 16;
    int flags = MORE;
    for (int part = 0; part < MOST_PARTS && (flags & MORE) != 0; part++) {
        flags = u16(at);
        const int glyph = u16(at + 2);
        at += 4;
        float shift_x = 0, shift_y = 0;
        const bool has_words = (flags & WORDS) != 0;
        if ((flags & IS_SHIFT) != 0) {
            shift_x = static_cast<float>(has_words ? s16(at) : static_cast<std::int8_t>(u8(at)));
            shift_y = static_cast<float>(has_words ? s16(at + 2) : static_cast<std::int8_t>(u8(at + 1)));
        }
        at += has_words ? 4 : 2;
        float xx = 1, xy = 0, yx = 0, yy = 1;
        const auto number = [this, &at] {
            const float value = static_cast<float>(s16(at)) / 16384;
            at += 2;
            return value;
        };
        if ((flags & ONE_SCALE) != 0) {
            xx = yy = number();
        } else if ((flags & TWO_SCALES) != 0) {
            xx = number();
            yy = number();
        } else if ((flags & MATRIX) != 0) {
            xx = number();
            xy = number();
            yx = number();
            yy = number();
        }
        Outline own;
        addOutline(glyph, own, depth + 1);
        for (std::vector<Point>& line : own) {
            for (Point& point : line) {
                point = {point.x * xx + point.y * yx + shift_x, point.x * xy + point.y * yy + shift_y, point.is_on};
            }
            outline.push_back(std::move(line));
        }
    }
}

LetterShape TrueTypeFont::shape(int glyph, float size, float stretch) const {
    constexpr int LINES = 5;      // sampled in each row of pixels; along a row the cover is exact
    constexpr int LARGEST = 2048;  // pixels
    LetterShape result;
    Outline outline;
    addOutline(glyph, outline, 0);
    const float scale = size / m_capital;
    std::vector<Edge> edges;
    for (const std::vector<Point>& line : outline) {
        const std::size_t count = line.size();
        const auto at = [&](std::size_t i) {
            const Point& point = line[i % count];
            return Point{point.x * scale * stretch, -point.y * scale, point.is_on};
        };
        const auto middle = [](const Point& a, const Point& b) { return Point{(a.x + b.x) / 2, (a.y + b.y) / 2, true}; };
        // Between two points beside the outline there is always one on it.
        const std::size_t first_on = static_cast<std::size_t>(std::ranges::find_if(line, &Point::is_on) - line.begin());
        const std::size_t first = first_on % count;
        const Point start = first_on < count ? at(first) : middle(at(0), at(count - 1));
        Point pen = start;
        for (std::size_t i = first_on < count ? 1 : 0; i <= count; i++) {
            const Point point = at(first + i);
            if (point.is_on) {
                edges.push_back({pen.x, pen.y, point.x, point.y});
                pen = point;
            } else if (i < count) {
                const Point next = at(first + i + 1);
                const Point end = i + 1 == count && first_on == count ? start : next.is_on ? next : middle(point, next);
                addBend(edges, pen.x, pen.y, point.x, point.y, end.x, end.y);
                pen = end;
            }
        }
        edges.push_back({pen.x, pen.y, start.x, start.y});
    }
    if (edges.empty()) {
        return result;
    }
    float left = edges[0].x0, right = left, top = edges[0].y0, bottom = top;
    for (const Edge& edge : edges) {
        left = std::min({left, edge.x0, edge.x1});
        right = std::max({right, edge.x0, edge.x1});
        top = std::min({top, edge.y0, edge.y1});
        bottom = std::max({bottom, edge.y0, edge.y1});
    }
    result.left = static_cast<int>(std::floor(left));
    result.top = static_cast<int>(std::floor(top));
    result.width = std::min(static_cast<int>(std::ceil(right)) - result.left, LARGEST);
    result.height = std::min(static_cast<int>(std::ceil(bottom)) - result.top, LARGEST);
    if (result.width <= 0 || result.height <= 0) {
        return {};
    }
    std::vector<float> cover(static_cast<std::size_t>(result.width) * static_cast<std::size_t>(result.height));
    std::vector<std::pair<float, int>> crossings;
    for (int line = 0; line < result.height * LINES; line++) {
        const float y = static_cast<float>(result.top) + (static_cast<float>(line) + 0.5f) / LINES;
        crossings.clear();
        for (const Edge& edge : edges) {
            if ((edge.y0 <= y) != (edge.y1 <= y)) {
                const float x = edge.x0 + (y - edge.y0) / (edge.y1 - edge.y0) * (edge.x1 - edge.x0);
                crossings.emplace_back(x - static_cast<float>(result.left), edge.y1 > edge.y0 ? 1 : -1);
            }
        }
        std::ranges::sort(crossings);
        float* const row = cover.data() + static_cast<std::size_t>(line / LINES) * static_cast<std::size_t>(result.width);
        int inside = 0;
        for (std::size_t i = 0; i + 1 < crossings.size(); i++) {
            inside += crossings[i].second;
            if (inside == 0) {
                continue;
            }
            const float from = std::clamp(crossings[i].first, 0.0f, static_cast<float>(result.width));
            const float to = std::clamp(crossings[i + 1].first, 0.0f, static_cast<float>(result.width));
            for (int x = static_cast<int>(from); x < result.width && static_cast<float>(x) < to; x++) {
                row[x] += std::max(std::min(to, static_cast<float>(x + 1)) - std::max(from, static_cast<float>(x)), 0.0f) / LINES;
            }
        }
    }
    result.cover.reserve(cover.size());
    for (const float part : cover) {
        result.cover.push_back(static_cast<std::uint8_t>(std::lround(std::clamp(part, 0.0f, 1.0f) * 255)));
    }
    return result;
}
