#include "vector_font.hpp"

#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

// Letters are drawn on a grid 4 wide and 6 high, y pointing down.
constexpr float GRID_HEIGHT = 6.0f;
constexpr float LETTER_GAP = 1.9f;
constexpr float SPACE_WIDTH = 2.2f;
constexpr int CAP_POINTS = 8;  // corners of the dot that rounds off each line end

using Line = std::vector<SDL_FPoint>;

struct Glyph {
    std::vector<Line> lines;
    float width = 0.0f;
};

// "x,y x,y ..." is one line; ';' starts the next.
const std::unordered_map<Uint32, const char*> GLYPH_SHAPES = {
    {'A', "0,6 0,1.5 1.5,0 2.5,0 4,1.5 4,6;0,3.8 4,3.8"},
    {'B', "0,0 3,0 4,1 4,2 3,3 0,3;3,3 4,4 4,5 3,6 0,6 0,0"},
    {'C', "4,1 3,0 1,0 0,1 0,5 1,6 3,6 4,5"},
    {'D', "0,0 2.7,0 4,1.3 4,4.7 2.7,6 0,6 0,0"},
    {'E', "3.7,0 0,0 0,6 3.7,6;0,3 3,3"},
    {'F', "3.7,0 0,0 0,6;0,3 3,3"},
    {'G', "4,1 3,0 1,0 0,1 0,5 1,6 3,6 4,5 4,3.2 2.4,3.2"},
    {'H', "0,0 0,6;4,0 4,6;0,3 4,3"},
    {'I', "0,0 0,6"},
    {'J', "3.5,0 3.5,5 2.5,6 1,6 0,5"},
    {'K', "0,0 0,6;4,0 0,3.4;1.3,2.4 4,6"},
    {'L', "0,0 0,6 3.6,6"},
    {'M', "0,6 0,0 2.4,3.4 4.8,0 4.8,6"},
    {'N', "0,6 0,0 4,6 4,0"},
    {'O', "1,0 3,0 4,1 4,5 3,6 1,6 0,5 0,1 1,0"},
    {'P', "0,6 0,0 3,0 4,1 4,2.4 3,3.4 0,3.4"},
    {'Q', "1,0 3,0 4,1 4,5 3,6 1,6 0,5 0,1 1,0;2.5,4.4 4.3,6.4"},
    {'R', "0,6 0,0 3,0 4,1 4,2.3 3,3.3 0,3.3;2,3.3 4,6"},
    {'S', "4,1 3,0 1,0 0,1 0,2 1,3 3,3 4,4 4,5 3,6 1,6 0,5"},
    {'T', "0,0 4,0;2,0 2,6"},
    {'U', "0,0 0,5 1,6 3,6 4,5 4,0"},
    {'V', "0,0 2,6 4,0"},
    {'W', "0,0 1.2,6 2.7,2.2 4.2,6 5.4,0"},
    {'X', "0,0 4,6;4,0 0,6"},
    {'Y', "0,0 2,3 4,0;2,3 2,6"},
    {'Z', "0,0 4,0 0,6 4,6"},
    {'0', "1,0 3,0 4,1 4,5 3,6 1,6 0,5 0,1 1,0"},
    {'1', "0,1.2 1.4,0 1.4,6"},
    {'2', "0,1 1,0 3,0 4,1 4,2.2 0,6 4,6"},
    {'3', "0,0 4,0 2,2.4 3,2.4 4,3.4 4,5 3,6 1,6 0,5"},
    {'4', "3,6 3,0 0,4.2 4.2,4.2"},
    {'5', "3.8,0 0,0 0,2.5 3,2.5 4,3.5 4,5 3,6 1,6 0,5"},
    {'6', "3.6,0 1.4,0 0,1.6 0,5 1,6 3,6 4,5 4,3.6 3,2.6 0,2.6"},
    {'7', "0,0 4,0 1.4,6"},
    {'8', "1,0 3,0 4,1 4,2 3,3 4,4 4,5 3,6 1,6 0,5 0,4 1,3 0,2 0,1 1,0;1,3 3,3"},
    {'9', "0.4,6 2.6,6 4,4.4 4,1 3,0 1,0 0,1 0,2.4 1,3.4 4,3.4"},
    {'.', "0,6 0,6"},
    {',', "0.4,5.8 0,7"},
    {':', "0,2 0,2;0,5 0,5"},
    {'-', "0,3.2 2,3.2"},
    {'/', "3,0 0,6"},
    {'\'', "0,0 0,1.4"},
    {'!', "0,0 0,4;0,6 0,6"},
    {'+', "0,3 3,3;1.5,1.5 1.5,4.5"},
    {'=', "0,2.2 3,2.2;0,4.2 3,4.2"},
    {'*', "0.4,0.4 2.6,2.6;2.6,0.4 0.4,2.6;1.5,0 1.5,3"},
    {';', "0.4,2 0.4,2;0.4,5.8 0,7"},
    {'`', "0,0 1,1.2"},
    {'[', "1.5,0 0,0 0,6 1.5,6"},
    {']', "0,0 1.5,0 1.5,6 0,6"},
    {'\\', "0,0 3,6"},
    {'<', "2.6,1 0,3 2.6,5"},
    {'>', "0,1 2.6,3 0,5"},
    {'(', "1.4,-0.4 0,1.4 0,4.6 1.4,6.4"},
    {')', "0,-0.4 1.4,1.4 1.4,4.6 0,6.4"},
    {'&', "4,6 0.8,2 0.8,0.8 1.6,0 2.4,0 3,0.8 3,1.6 0,3.8 0,5 1,6 2.4,6 4,4"},
    {'_', "0,6 3,6"},
    {'#', "1,1 0.6,5;3,1 2.6,5;0,2.2 3.8,2.2;0,3.9 3.6,3.9"},
    {'?', "0,1 1,0 3,0 4,1 4,2 2,3.2 2,4.2;2,6 2,6"},
};

// A crossed box, for characters that we have no shape for.
constexpr const char* STAND_IN_SHAPE = "0,0 4,0 4,6 0,6 0,0;0,0 4,6;4,0 0,6";

Glyph parseGlyph(const char* shape) {
    Glyph glyph;
    glyph.lines.emplace_back();
    const char* at = shape;
    while (*at != '\0') {
        if (*at == ';') {
            glyph.lines.emplace_back();
            at++;
        } else if (*at == ' ') {
            at++;
        } else {
            char* end = nullptr;
            const float x = std::strtof(at, &end);
            const float y = std::strtof(end + 1, &end);
            glyph.lines.back().push_back({x, y});
            glyph.width = std::fmax(glyph.width, x);
            at = end;
        }
    }
    return glyph;
}

// Null if we have no shape for it.
const Glyph* findGlyph(Uint32 letter) {
    static const std::unordered_map<Uint32, Glyph> s_glyphs = [] {
        std::unordered_map<Uint32, Glyph> glyphs;
        for (const auto& [character, shape] : GLYPH_SHAPES) {
            glyphs.emplace(character, parseGlyph(shape));
        }
        return glyphs;
    }();
    const auto found = s_glyphs.find(letter >= 'a' && letter <= 'z' ? letter - 'a' + 'A' : letter);
    return found == s_glyphs.end() ? nullptr : &found->second;
}

bool isSpace(Uint32 letter) {
    constexpr Uint32 NO_BREAK_SPACE = 0xA0;
    return letter <= ' ' || letter == NO_BREAK_SPACE;
}

// Takes the next character off the front of UTF-8 text. False at the end.
bool nextLetter(std::string_view& text, Uint32& letter) {
    const char* at = text.data();
    size_t left = text.size();
    letter = SDL_StepUTF8(&at, &left);
    text = {at, left};
    return letter != 0;
}

// The shape to draw for it; null leaves a space.
const Glyph* glyphToDraw(Uint32 letter) {
    static const Glyph s_stand_in = parseGlyph(STAND_IN_SHAPE);
    const Glyph* const glyph = findGlyph(letter);
    return glyph != nullptr || isSpace(letter) ? glyph : &s_stand_in;
}

TextWatcher s_watcher = nullptr;

struct Mesh {
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    SDL_FColor color;

    int addVertex(float x, float y) {
        vertices.push_back({{x, y}, color, {0.0f, 0.0f}});
        return static_cast<int>(vertices.size()) - 1;
    }

    void addLine(SDL_FPoint from, SDL_FPoint to, float half) {
        const float length = std::hypot(to.x - from.x, to.y - from.y);
        if (length <= 0.0f) {
            return;
        }
        const float side_x = -(to.y - from.y) / length * half;
        const float side_y = (to.x - from.x) / length * half;
        const int first = addVertex(from.x + side_x, from.y + side_y);
        addVertex(from.x - side_x, from.y - side_y);
        addVertex(to.x - side_x, to.y - side_y);
        addVertex(to.x + side_x, to.y + side_y);
        indices.insert(indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
    }

    void addDot(SDL_FPoint center, float radius) {
        const int first = static_cast<int>(vertices.size());
        for (int i = 0; i < CAP_POINTS; i++) {
            const float angle = (i + 0.5f) * 2.0f * SDL_PI_F / CAP_POINTS;
            addVertex(center.x + std::cos(angle) * radius, center.y + std::sin(angle) * radius);
        }
        for (int i = 1; i + 1 < CAP_POINTS; i++) {
            indices.insert(indices.end(), {first, first + i, first + i + 1});
        }
    }
};

void drawLetters(SDL_Renderer* renderer, std::string_view text, float x, float y, const TextStyle& style, float scale) {
    const float unit = style.height / GRID_HEIGHT;
    const float half = style.thickness * 0.5f * scale;
    Mesh mesh;
    mesh.color = style.color;
    float pen = x;
    Uint32 letter = 0;
    while (nextLetter(text, letter)) {
        const Glyph* glyph = glyphToDraw(letter);
        if (glyph == nullptr) {
            pen += (SPACE_WIDTH + LETTER_GAP) * unit;
            continue;
        }
        for (const Line& line : glyph->lines) {
            SDL_FPoint previous = {};
            for (size_t i = 0; i < line.size(); i++) {
                const float lean = (GRID_HEIGHT - line[i].y) * style.slant;
                const SDL_FPoint point = {(pen + (line[i].x + lean) * unit) * scale, (y + line[i].y * unit) * scale};
                mesh.addDot(point, half * 1.04f);
                if (i > 0) {
                    mesh.addLine(previous, point, half);
                }
                previous = point;
            }
        }
        pen += (glyph->width + LETTER_GAP) * unit;
    }
    if (!mesh.indices.empty()) {
        SDL_RenderGeometry(renderer, nullptr, mesh.vertices.data(), static_cast<int>(mesh.vertices.size()),
                           mesh.indices.data(), static_cast<int>(mesh.indices.size()));
    }
}

}  // namespace

float textWidth(std::string_view text, const TextStyle& style) {
    float width = 0.0f;
    const bool empty = text.empty();
    Uint32 letter = 0;
    while (nextLetter(text, letter)) {
        const Glyph* glyph = glyphToDraw(letter);
        width += (glyph != nullptr ? glyph->width : SPACE_WIDTH) + LETTER_GAP;
    }
    return empty ? 0.0f : (width - LETTER_GAP) * style.height / GRID_HEIGHT;
}

bool canDrawText(std::string_view text) {
    Uint32 letter = 0;
    while (nextLetter(text, letter)) {
        if (letter != ' ' && findGlyph(letter) == nullptr) {
            return false;
        }
    }
    return true;
}

void watchDrawnText(TextWatcher watcher) {
    s_watcher = watcher;
}

void tellTextWatcher(std::string_view text, const SDL_FRect& place) {
    if (s_watcher != nullptr) {
        s_watcher(text, place);
    }
}

void tellTextWatcher(std::string_view text, float x, float y, const TextStyle& style) { tellTextWatcher(text, {x, y, textWidth(text, style), style.height}); }

std::string_view allLetters() {
    static const std::string s_letters = [] {
        std::string letters(1, UNKNOWN_LETTER);
        for (const auto& [character, shape] : GLYPH_SHAPES) {
            letters += static_cast<char>(character);
        }
        return letters;
    }();
    return s_letters;
}

float letterAdvance(char letter, const TextStyle& style) {
    const Glyph* const glyph = glyphToDraw(static_cast<unsigned char>(letter));
    return ((glyph != nullptr ? glyph->width : SPACE_WIDTH) + LETTER_GAP) * style.height / GRID_HEIGHT;
}

std::vector<char> lettersOf(std::string_view text) {
    std::vector<char> letters;
    Uint32 letter = 0;
    while (nextLetter(text, letter)) {
        const bool is_small = letter >= 'a' && letter <= 'z';
        letters.push_back(isSpace(letter)                  ? ' '
                          : findGlyph(letter) == nullptr ? UNKNOWN_LETTER
                                                         : static_cast<char>(is_small ? letter - 'a' + 'A' : letter));
    }
    return letters;
}

void drawText(SDL_Renderer* renderer, std::string_view text, float x, float y, const TextStyle& style, float scale) {
    tellTextWatcher(text, x, y, style);
    drawLetters(renderer, text, x, y, style, scale);
}

void drawLetter(SDL_Renderer* renderer, char letter, float x, float y, const TextStyle& style, float scale) {
    drawLetters(renderer, std::string_view(&letter, 1), x, y, style, scale);
}
