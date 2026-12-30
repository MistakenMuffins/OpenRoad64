#include "glb.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "core/json.hpp"
#include "game/core/angles.hpp"
#include "inflated_size.hpp"

namespace {

using ByteSpan = std::span<const std::uint8_t>;

struct BadGlb : std::runtime_error {
    using std::runtime_error::runtime_error;
};
template <typename... Values>
[[noreturn]] void refuse(std::format_string<Values...> format, Values&&... values) {
    throw BadGlb(std::format(format, std::forward<Values>(values)...));
}

std::uint32_t u32At(ByteSpan bytes, std::size_t offset) {
    return bytes[offset] | bytes[offset + 1] << 8 | bytes[offset + 2] << 16 | static_cast<std::uint32_t>(bytes[offset + 3]) << 24;
}
float f32At(ByteSpan bytes, std::size_t offset) { return std::bit_cast<float>(u32At(bytes, offset)); }

// Names in the file are a stranger's too, and end up in messages.
std::string shownName(const Json& thing, std::string_view kind, std::size_t number) {
    const Json* const name = thing.find("name");
    const std::string* const text = name != nullptr ? name->as<std::string>() : nullptr;
    const auto is_plain = [](char c) { return c >= ' ' && c <= '~'; };
    if (text == nullptr || text->empty() || text->size() > 64 || !std::ranges::all_of(*text, is_plain)) {
        return std::format("{} {}", kind, number + 1);
    }
    return std::format("{} '{}'", kind, *text);
}

// --- Reading the JSON part ---

const Json NOTHING;

const Json& member(const Json& json, std::string_view name) {
    const Json* const found = json.find(name);
    return found != nullptr ? *found : NOTHING;
}
bool isThere(const Json& json) { return json.as<std::nullptr_t>() == nullptr; }

const Json::List& listOf(const Json& json, std::string_view name) {
    static const Json::List EMPTY;
    const Json& list = member(json, name);
    if (!isThere(list)) {
        return EMPTY;
    }
    const auto* const values = list.as<Json::List>();
    if (values == nullptr) {
        refuse("'{}' is no list", name);
    }
    return *values;
}
std::string_view textOf(const Json& json, std::string_view name, std::string_view otherwise) {
    const Json& value = member(json, name);
    const auto* const text = value.as<std::string>();
    if (text == nullptr && isThere(value)) {
        refuse("'{}' is no text", name);
    }
    return text != nullptr ? std::string_view(*text) : otherwise;
}
float numberFrom(const Json& value, std::string_view name) {
    const double* const number = value.as<double>();
    if (number == nullptr || !(std::abs(*number) < 1e9)) {
        refuse("'{}' needs a number", name);
    }
    return static_cast<float>(*number);
}
std::size_t countFrom(const Json& value, std::string_view name) {
    const double* const number = value.as<double>();
    if (number == nullptr || !(*number >= 0 && *number <= std::numeric_limits<std::uint32_t>::max()) || *number != std::floor(*number)) {
        refuse("'{}' needs a whole number", name);
    }
    return static_cast<std::size_t>(*number);
}
std::size_t countOf(const Json& json, std::string_view name, std::optional<std::size_t> otherwise = std::nullopt) {
    const Json& value = member(json, name);
    return !isThere(value) && otherwise ? *otherwise : countFrom(value, name);
}
template <std::size_t COUNT>
std::array<float, COUNT> numbersOf(const Json& json, std::string_view name, std::array<float, COUNT> otherwise) {
    if (!isThere(member(json, name))) {
        return otherwise;
    }
    const Json::List& list = listOf(json, name);
    if (list.size() != COUNT) {
        refuse("'{}' needs {} numbers", name, COUNT);
    }
    std::array<float, COUNT> numbers;
    for (std::size_t i = 0; i < COUNT; i++) {
        numbers[i] = numberFrom(list[i], name);
    }
    return numbers;
}

// --- Where things are ---

// Three rows of a matrix with a fourth column that moves.
struct Transform {
    std::array<std::array<float, 4>, 3> rows = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};

    Vec3f operator()(const Vec3f& p) const {
        const auto row = [&](int i) { return rows[i][0] * p.x + rows[i][1] * p.y + rows[i][2] * p.z + rows[i][3]; };
        return {row(0), row(1), row(2)};
    }
    // Whether it turns left into right.
    bool isMirrored() const {
        const auto& [a, b, c] = rows;
        return a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0]) < 0;
    }
};
// First `b`, then `a`.
Transform combine(const Transform& a, const Transform& b) {
    Transform both;
    for (int row = 0; row < 3; row++) {
        for (int column = 0; column < 4; column++) {
            both.rows[row][column] = a.rows[row][0] * b.rows[0][column] + a.rows[row][1] * b.rows[1][column] + a.rows[row][2] * b.rows[2][column] + (column == 3 ? a.rows[row][3] : 0);
        }
    }
    return both;
}

// How glTF usually says where a node is, and the only way that it can be moved.
struct Placing {
    Vec3f move;
    Quat turn;
    Vec3f scale = {1, 1, 1};
};

Transform transformOf(const Placing& placing) {
    Transform transform;
    const Vec3f& scale = placing.scale;
    const std::array<Vec3f, 3> columns = {RR_quatRotate(placing.turn, {scale.x, 0, 0}), RR_quatRotate(placing.turn, {0, scale.y, 0}), RR_quatRotate(placing.turn, {0, 0, scale.z})};
    for (int column = 0; column < 3; column++) {
        transform.rows[0][column] = columns[static_cast<std::size_t>(column)].x;
        transform.rows[1][column] = columns[static_cast<std::size_t>(column)].y;
        transform.rows[2][column] = columns[static_cast<std::size_t>(column)].z;
    }
    transform.rows[0][3] = placing.move.x;
    transform.rows[1][3] = placing.move.y;
    transform.rows[2][3] = placing.move.z;
    return transform;
}

Quat rotationFrom(const std::array<float, 4>& turn) {
    const float length = std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3]);
    if (!(length > 0.5f && length < 2)) {
        refuse("a node is turned by what is no rotation");
    }
    return {turn[0] / length, turn[1] / length, turn[2] / length, turn[3] / length};
}

Placing placingOf(const Json& node) {
    const auto move = numbersOf<3>(node, "translation", {0, 0, 0});
    const auto scale = numbersOf<3>(node, "scale", {1, 1, 1});
    return {{move[0], move[1], move[2]}, rotationFrom(numbersOf<4>(node, "rotation", {0, 0, 0, 1})), {scale[0], scale[1], scale[2]}};
}

Transform transformOf(const Json& node) {
    Transform transform;
    if (isThere(member(node, "matrix"))) {
        const auto m = numbersOf<16>(node, "matrix", {});  // column by column
        for (int row = 0; row < 3; row++) {
            for (int column = 0; column < 4; column++) {
                transform.rows[row][column] = m[static_cast<std::size_t>(column * 4 + row)];
            }
        }
        return transform;
    }
    return transformOf(placingOf(node));
}

// --- Bones ---

// From the file's axes to ours.
Vec3f ours(const Vec3f& of_file) { return {of_file.z, of_file.x, of_file.y}; }

// A place and a direction without any scale, in our axes.
struct Rigid {
    Vec3f position;
    Quat rotation;

    Vec3f operator()(const Vec3f& point) const { return RR_vec3Add(RR_quatRotate(rotation, point), position); }
};
Quat conjugate(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }
// Where `inner` is, seen from `outer`.
Rigid seenFrom(const Rigid& outer, const Rigid& inner) {
    const Quat back = conjugate(outer.rotation);
    return {RR_quatRotate(back, RR_vec3Sub(inner.position, outer.position)), RR_quatNormalize(RR_quatMul(back, inner.rotation))};
}
Rigid combine(const Rigid& outer, const Rigid& inner) { return {outer(inner.position), RR_quatNormalize(RR_quatMul(outer.rotation, inner.rotation))}; }

// `x`, `y`, `z`: where the axes go, each 1 long.
Quat rotationTo(const Vec3f& x, const Vec3f& y, const Vec3f& z) {
    const float trace = x.x + y.y + z.z;
    Quat q;
    if (trace > 0) {
        q = {y.z - z.y, z.x - x.z, x.y - y.x, trace + 1};
    } else if (x.x > y.y && x.x > z.z) {
        q = {1 + x.x - y.y - z.z, y.x + x.y, z.x + x.z, y.z - z.y};
    } else if (y.y > z.z) {
        q = {y.x + x.y, 1 + y.y - x.x - z.z, z.y + y.z, z.x - x.z};
    } else {
        q = {z.x + x.z, z.y + y.z, 1 + z.z - x.x - y.y, x.y - y.x};
    }
    return RR_quatNormalize(q);
}

Rigid rigidOf(const Transform& transform) {
    const auto column = [&](int i) { return ours({transform.rows[0][i], transform.rows[1][i], transform.rows[2][i]}); };
    const auto lengthOf = [](const Vec3f& v) { return std::sqrt(RR_vec3Dot(v, v)); };
    constexpr float NOTHING_LEFT = 1e-6f;
    Rigid rigid = {column(3), {}};
    // The file's x is our y and so on: the columns are where the file's axes go.
    const Vec3f across = column(0);
    const Vec3f upwards = column(1);
    if (lengthOf(across) < NOTHING_LEFT) {
        return rigid;
    }
    const Vec3f y = RR_vec3Scale(across, 1 / lengthOf(across));
    const Vec3f rest = RR_vec3Sub(upwards, RR_vec3Scale(y, RR_vec3Dot(y, upwards)));
    if (lengthOf(rest) < NOTHING_LEFT * lengthOf(upwards) || lengthOf(rest) < NOTHING_LEFT) {
        return rigid;
    }
    const Vec3f z = RR_vec3Scale(rest, 1 / lengthOf(rest));
    rigid.rotation = rotationTo(RR_vec3Cross(y, z), y, z);
    return rigid;
}

// --- The file ---

// Numbers of one kind that lie at even distances in the file.
struct Column {
    ByteSpan bytes;
    std::size_t count = 0;
    std::size_t stride = 0;
    std::size_t component = 0;  // glTF's number for its kind

    std::size_t at(std::size_t i) const { return i * stride; }
};
enum Component : std::size_t { U8 = 5121, U16 = 5123, U32 = 5125, F32 = 5126 };

constexpr std::array<std::uint8_t, 8> PNG_START = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};

// Whether it can be unpacked without harm: its size, and that its data don't become more than that needs.
void checkPng(ByteSpan png, const std::string& name) {
    const auto bigU32 = [&](std::size_t at) { return static_cast<std::uint32_t>(png[at]) << 24 | png[at + 1] << 16 | png[at + 2] << 8 | png[at + 3]; };
    constexpr std::size_t HEADER = 33;
    constexpr std::uint32_t IHDR = 0x49484452, PLTE = 0x504C5445, IDAT = 0x49444154, IEND = 0x49454E44;
    if (png.size() < HEADER || !std::ranges::equal(png.first(PNG_START.size()), PNG_START) || bigU32(8) != 13 || bigU32(12) != IHDR) {
        refuse("the {} is no PNG: choose PNG or Automatic for images when exporting", name);
    }
    const std::uint32_t width = bigU32(16), height = bigU32(20);
    if (width == 0 || height == 0 || width > MAX_GLB_PICTURE || height > MAX_GLB_PICTURE) {
        refuse("the {} is {} x {} pixels, but at most {} x {} are allowed", name, width, height, MAX_GLB_PICTURE, MAX_GLB_PICTURE);
    }
    std::vector<std::uint8_t> packed;
    for (std::size_t at = PNG_START.size(); png.size() - at >= 12;) {
        const std::size_t size = bigU32(at);
        const std::uint32_t kind = bigU32(at + 4);
        // A capital first: it changes how the rest is read, as Apple's CgBI does with the data that are measured below.
        const bool is_needed = (kind >> 24 & 0x20) == 0;
        const bool is_known = kind == IHDR || kind == PLTE || kind == IDAT || kind == IEND;
        if (size > png.size() - at - 12 || (is_needed && !is_known)) {
            refuse("the {} is damaged", name);
        }
        if (kind == IDAT) {
            packed.insert(packed.end(), png.begin() + static_cast<std::ptrdiff_t>(at + 8), png.begin() + static_cast<std::ptrdiff_t>(at + 8 + size));
        }
        if (kind == IEND) {
            break;
        }
        at += size + 12;
    }
    // At most 8 bytes for each pixel, and one for each row; interlaced there are a few more rows. What can't be packed gets a
    // little larger, but not much: more would only cost time.
    const std::size_t most = std::size_t{width} * height * 8 + std::size_t{height} * 8 + 64;
    if (packed.size() > most + most / 8 + 1024 || !inflatedSize(packed, most)) {
        refuse("the {} is damaged", name);
    }
}

std::uint8_t toByte(float part) { return static_cast<std::uint8_t>(std::lround(std::clamp(part, 0.0f, 1.0f) * 255)); }
// The factors for colours are light, but all colours here are as shown on the screen.
float toShown(float light) {
    light = std::clamp(light, 0.0f, 1.0f);
    return light <= 0.0031308f ? light * 12.92f : 1.055f * std::pow(light, 1 / 2.4f) - 0.055f;
}

class GlbReader {
public:
    GlbReader(ByteSpan file, const PngReader* read_png, std::span<const std::string> parts = {}, const GlbLimits& limits = {})
        : m_read_png(read_png), m_limits(limits), m_wanted_parts(parts) {
        constexpr std::uint32_t GLB = 0x46546C67, JSON = 0x4E4F534A, BIN = 0x004E4942;
        constexpr std::size_t HEADER = 12, CHUNK_HEADER = 8;
        if (file.size() < HEADER + CHUNK_HEADER || u32At(file, 0) != GLB) {
            refuse("it is no .glb file: export it as 'glTF Binary (.glb)'");
        }
        if (u32At(file, 4) != 2) {
            refuse("it is of version {} of glTF, not 2", u32At(file, 4));
        }
        const std::size_t json_size = u32At(file, HEADER);
        const std::size_t json_at = HEADER + CHUNK_HEADER;
        if (u32At(file, 8) != file.size() || u32At(file, HEADER + 4) != JSON || json_size > file.size() - json_at) {
            refuse("the file is damaged or cut off");
        }
        if (json_size > m_limits.description) {
            refuse("its description is longer than {} bytes", m_limits.description);
        }
        const std::size_t bin_at = json_at + json_size;
        if (file.size() - bin_at >= CHUNK_HEADER) {
            if (u32At(file, bin_at + 4) != BIN || u32At(file, bin_at) > file.size() - bin_at - CHUNK_HEADER) {
                refuse("the file is damaged or cut off");
            }
            m_bin = file.subspan(bin_at + CHUNK_HEADER, u32At(file, bin_at));
        }
        std::string error;
        std::optional<Json> json = parseJson({reinterpret_cast<const char*>(file.data()) + json_at, json_size}, error);
        if (!json) {
            refuse("its description is damaged: {}", error);
        }
        m_json = std::move(*json);
    }

    GlbModel read() {
        for (const Json& extension : listOf(m_json, "extensionsRequired")) {
            const auto* const name = extension.as<std::string>();
            const bool is_draco = name != nullptr && name->find("draco") != std::string::npos;
            refuse("it needs {}", is_draco ? "Draco's compression: switch off 'Compression' when exporting" : "an extension of glTF that the game doesn't know");
        }
        placeNodes();
        addBones();
        for (std::size_t i = 0; i < m_nodes.size(); i++) {
            if (const Purpose purpose = purposeOf(m_nodes[i]); purpose.use != Use::PART) {
                readMarker(m_nodes[i], purpose);
            } else {
                readMeshOf(m_nodes[i]);
            }
        }
        if (m_triangle_count == 0) {
            refuse("there is no triangle in it");
        }
        if (!m_out.colors.empty()) {
            m_out.colors.resize(m_level.vertices.size() * 4, 255);
        }
        setNormals();
        // One part for each material on each bone, whatever meshes it is on.
        std::optional<std::size_t> last;
        for (const auto& [place, corners] : m_triangles) {
            const auto [material, bone] = place;
            if (material != last) {
                m_out.textures.push_back(textureOf(material));
                const std::string* const name = material != NO_MATERIAL ? member(entry("materials", material), "name").as<std::string>() : nullptr;
                m_out.materials.push_back(name != nullptr ? *name : "");
                last = material;
            }
            m_level.parts.push_back({bone, glbTexture(m_out.textures.size() - 1), SkinPicture::NONE, static_cast<std::uint32_t>(m_level.indices.size()), static_cast<std::uint32_t>(corners.size())});
            m_level.indices.insert(m_level.indices.end(), corners.begin(), corners.end());
        }
        // What one sees through comes last.
        std::ranges::stable_partition(m_level.parts, [&](const ModelPart& part) {
            const auto is_its = [&](const Texture& texture) { return glbTexture(static_cast<std::size_t>(&texture - m_out.textures.data())) == part.texture; };
            return std::ranges::find_if(m_out.textures, is_its)->draw_mode != DrawMode::SEE_THROUGH;
        });
        readMotions();
        addTurns();
        m_out.model.levels.push_back(std::move(m_level));
        measureModel(m_out.model);
        return std::move(m_out);
    }

    // See readGlbAnimation().
    Animation readMovement(const Skeleton& skeleton, std::string_view name) {
        placeNodes();
        return movementOn(skeleton, name);
    }

private:
    static constexpr std::size_t NO_MATERIAL = SIZE_MAX;

    // An object, bone or whatever else of the file's scene, after the one that it belongs to.
    struct Node {
        std::size_t number;  // in the file
        int parent;          // in m_nodes; NONE: the scene itself
        Transform from_parent, place;  // at rest
        int bone = 0;        // what is on it moves with this one
    };
    static constexpr int NONE = -1;
    static constexpr std::size_t MOST_KEYS = 100'000;
    static constexpr std::size_t MOST_ALL_KEYS = 1'000'000;  // of all animations together
    static constexpr std::size_t MOST_SKINNED = 1'000'000;   // corners that are placed by their bones
    static constexpr std::size_t MOST_WORK = 2'000'000;  // nodes that are placed

    const Json& entry(std::string_view list, std::size_t number) const {
        const Json::List& entries = listOf(m_json, list);
        if (number >= entries.size()) {
            refuse("it uses number {} of its {}, but there are only {}", number, list, entries.size());
        }
        return entries[number];
    }

    // --- Bytes ---

    ByteSpan bufferView(std::size_t number, std::size_t* stride = nullptr) const {
        const Json& view = entry("bufferViews", number);
        if (countOf(view, "buffer") != 0 || isThere(member(entry("buffers", 0), "uri"))) {
            refuse("a part of it is in another file: export it as 'glTF Binary (.glb)'");
        }
        const std::size_t offset = countOf(view, "byteOffset", 0);
        const std::size_t size = countOf(view, "byteLength");
        if (offset > m_bin.size() || size > m_bin.size() - offset) {
            refuse("the file is damaged or cut off");
        }
        if (stride != nullptr) {
            *stride = countOf(view, "byteStride", 0);
        }
        return m_bin.subspan(offset, size);
    }

    Column column(std::size_t accessor, std::string_view type, std::string_view what) const {
        const Json& json = entry("accessors", accessor);
        if (textOf(json, "type", "") != type) {
            refuse("its {} are no {}", what, type);
        }
        if (isThere(member(json, "sparse")) || !isThere(member(json, "bufferView"))) {
            refuse("its {} are stored in a way that the game doesn't know", what);
        }
        Column column;
        column.component = countOf(json, "componentType");
        const std::size_t each = column.component == U8 ? 1 : column.component == U16 ? 2 : column.component == U32 || column.component == F32 ? 4 : 0;
        if (each == 0) {
            refuse("its {} are numbers of a kind that the game doesn't know", what);
        }
        const std::size_t size = each * (type == "MAT4" ? 16 : type == "VEC4" ? 4 : type == "VEC3" ? 3 : type == "VEC2" ? 2 : 1);
        column.count = countOf(json, "count");
        const ByteSpan view = bufferView(countOf(json, "bufferView"), &column.stride);
        column.stride = column.stride == 0 ? size : column.stride;
        const std::size_t offset = countOf(json, "byteOffset", 0);
        if (column.count == 0 || column.stride < size || column.stride > 252 || offset > view.size() || size > view.size() - offset ||
            column.count - 1 > (view.size() - offset - size) / column.stride) {
            refuse("its {} are damaged", what);
        }
        column.bytes = view.subspan(offset);
        return column;
    }

    // --- Meshes ---

    void placeNodes() {
        const Json::List& nodes = listOf(m_json, "nodes");
        if (nodes.size() > m_limits.nodes) {
            refuse("it has {} nodes, but at most {} are allowed", nodes.size(), m_limits.nodes);
        }
        struct Waiting {
            std::size_t node;
            int parent;
        };
        std::vector<Waiting> waiting;
        const auto add = [&](const Json::List& list, int parent) {
            for (auto node = list.rbegin(); node != list.rend(); ++node) {
                waiting.push_back({countFrom(*node, "nodes"), parent});
            }
        };
        if (!isThere(member(m_json, "scenes"))) {
            refuse("there is no scene in it");
        }
        add(listOf(entry("scenes", countOf(m_json, "scene", 0)), "nodes"), NONE);
        std::vector<bool> is_done(nodes.size());
        while (!waiting.empty()) {
            const Waiting next = waiting.back();
            waiting.pop_back();
            const Json& node = entry("nodes", next.node);
            if (is_done[next.node]) {
                refuse("its {} is in two places at once", shownName(node, "node", next.node));
            }
            is_done[next.node] = true;
            const Transform from_parent = transformOf(node);
            m_nodes.push_back({next.node, next.parent, from_parent, next.parent == NONE ? from_parent : combine(m_nodes[static_cast<std::size_t>(next.parent)].place, from_parent)});
            add(listOf(node, "children"), static_cast<int>(m_nodes.size()) - 1);
        }
    }

    const std::string* nameOf(const Node& node) const { return member(entry("nodes", node.number), "name").as<std::string>(); }

    // What an object is for, by its name. Nobody sees those that are no PART.
    enum class Use { PART, COLLISION, LIGHT, EMITTER };
    struct Purpose {
        Use use = Use::PART;
        LightKind light = LightKind::GLOW;
        LightColor color = {};
    };

    // In small letters. Blender calls the second of two with one name "wall_collision.001".
    std::string plainName(const Node& node) const {
        const std::string* const name = m_limits.knows_names ? nameOf(node) : nullptr;
        std::string text = name != nullptr ? *name : "";
        const std::size_t dot = text.rfind('.');
        if (dot != std::string::npos && dot + 1 < text.size() && text.find_first_not_of("0123456789", dot + 1) == std::string::npos) {
            text.erase(dot);
        }
        std::ranges::transform(text, text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        return text;
    }

    Purpose purposeOf(const Node& node) const {
        constexpr std::pair<std::string_view, LightColor> COLORS[] = {
            {"red", {255, 36, 20}},     {"orange", {255, 128, 24}}, {"amber", {255, 148, 32}}, {"yellow", {255, 224, 64}},
            {"green", {48, 255, 96}},      {"blue", {64, 112, 255}},   {"purple", {176, 64, 255}}, {"pink", {255, 80, 176}},  {"white", {255, 255, 255}}};
        const std::string name = plainName(node);
        if (name.ends_with(COLLISION_ENDING)) {
            return {Use::COLLISION};
        }
        if (name.ends_with(EMITTER_ENDING)) {
            return {Use::EMITTER};
        }
        for (const auto& [ending, kind] : {std::pair(GLOW_ENDING, LightKind::GLOW), std::pair(SPOTLIGHT_ENDING, LightKind::SPOT), std::pair(BLINK_ENDING, LightKind::BLINKER)}) {
            for (const auto& [color_name, color] : COLORS) {
                if (name.ends_with(std::format("_{}{}", color_name, ending)) || name.ends_with(std::format("_{}_{}", color_name, ending))) {
                    return {Use::LIGHT, kind, color};
                }
            }
            if (name.ends_with(std::format("_{}", ending))) {
                return {Use::LIGHT, kind, {}};
            }
        }
        return {};
    }
    bool turnsByName(const Node& node) const { return plainName(node).starts_with(TURNING_START) && purposeOf(node).use != Use::COLLISION; }

    // The first one is the whole model.
    void addBones() {
        m_level.bones.emplace_back();
        m_out.bone_names.emplace_back();
        m_bones_at_rest.emplace_back();
        std::set<std::size_t> moving;  // nodes of the file
        for (const Json& skin : listOf(m_json, "skins")) {
            for (const Json& joint : listOf(skin, "joints")) {
                moving.insert(countFrom(joint, "joints"));
            }
        }
        for (const Json& animation : listOf(m_json, "animations")) {
            for (const Json& channel : listOf(animation, "channels")) {
                const Json& target = member(channel, "target");
                if (isThere(member(target, "node")) && isMovement(textOf(target, "path", ""))) {
                    moving.insert(countOf(target, "node"));
                }
            }
        }
        const auto addBone = [&](Node& node, int above, const Rigid& at_rest) {
            if (m_level.bones.size() > MAX_GLB_BONES) {
                refuse("it has more than {} parts that move by themselves", MAX_GLB_BONES);
            }
            node.bone = static_cast<int>(m_level.bones.size());
            const Rigid from_parent = seenFrom(m_bones_at_rest[static_cast<std::size_t>(above)], at_rest);
            m_bones_at_rest.push_back(at_rest);
            m_level.bones.push_back({above, from_parent.position, from_parent.rotation});
            const std::string* const name = nameOf(node);
            m_out.bone_names.push_back(name != nullptr ? *name : "");
        };
        // The game turns them itself, about the axis across the bike, and wants the rear one first.
        for (const std::string_view wheel : {REAR_WHEEL, FRONT_WHEEL}) {
            const auto node = std::ranges::find_if(m_nodes, [&](const Node& any) { return nameOf(any) != nullptr && *nameOf(any) == wheel; });
            if (node != m_nodes.end()) {
                addBone(*node, 0, {rigidOf(node->place).position, {}});
                m_level.bones.back().is_wheel = true;
            }
        }
        for (Node& node : m_nodes) {
            if (node.bone != 0) {
                continue;
            }
            const int above = node.parent == NONE ? 0 : m_nodes[static_cast<std::size_t>(node.parent)].bone;
            node.bone = above;
            const std::string* const name = nameOf(node);
            const bool is_wanted = name != nullptr && std::ranges::find(m_wanted_parts, *name) != m_wanted_parts.end();
            if (is_wanted || turnsByName(node) || moving.contains(node.number)) {
                addBone(node, above, rigidOf(node.place));
            }
        }
    }

    void readMeshOf(const Node& node) {
        const Json& json = entry("nodes", node.number);
        if (!isThere(member(json, "mesh"))) {
            return;
        }
        const Skin* const skin = isThere(member(json, "skin")) ? &skinOf(countOf(json, "skin")) : nullptr;
        const std::size_t mesh = countOf(json, "mesh");
        for (const Json& primitive : listOf(entry("meshes", mesh), "primitives")) {
            const std::string name = shownName(entry("meshes", mesh), "mesh", mesh);
            readTriangles(primitive, node, skin && isThere(member(member(primitive, "attributes"), "JOINTS_0")) ? &*skin : nullptr, name);
        }
    }

    // --- What is there for more than to be seen ---

    // The shape of such an object, in the model. An empty has none.
    struct Marker {
        std::optional<GlbBox> box;
        Vec3f faces;      // the sum of what its triangles look at, the large ones more
        float size = 0;   // that of all of them, whatever way they look
        std::optional<std::size_t> material;
    };
    Marker markerOf(const Node& node) {
        Marker marker;
        const Json& json = entry("nodes", node.number);
        if (!isThere(member(json, "mesh"))) {
            return marker;
        }
        const std::size_t number = countOf(json, "mesh");
        const std::string mesh = shownName(entry("meshes", number), "mesh", number);
        const float side = node.place.isMirrored() ? -1.0f : 1.0f;
        for (const Json& primitive : listOf(entry("meshes", number), "primitives")) {
            const Column places = column(countOf(member(primitive, "attributes"), "POSITION"), "VEC3", "corners");
            std::optional<Column> order;
            if (isThere(member(primitive, "indices"))) {
                order = column(countOf(primitive, "indices"), "SCALAR", "triangles");
            }
            const std::size_t count = order ? order->count : places.count;
            m_marker_corners += places.count + count;
            if (places.component != F32 || (order && order->component == F32) || m_marker_corners > 4 * m_limits.corners) {
                refuse("the {} is no good for what its name says: a simple shape is enough", mesh);
            }
            std::vector<Vec3f> corners(places.count);
            for (std::size_t i = 0; i < places.count; i++) {
                const std::size_t at = places.at(i);
                const Vec3f place = corners[i] = ours(node.place({f32At(places.bytes, at), f32At(places.bytes, at + 4), f32At(places.bytes, at + 8)}));
                for (const float distance : {place.x, place.y, place.z}) {
                    if (!(std::abs(distance) <= m_limits.size)) {
                        refuse("the {} goes further than {} metres from the middle", mesh, m_limits.size);
                    }
                }
                take(marker.box, {place, place});
            }
            for (std::size_t i = 0; i + 2 < count; i += 3) {
                std::array<std::size_t, 3> numbers;
                for (std::size_t corner = 0; corner < 3; corner++) {
                    numbers[corner] = order ? indexAt(*order, i + corner) : i + corner;
                    if (numbers[corner] >= corners.size()) {
                        refuse("the triangles of the {} are damaged", mesh);
                    }
                }
                const Vec3f& from = corners[numbers[0]];
                const Vec3f normal = RR_vec3Scale(RR_vec3Cross(RR_vec3Sub(corners[numbers[1]], from), RR_vec3Sub(corners[numbers[2]], from)), side);
                marker.faces = RR_vec3Add(marker.faces, normal);
                marker.size += std::sqrt(RR_vec3Dot(normal, normal));
            }
            if (!marker.material && isThere(member(primitive, "material"))) {
                marker.material = countOf(primitive, "material");
            }
        }
        return marker;
    }
    static void take(std::optional<GlbBox>& all, const GlbBox& box) {
        if (!all) {
            all = box;
        }
        all->lowest = {std::min(all->lowest.x, box.lowest.x), std::min(all->lowest.y, box.lowest.y), std::min(all->lowest.z, box.lowest.z)};
        all->highest = {std::max(all->highest.x, box.highest.x), std::max(all->highest.y, box.highest.y), std::max(all->highest.z, box.highest.z)};
    }

    // Its middle, or where an empty is.
    static Vec3f middleOf(const Marker& marker, const Node& node) {
        return marker.box ? RR_vec3Scale(RR_vec3Add(marker.box->lowest, marker.box->highest), 0.5f) : ours(node.place({0, 0, 0}));
    }
    // The way that its face looks. A closed shape looks everywhere: then it is its own z axis in Blender, as for an empty.
    static Vec3f wayOf(const Marker& marker, const Node& node) {
        constexpr float CLOSED = 0.01f, LEAST = 1e-12f;
        const float open = std::sqrt(RR_vec3Dot(marker.faces, marker.faces));
        Vec3f way = open > CLOSED * marker.size && open > LEAST ? RR_vec3Scale(marker.faces, 1 / open) : ours(RR_vec3Sub(node.place({0, 1, 0}), node.place({0, 0, 0})));
        const float length = std::sqrt(RR_vec3Dot(way, way));
        return length > LEAST ? RR_vec3Scale(way, 1 / length) : Vec3f{0, 0, 1};
    }

    // One of the object's own properties, which in Blender are its custom properties.
    float property(const Node& node, const char* name, float otherwise, float least, float most) const {
        const Json& value = member(member(entry("nodes", node.number), "extras"), name);
        const float number = isThere(value) ? numberFrom(value, name) : otherwise;
        if (isThere(value) && !(number >= least && number <= most)) {
            refuse("the '{}' of the {} should be from {} to {}", name, shownName(entry("nodes", node.number), "object", node.number), least, most);
        }
        return number;
    }

    // Its own property, or else its name, or else the color of its material, unless that is grey as a new one is.
    LightColor colorOf(const Node& node, const Marker& marker, const LightColor& by_name) const {
        const Json& extras = member(entry("nodes", node.number), "extras");
        if (const std::string* const text = member(extras, "color").as<std::string>()) {
            std::array<std::uint8_t, 3> parts{};
            bool is_right = text->size() == 7 && text->front() == '#';
            for (std::size_t i = 0; is_right && i < 6; i++) {
                const char c = (*text)[i + 1];
                const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
                is_right = digit >= 0;
                parts[i / 2] = static_cast<std::uint8_t>(parts[i / 2] * 16 + std::max(digit, 0));
            }
            if (!is_right) {
                refuse("the 'color' of the {} should be one such as \"#ff8000\"", shownName(entry("nodes", node.number), "object", node.number));
            }
            return {parts[0], parts[1], parts[2]};
        }
        if (isThere(member(extras, "color"))) {  // chosen in Blender, whose colors are as light is
            const auto light = numbersOf<3>(extras, "color", {1, 1, 1});
            return {toByte(toShown(light[0])), toByte(toShown(light[1])), toByte(toShown(light[2]))};
        }
        if (!by_name.isUsual() || !marker.material) {
            return by_name;
        }
        constexpr float GREY = 0.1f, DARK = 0.02f;
        const auto factor = numbersOf<4>(member(entry("materials", *marker.material), "pbrMetallicRoughness"), "baseColorFactor", {1, 1, 1, 1});
        const std::array<float, 3> shown = {toShown(factor[0]), toShown(factor[1]), toShown(factor[2])};
        const auto [least, most] = std::ranges::minmax(shown);
        if (most < DARK || most - least < GREY * most) {
            return {};
        }
        return {toByte(shown[0] / most), toByte(shown[1] / most), toByte(shown[2] / most)};
    }

    void readMarker(const Node& node, const Purpose& purpose) {
        const Marker marker = markerOf(node);
        if (purpose.use == Use::COLLISION) {
            if (marker.box) {
                take(m_out.collision, *marker.box);
            }
            return;
        }
        if (purpose.use == Use::EMITTER) {
            if (m_out.model.emitters.size() >= MAX_GLB_EMITTERS) {
                refuse("it has more than {} objects that particles come out of", MAX_GLB_EMITTERS);
            }
            const Json& json = entry("nodes", node.number);
            m_out.model.emitters.push_back({shownName(json, "object", node.number), middleOf(marker, node), wayOf(marker, node), node.bone, writeJson(member(json, "extras"))});
            return;
        }
        if (m_out.model.lights.size() >= MOST_OBJECT_LIGHTS) {
            refuse("it has more than {} lights", MOST_OBJECT_LIGHTS);
        }
        constexpr float USUAL_GLOW = 0.5f;  // metres, from the middle of a glow to its edge
        ObjectLight light;
        light.kind = purpose.light;
        light.position = middleOf(marker, node);
        light.color = colorOf(node, marker, purpose.color);
        if (marker.box && light.kind == LightKind::GLOW) {  // as large as the object
            const Vec3f size = RR_vec3Sub(marker.box->highest, marker.box->lowest);
            light.glow = std::min(std::max({size.x, size.y, size.z}) / 2 / USUAL_GLOW, LARGEST_GLOW);
        }
        light.glow = property(node, "size", light.glow, 0, LARGEST_GLOW);
        light.halo = property(node, "halo", usualHalo(light.kind, light.glow, false), 0, LARGEST_HALO);
        light.way = wayOf(marker, node);
        light.reach = property(node, "reach", 0, 1, MOST_SPOT_REACH);
        light.angle = property(node, "angle", 0, 1, MOST_SPOT_ANGLE);
        light.intensity = property(node, "intensity", 1, 0, MOST_INTENSITY);
        light.blink_seconds = property(node, "seconds", 1, LEAST_BLINK, MOST_BLINK);
        light.bone = node.bone;
        m_out.model.lights.push_back(light);
    }

    // --- Skin that several bones pull at ---

    struct Skin {
        struct Joint {
            int bone;
            Transform to_place;  // from where a corner is in the mesh to where this bone brings it
        };
        std::vector<Joint> joints;
    };

    // Several objects can have the same one, which is read once.
    const Skin& skinOf(std::size_t number) {
        const auto known = m_skins.find(number);
        return known != m_skins.end() ? known->second : m_skins.emplace(number, readSkin(number)).first->second;
    }
    Skin readSkin(std::size_t number) const {
        const Json& json = entry("skins", number);
        const Json::List& joints = listOf(json, "joints");
        if (joints.size() > m_limits.nodes) {
            refuse("its armature has {} bones, but at most {} are allowed", joints.size(), m_limits.nodes);
        }
        std::optional<Column> from_mesh;
        if (isThere(member(json, "inverseBindMatrices"))) {
            from_mesh = column(countOf(json, "inverseBindMatrices"), "MAT4", "bones");
            if (from_mesh->component != F32 || from_mesh->count < joints.size()) {
                refuse("its bones are damaged");
            }
        }
        Skin skin;
        for (std::size_t i = 0; i < joints.size(); i++) {
            const std::size_t joint = countFrom(joints[i], "joints");
            const auto node = std::ranges::find(m_nodes, joint, &Node::number);
            if (node == m_nodes.end()) {
                refuse("a bone of its armature isn't in the scene");
            }
            Transform inverse;
            for (int row = 0; row < 3 && from_mesh; row++) {
                for (int col = 0; col < 4; col++) {
                    inverse.rows[row][col] = finite(f32At(from_mesh->bytes, from_mesh->at(i) + static_cast<std::size_t>(col * 4 + row) * 4), "bones");
                }
            }
            skin.joints.push_back({node->bone, combine(node->place, inverse)});
        }
        return skin;
    }

    static float finite(float number, std::string_view what) {
        if (!(std::abs(number) < 1e9f)) {
            refuse("its {} are damaged", what);
        }
        return number;
    }

    // Whole numbers count as parts of their largest one.
    static float partAt(const Column& column, std::size_t at, std::size_t i) {
        return column.component == F32   ? finite(f32At(column.bytes, at + i * 4), "weights")
               : column.component == U8  ? static_cast<float>(column.bytes[at + i]) / 255
               : column.component == U16 ? static_cast<float>(column.bytes[at + i * 2] | column.bytes[at + i * 2 + 1] << 8) / 65535
                                         : 0;
    }

    struct SkinCorner {
        Vec3f place;  // in the file's axes
        std::array<std::pair<int, float>, 4> pulls;  // bones, and how much each counts
    };
    std::vector<SkinCorner> placeSkin(const Json& attributes, const Skin& skin, const Column& places, const std::string& mesh) {
        m_skinned += places.count;
        if (m_skinned > MOST_SKINNED) {
            refuse("its objects on bones have too many corners together");
        }
        const Column joints = column(countOf(attributes, "JOINTS_0"), "VEC4", "bones");
        const Column weights = column(countOf(attributes, "WEIGHTS_0"), "VEC4", "weights");
        if ((joints.component != U8 && joints.component != U16) || joints.count != places.count || weights.count != places.count) {
            refuse("the {} doesn't fit its bones", mesh);
        }
        std::vector<SkinCorner> corners(places.count);
        for (std::size_t i = 0; i < places.count; i++) {
            const std::size_t at = places.at(i);
            const Vec3f place = {f32At(places.bytes, at), f32At(places.bytes, at + 4), f32At(places.bytes, at + 8)};
            float sum = 0;
            for (std::size_t k = 0; k < 4; k++) {
                const std::size_t from = joints.at(i) + k * (joints.component == U8 ? 1 : 2);
                const std::size_t joint = joints.component == U8 ? joints.bytes[from] : joints.bytes[from] | joints.bytes[from + 1] << 8;
                const float weight = partAt(weights, weights.at(i), k);
                if (!(weight >= 0) || (weight > 0 && joint >= skin.joints.size())) {
                    refuse("the {} doesn't fit its bones", mesh);
                }
                if (weight > 0) {
                    corners[i].pulls[k] = {skin.joints[joint].bone, weight};
                    corners[i].place = RR_vec3Add(corners[i].place, RR_vec3Scale(skin.joints[joint].to_place(place), weight));
                    sum += weight;
                }
            }
            if (!(sum > 0.01f)) {
                refuse("a corner of the {} belongs to no bone", mesh);
            }
            corners[i].place = RR_vec3Scale(corners[i].place, 1 / sum);
        }
        return corners;
    }

    static int strongestBone(const std::vector<SkinCorner>& corners, const std::array<std::size_t, 3>& triangle) {
        std::map<int, float> sums;
        for (const std::size_t corner : triangle) {
            for (const auto& [bone, weight] : corners[corner].pulls) {
                sums[bone] += weight;
            }
        }
        return std::ranges::max_element(sums, {}, [](const auto& sum) { return sum.second; })->first;
    }

    // --- Triangles ---

    // The same corner once for each bone that it is on: a list of what is in m_level.vertices already.
    using KnownCorners = std::map<std::pair<std::size_t, int>, std::uint32_t>;

    void readTriangles(const Json& primitive, const Node& node, const Skin* skin, const std::string& mesh) {
        constexpr std::size_t TRIANGLES = 4;
        if (countOf(primitive, "mode", TRIANGLES) != TRIANGLES) {
            refuse("the {} has points or lines, or its triangles are in strips", mesh);
        }
        const Json& attributes = member(primitive, "attributes");
        const Column places = column(countOf(attributes, "POSITION"), "VEC3", "corners");
        if (places.component != F32) {
            refuse("the corners of the {} are no decimal numbers", mesh);
        }
        const std::size_t material = isThere(member(primitive, "material")) ? countOf(primitive, "material") : NO_MATERIAL;
        const Json& materials = material != NO_MATERIAL ? entry("materials", material) : NOTHING;
        const Json& picture = member(member(materials, "pbrMetallicRoughness"), "baseColorTexture");

        const std::string pictured_by = std::format("TEXCOORD_{}", isThere(picture) ? countOf(picture, "texCoord", 0) : 0);
        std::optional<Column> on_picture;
        if (isThere(member(attributes, pictured_by)) && isThere(picture)) {
            on_picture = column(countOf(attributes, pictured_by), "VEC2", "places on the picture");
            if (on_picture->component != F32 || on_picture->count != places.count) {
                refuse("the places on the picture of the {} don't fit its corners", mesh);
            }
        } else if (isThere(picture)) {
            refuse("the {} has a picture, but no UV map that says where on it", mesh);
        }

        std::optional<Column> colors;
        if (m_limits.has_colors && isThere(member(attributes, "COLOR_0"))) {
            const std::size_t number = countOf(attributes, "COLOR_0");
            colors = column(number, textOf(entry("accessors", number), "type", "") == "VEC4" ? "VEC4" : "VEC3", "colours");
            if (colors->count != places.count || colors->component == U32) {
                refuse("the colours of the {} don't fit its corners", mesh);
            }
        }

        const std::vector<SkinCorner> skin_corners = skin != nullptr ? placeSkin(attributes, *skin, places, mesh) : std::vector<SkinCorner>();
        const Transform& transform = node.place;
        const auto addCorner = [&](std::size_t i, int bone) {
            if (m_level.vertices.size() >= m_limits.corners) {
                refuse("it has more than {} corners", m_limits.corners);
            }
            const std::size_t at = places.at(i);
            const Vec3f place = skin != nullptr ? skin_corners[i].place : transform({f32At(places.bytes, at), f32At(places.bytes, at + 4), f32At(places.bytes, at + 8)});
            Vertex& vertex = m_level.vertices.emplace_back();
            vertex.position = ours(place);
            for (const float distance : {place.x, place.y, place.z}) {
                if (!(std::abs(distance) <= m_limits.size)) {
                    refuse("the {} goes further than {} metres from the middle", mesh, m_limits.size);
                }
            }
            if (bone != 0) {
                vertex.position = seenFrom(m_bones_at_rest[static_cast<std::size_t>(bone)], {vertex.position, {}}).position;
            }
            if (colors) {
                m_out.colors.resize((m_level.vertices.size() - 1) * 4, 255);  // those of meshes without any
                for (std::size_t part = 0; part < 3; part++) {
                    m_out.colors.push_back(colorPart(*colors, i, part));
                }
                m_out.colors.push_back(255);
            }
            if (on_picture) {
                const std::size_t uv = on_picture->at(i);
                vertex.u = f32At(on_picture->bytes, uv);
                vertex.v = f32At(on_picture->bytes, uv + 4);
                if (!(std::abs(vertex.u) < 1000 && std::abs(vertex.v) < 1000)) {
                    refuse("the places on the picture of the {} are damaged", mesh);
                }
            }
        };
        const std::size_t first = m_level.vertices.size();
        for (std::size_t i = 0; i < places.count && skin == nullptr; i++) {
            addCorner(i, node.bone);
        }
        KnownCorners known;

        std::optional<Column> order;
        if (isThere(member(primitive, "indices"))) {
            order = column(countOf(primitive, "indices"), "SCALAR", "triangles");
            if (order->component == F32) {
                refuse("the triangles of the {} are damaged", mesh);
            }
        }
        const std::size_t count = order ? order->count : places.count;
        const bool has_back = member(materials, "doubleSided").as<bool>() != nullptr && *member(materials, "doubleSided").as<bool>();
        const std::size_t triangles = count / 3 * (has_back ? 2 : 1);
        if (count % 3 != 0 || triangles > m_limits.triangles || m_triangle_count > m_limits.triangles - triangles) {
            refuse("{}", count % 3 != 0 ? std::format("the triangles of the {} are damaged", mesh) : std::format("it has more than {} triangles", m_limits.triangles));
        }
        m_triangle_count += triangles;
        m_materials.insert(material);
        if (m_materials.size() > m_limits.materials) {
            refuse("it has more than {} materials", m_limits.materials);
        }
        const bool is_mirrored = skin == nullptr && transform.isMirrored();
        for (std::size_t i = 0; i < count; i += 3) {
            std::array<std::size_t, 3> numbers;
            for (std::size_t corner = 0; corner < 3; corner++) {
                numbers[corner] = order ? indexAt(*order, i + corner) : i + corner;
                if (numbers[corner] >= places.count) {
                    refuse("the triangles of the {} are damaged", mesh);
                }
            }
            const int bone = skin != nullptr ? strongestBone(skin_corners, numbers) : node.bone;
            std::array<std::uint32_t, 3> triangle;
            for (std::size_t corner = 0; corner < 3; corner++) {
                if (skin == nullptr) {
                    triangle[corner] = static_cast<std::uint32_t>(first + numbers[corner]);
                    continue;
                }
                const auto [found, is_new] = known.try_emplace({numbers[corner], bone}, static_cast<std::uint32_t>(m_level.vertices.size()));
                if (is_new) {
                    addCorner(numbers[corner], bone);
                }
                triangle[corner] = found->second;
            }
            if (is_mirrored) {
                std::swap(triangle[1], triangle[2]);
            }
            addNormal(triangle);
            std::vector<std::uint32_t>& corners = m_triangles[{material, bone}];
            corners.insert(corners.end(), triangle.begin(), triangle.end());
            if (has_back) {
                corners.insert(corners.end(), {triangle[0], triangle[2], triangle[1]});
            }
        }
    }

    // glTF's colours are as light is; ours are as they are shown.
    static std::uint8_t colorPart(const Column& colors, std::size_t corner, std::size_t part) {
        const std::size_t at = colors.at(corner);
        const float light = colors.component == U8    ? static_cast<float>(colors.bytes[at + part]) / 255
                            : colors.component == U16 ? static_cast<float>(colors.bytes[at + 2 * part] | colors.bytes[at + 2 * part + 1] << 8) / 65535
                                                      : f32At(colors.bytes, at + 4 * part);
        return toByte(toShown(light));
    }

    static std::size_t indexAt(const Column& column, std::size_t i) {
        const std::size_t at = column.at(i);
        return column.component == U8 ? column.bytes[at] : column.component == U16 ? column.bytes[at] | column.bytes[at + 1] << 8 : u32At(column.bytes, at);
    }

    // The larger a triangle, the more it counts for its corners.
    void addNormal(const std::array<std::uint32_t, 3>& triangle) {
        const Vec3f& a = m_level.vertices[triangle[0]].position;
        const Vec3f normal = RR_vec3Cross(RR_vec3Sub(m_level.vertices[triangle[1]].position, a), RR_vec3Sub(m_level.vertices[triangle[2]].position, a));
        for (const std::uint32_t corner : triangle) {
            m_level.vertices[corner].normal = RR_vec3Add(m_level.vertices[corner].normal, normal);
        }
    }
    void setNormals() {
        for (Vertex& vertex : m_level.vertices) {
            const float length = std::sqrt(RR_vec3Dot(vertex.normal, vertex.normal));
            vertex.normal = length > 0 ? RR_vec3Scale(vertex.normal, 1 / length) : Vec3f{0, 0, 1};
        }
    }

    // --- What moves ---

    // The game moves and turns things, but doesn't make them larger.
    static bool isMovement(std::string_view path) { return path == "translation" || path == "rotation"; }

    // How one node of the file moves.
    struct Channel {
        std::size_t node;  // in m_nodes
        bool turns = false;
        bool jumps = false;  // from one value to the next, without anything between them
        std::vector<float> times;
        std::vector<std::array<float, 4>> values;

        std::array<float, 4> at(float time) const {
            const auto after = std::ranges::upper_bound(times, time);
            if (after == times.begin()) {
                return values.front();
            }
            const auto before = static_cast<std::size_t>(after - times.begin()) - 1;
            if (after == times.end() || jumps) {
                return values[before];
            }
            const float part = (time - times[before]) / (times[before + 1] - times[before]);
            const std::array<float, 4>&a = values[before], &b = values[before + 1];
            if (turns) {
                const Quat turn = RR_quatSlerp(part, {a[0], a[1], a[2], a[3]}, {b[0], b[1], b[2], b[3]});
                return {turn.x, turn.y, turn.z, turn.w};
            }
            return {a[0] + (b[0] - a[0]) * part, a[1] + (b[1] - a[1]) * part, a[2] + (b[2] - a[2]) * part, 0};
        }
    };
    struct Movement {
        std::vector<Channel> channels;
        float begins = 0, seconds = 0;
        std::size_t moments = 0;  // that it is looked at, at even distances

        float timeOf(std::size_t moment) const { return begins + seconds * static_cast<float>(moment) / static_cast<float>(moments - 1); }
    };

    Channel channelOf(const Json& animation, const Json& json, std::size_t node, bool turns) {
        const Json::List& samplers = listOf(animation, "samplers");
        const std::size_t number = countOf(json, "sampler");
        if (number >= samplers.size()) {
            refuse("an animation of it is damaged");
        }
        const Json& sampler = samplers[number];
        const Column times = column(countOf(sampler, "input"), "SCALAR", "moments of an animation");
        const Column values = column(countOf(sampler, "output"), turns ? "VEC4" : "VEC3", "poses of an animation");
        const std::string_view kind = textOf(sampler, "interpolation", "LINEAR");
        const std::size_t each = kind == "CUBICSPLINE" ? 3 : 1;  // of which the middle one is the pose
        if (times.component != F32 || values.component != F32 || times.count > MOST_KEYS || values.count != times.count * each) {
            refuse("an animation of it is damaged, or stored in a way that the game doesn't know");
        }
        m_key_count += times.count;
        if (m_key_count > MOST_ALL_KEYS) {
            refuse("its animations have too many keys");
        }
        Channel channel = {.node = node, .turns = turns, .jumps = kind == "STEP", .times = {}, .values = {}};
        for (std::size_t i = 0; i < times.count; i++) {
            const float time = f32At(times.bytes, times.at(i));
            if (!(time >= 0 && time <= MAX_GLB_SECONDS) || (i > 0 && !(time > channel.times.back()))) {
                refuse("an animation of it is damaged or takes longer than {} seconds", MAX_GLB_SECONDS);
            }
            channel.times.push_back(time);
            const std::size_t at = values.at(i * each + each / 2);
            std::array<float, 4>& value = channel.values.emplace_back();
            for (std::size_t k = 0; k < (turns ? 4u : 3u); k++) {
                value[k] = finite(f32At(values.bytes, at + k * 4), "animations");
            }
            if (turns) {
                const Quat turn = rotationFrom(value);
                value = {turn.x, turn.y, turn.z, turn.w};
            }
        }
        return channel;
    }

    Movement movementOf(const Json& animation) {
        constexpr float MOMENTS_A_SECOND = 30;
        Movement movement;
        float ends = 0;
        movement.begins = MAX_GLB_SECONDS;
        for (const Json& channel : listOf(animation, "channels")) {
            const Json& target = member(channel, "target");
            const std::string_view path = textOf(target, "path", "");
            const auto node = isThere(member(target, "node")) ? std::ranges::find(m_nodes, countOf(target, "node"), &Node::number) : m_nodes.end();
            if (node == m_nodes.end() || !isMovement(path) || isThere(member(entry("nodes", node->number), "matrix"))) {
                continue;
            }
            m_channel_count += 1;
            if (m_channel_count > m_limits.nodes * 8) {
                refuse("it has too many animations");
            }
            movement.channels.push_back(channelOf(animation, channel, static_cast<std::size_t>(node - m_nodes.begin()), path == "rotation"));
            movement.begins = std::min(movement.begins, movement.channels.back().times.front());
            ends = std::max(ends, movement.channels.back().times.back());
        }
        movement.seconds = std::max(ends - movement.begins, 0.0f);
        movement.moments = static_cast<std::size_t>(std::lround(movement.seconds * MOMENTS_A_SECOND)) + 1;
        movement.moments = std::max<std::size_t>(movement.moments, 2);
        // A small file can ask for a lot of work.
        m_work += movement.channels.empty() ? 0 : movement.moments * m_nodes.size();
        if (m_work > MOST_WORK) {
            refuse("its animations are too long together");
        }
        return movement;
    }

    // Where every node is at that time.
    std::vector<Transform> placesAt(const Movement& movement, float time) const {
        std::map<std::size_t, Placing> moved;
        for (const Channel& channel : movement.channels) {
            const auto [placing, is_new] = moved.try_emplace(channel.node);
            if (is_new) {
                placing->second = placingOf(entry("nodes", m_nodes[channel.node].number));
            }
            const std::array<float, 4> value = channel.at(time);
            if (channel.turns) {
                placing->second.turn = {value[0], value[1], value[2], value[3]};
            } else {
                placing->second.move = {value[0], value[1], value[2]};
            }
        }
        std::vector<Transform> places(m_nodes.size());
        for (std::size_t i = 0; i < m_nodes.size(); i++) {
            const auto placing = moved.find(i);
            const Transform from_parent = placing != moved.end() ? transformOf(placing->second) : m_nodes[i].from_parent;
            places[i] = m_nodes[i].parent == NONE ? from_parent : combine(places[static_cast<std::size_t>(m_nodes[i].parent)], from_parent);
        }
        return places;
    }

    static bool isSame(const Rigid& a, const Rigid& b) {
        constexpr float CLOSE = 0.002f;     // metres
        constexpr float SAME_WAY = 0.99999f;  // half a degree
        const float along = a.rotation.x * b.rotation.x + a.rotation.y * b.rotation.y + a.rotation.z * b.rotation.z + a.rotation.w * b.rotation.w;
        return RR_vec3Distance(a.position, b.position) < CLOSE && std::abs(along) > SAME_WAY;
    }

    // "Walk Cycle" is "walk_cycle". Empty if nothing is left of it.
    static std::string safeName(const std::string* name) {
        std::string safe;
        for (const char c : name != nullptr ? std::string_view(*name) : std::string_view()) {
            const char lower = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
            safe += (lower >= 'a' && lower <= 'z') || (lower >= '0' && lower <= '9') ? lower : '_';
        }
        return safe.substr(0, MAX_NAME_LENGTH);
    }

    bool isAtRest(const PartMotion& motion) const {
        const Bone& rest = m_level.bones[static_cast<std::size_t>(motion.bone)];
        for (std::size_t i = 0; i < motion.positions.size(); i++) {
            if (!isSame({motion.positions[i], motion.rotations[i]}, {rest.position, rest.rotation})) {
                return false;
            }
        }
        return true;
    }

    // Those that always run go on at the same time, each over and over: of several that move the same bone, the first one.
    void readMotions() {
        std::set<int> has_one;
        for (const Json& animation : listOf(m_json, "animations")) {
            const Movement movement = movementOf(animation);
            std::map<int, PartMotion> motions;  // by bone
            for (const Channel& channel : movement.channels) {
                const int bone = m_nodes[channel.node].bone;
                if (movement.seconds > 0 && !m_level.bones[static_cast<std::size_t>(bone)].is_wheel) {
                    motions[bone] = {bone, movement.seconds, {}, {}};
                }
            }
            if (motions.empty()) {
                continue;
            }
            std::vector<Rigid> bones(m_level.bones.size());
            for (std::size_t moment = 0; moment < movement.moments; moment++) {
                const std::vector<Transform> places = placesAt(movement, movement.timeOf(moment));
                for (std::size_t i = 0; i < m_nodes.size(); i++) {
                    const int bone = m_nodes[i].bone;
                    const int above = m_nodes[i].parent == NONE ? 0 : m_nodes[static_cast<std::size_t>(m_nodes[i].parent)].bone;
                    if (bone != above) {
                        Rigid& now = bones[static_cast<std::size_t>(bone)];
                        now = rigidOf(places[i]);
                        now.rotation = m_level.bones[static_cast<std::size_t>(bone)].is_wheel ? Quat{} : now.rotation;  // as in addBones()
                    }
                }
                for (auto& [bone, motion] : motions) {
                    const int above = m_level.bones[static_cast<std::size_t>(bone)].parent;
                    const Rigid from_parent = seenFrom(bones[static_cast<std::size_t>(above)], bones[static_cast<std::size_t>(bone)]);
                    motion.positions.push_back(from_parent.position);
                    motion.rotations.push_back(from_parent.rotation);
                }
            }
            NamedMotion named = {safeName(member(animation, "name").as<std::string>()), {}};
            for (auto& [bone, motion] : motions) {
                const bool always_runs = has_one.insert(bone).second;
                if (isAtRest(motion)) {
                    continue;
                }
                if (always_runs) {
                    m_out.model.motions.push_back(motion);
                }
                named.motions.push_back(std::move(motion));
            }
            if (!named.name.empty()) {
                m_out.model.animations.push_back(std::move(named));
            }
        }
    }

    // --- What turns because of its name ---

    // What it says about itself: in Blender these are custom properties of the object.
    PartTurn turnOf(const Node& node) const {
        const Json& json = entry("nodes", node.number);
        const std::string name = shownName(json, "object", node.number);
        const Json& more = member(json, "extras");
        const float speed = isThere(member(more, "speed")) ? numberFrom(member(more, "speed"), "speed") : 90;
        if (std::abs(speed) > MAX_GLB_TURN) {
            refuse("the {} turns faster than {} degrees a second", name, MAX_GLB_TURN);
        }
        Vec3f axis = {1, 0, 0};
        if (const std::string* const way = member(more, "axis").as<std::string>()) {
            if (*way != "ahead" && *way != "left" && *way != "up") {
                refuse("the axis of the {} is neither ahead nor left nor up", name);
            }
            axis = {*way == "ahead" ? 1.0f : 0.0f, *way == "left" ? 1.0f : 0.0f, *way == "up" ? 1.0f : 0.0f};
        } else if (isThere(member(more, "axis"))) {
            const auto [x, y, z] = numbersOf<3>(more, "axis", {1, 0, 0});
            axis = {x, y, z};
        }
        if (!(RR_vec3Dot(axis, axis) > 1e-6f)) {
            refuse("the axis of the {} has no direction", name);
        }
        const Json& wind = member(more, "wind");
        const bool* const is_on = wind.as<bool>();
        const bool with_wind = is_on != nullptr ? *is_on : isThere(wind) && numberFrom(wind, "wind") != 0;
        // From its parent, as its place at rest.
        const int above = m_level.bones[static_cast<std::size_t>(node.bone)].parent;
        axis = RR_quatRotate(conjugate(m_bones_at_rest[static_cast<std::size_t>(above)].rotation), axis);
        RR_vec3Normalize(axis);
        return {node.bone, axis, speed * PI / 180, with_wind};
    }

    // Not those that the file has an animation for.
    void addTurns() {
        for (const Node& node : m_nodes) {
            if (turnsByName(node) && std::ranges::find(m_out.model.motions, node.bone, &PartMotion::bone) == m_out.model.motions.end()) {
                m_out.model.turns.push_back(turnOf(node));
            }
        }
    }

    // --- How people move ---

    Animation movementOn(const Skeleton& skeleton, std::string_view wanted) {
        // The nodes that are its bones, and where those of the game are at rest.
        const std::size_t count = skeleton.names.size();
        std::vector<int> nodes(count, NONE);
        for (std::size_t i = 0; i < m_nodes.size(); i++) {
            const std::string* const name = nameOf(m_nodes[i]);
            const auto bone = name != nullptr ? std::ranges::find(skeleton.names, std::string_view(*name)) : skeleton.names.end();
            if (bone != skeleton.names.end() && nodes[static_cast<std::size_t>(bone - skeleton.names.begin())] == NONE) {
                nodes[static_cast<std::size_t>(bone - skeleton.names.begin())] = static_cast<int>(i);
            }
        }
        const auto isBone = [&](std::size_t node) { return std::ranges::find(nodes, static_cast<int>(node)) != nodes.end(); };
        std::optional<Movement> chosen;
        for (const Json& animation : listOf(m_json, "animations")) {
            const std::string* const name = member(animation, "name").as<std::string>();
            const bool is_wanted = name != nullptr && *name == wanted;
            if (chosen && !is_wanted) {
                continue;
            }
            Movement movement = movementOf(animation);
            if (movement.seconds > 0 && std::ranges::any_of(movement.channels, isBone, &Channel::node)) {
                chosen = std::move(movement);
                if (is_wanted) {
                    break;
                }
            }
        }
        if (!chosen) {
            refuse("there is no animation in it that moves a bone such as '{}'", skeleton.names.front());
        }
        Animation animation;
        animation.seconds = chosen->seconds;
        if (skeleton.level == nullptr) {
            return animation;
        }
        const std::vector<Bone>& bones = skeleton.level->bones;
        std::vector<Rigid> rests(count + 1);  // the game's own, as `bones`
        for (std::size_t i = 0; i <= count; i++) {
            const Rigid from_parent = {bones[i].position, bones[i].rotation};
            rests[i] = bones[i].parent == Bone::NONE ? from_parent : combine(rests[static_cast<std::size_t>(bones[i].parent)], from_parent);
        }
        animation.tracks.resize(count);
        animation.moves.resize(count);
        std::vector<Rigid> now(count + 1);
        for (std::size_t moment = 0; moment < chosen->moments; moment++) {
            const std::vector<Transform> places = placesAt(*chosen, chosen->timeOf(moment));
            now[0] = rests[0];
            for (std::size_t i = 0; i < count; i++) {
                const Bone& bone = bones[i + 1];
                const Rigid& parent = now[static_cast<std::size_t>(bone.parent)];
                if (nodes[i] == NONE) {
                    now[i + 1] = combine(parent, {bone.position, bone.rotation});
                } else {
                    // However the file's bone lies: ours is fixed to it as it is at rest.
                    const auto node = static_cast<std::size_t>(nodes[i]);
                    now[i + 1] = combine(rigidOf(places[node]), seenFrom(rigidOf(m_nodes[node].place), rests[i + 1]));
                }
                const Rigid from_parent = seenFrom(parent, now[i + 1]);
                animation.moves[i] = animation.moves[i] || !isSame(from_parent, {bone.position, bone.rotation});
                addKeys(animation, i, from_parent, chosen->seconds * static_cast<float>(moment) / static_cast<float>(chosen->moments - 1));
            }
        }
        return animation;
    }

    // As the game keeps its own.
    static void addKeys(Animation& animation, std::size_t bone, const Rigid& pose, float seconds) {
        constexpr float CENTIMETRES = 100, TIME_UNITS = 256;
        BoneTrack& track = animation.tracks[bone];
        const float time = seconds * TIME_UNITS;
        track.rotations.push_back({pose.rotation, time});
        if (!track.positions.empty()) {
            track.positions.back().original_span = time - track.positions.back().time;
        }
        track.positions.push_back({RR_vec3Scale(pose.position, CENTIMETRES / KEY_UNIT), time, 0});
        animation.length = time;
    }

    // --- Pictures ---

    Texture textureOf(std::size_t number) {
        const Json& material = number != NO_MATERIAL ? entry("materials", number) : NOTHING;
        const Json& look = member(material, "pbrMetallicRoughness");
        const Json& picture = member(look, "baseColorTexture");
        const auto factor = numbersOf<4>(look, "baseColorFactor", {1, 1, 1, 1});
        const std::string_view alpha = textOf(material, "alphaMode", "OPAQUE");

        Texture texture;
        texture.draw_mode = alpha == "MASK" ? DrawMode::CUT_OUT : alpha == "BLEND" ? DrawMode::SEE_THROUGH : DrawMode::SOLID;
        GlbPixels pixels = {1, 1, {255, 255, 255, 255}};
        if (isThere(picture)) {
            if (isThere(member(member(picture, "extensions"), "KHR_texture_transform"))) {
                refuse("the {} moves its picture with a mapping node, which the game doesn't know: change the UV map instead", shownName(material, "material", number));
            }
            const Json& source = entry("textures", countOf(picture, "index"));
            if (isThere(member(source, "sampler"))) {
                constexpr std::size_t CLAMP = 33071;
                texture.repeats = countOf(entry("samplers", countOf(source, "sampler")), "wrapS", 0) != CLAMP;
            }
            pixels = pixelsOf(countOf(source, "source"));
        }
        const std::array<float, 4> scale = {toShown(factor[0]), toShown(factor[1]), toShown(factor[2]), std::clamp(factor[3], 0.0f, 1.0f)};
        const std::uint8_t cut_off = toByte(isThere(member(material, "alphaCutoff")) ? numberFrom(member(material, "alphaCutoff"), "alphaCutoff") : 0.5f);
        for (std::size_t i = 0; i < pixels.rgba.size(); i++) {
            std::uint8_t& value = pixels.rgba[i];
            value = toByte(static_cast<float>(value) / 255 * scale[i % 4]);
            if (i % 4 == 3 && texture.draw_mode != DrawMode::SEE_THROUGH) {
                value = texture.draw_mode == DrawMode::SOLID || value >= cut_off ? 255 : 0;
            }
        }
        m_pixel_count += pixels.rgba.size() / 4;
        if (m_pixel_count > m_limits.pixels) {
            refuse("the pictures of its materials have more than {} pixels together", m_limits.pixels);
        }
        texture.width = pixels.width;
        texture.height = pixels.height;
        texture.pixels = std::move(pixels.rgba);
        return texture;
    }

    // Several materials can have the same picture.
    const GlbPixels& pixelsOf(std::size_t number) {
        const auto [known, is_new] = m_pixels.try_emplace(number);
        if (is_new) {
            known->second = unpack(number);
        }
        return known->second;
    }
    GlbPixels unpack(std::size_t number) const {
        const Json& image = entry("images", number);
        const std::string name = shownName(image, "picture", number);
        if (!isThere(member(image, "bufferView"))) {
            refuse("the {} is in another file: export it as 'glTF Binary (.glb)'", name);
        }
        const ByteSpan png = bufferView(countOf(image, "bufferView"));
        checkPng(png, name);
        if (m_read_png == nullptr) {
            const std::uint32_t width = png[18] << 8 | png[19], height = png[22] << 8 | png[23];
            return {static_cast<int>(width), static_cast<int>(height), std::vector<std::uint8_t>(std::size_t{4} * width * height, 255)};
        }
        std::optional<GlbPixels> pixels = (*m_read_png)(png);
        if (!pixels || pixels->width <= 0 || pixels->height <= 0 || pixels->width > MAX_GLB_PICTURE || pixels->height > MAX_GLB_PICTURE ||
            pixels->rgba.size() != std::size_t{4} * pixels->width * pixels->height) {
            refuse("the {} is damaged", name);
        }
        return std::move(*pixels);
    }

    const PngReader* m_read_png;  // null: only checks
    GlbLimits m_limits;
    ByteSpan m_bin;
    Json m_json;
    DetailLevel m_level;
    std::span<const std::string> m_wanted_parts;  // the nodes that have to be bones
    std::vector<Node> m_nodes;
    std::vector<Rigid> m_bones_at_rest;  // as m_level.bones, but from the model's origin
    std::map<std::pair<std::size_t, int>, std::vector<std::uint32_t>> m_triangles;  // by material and bone, three corners each
    std::set<std::size_t> m_materials;
    std::size_t m_channel_count = 0, m_key_count = 0, m_skinned = 0, m_work = 0;
    std::map<std::size_t, Skin> m_skins;
    std::size_t m_triangle_count = 0, m_marker_corners = 0;
    std::map<std::size_t, GlbPixels> m_pixels;  // by the picture's number
    std::size_t m_pixel_count = 0;
    GlbModel m_out;
};

GlbReader readerOf(std::string_view file, const PngReader* read_png, std::span<const std::string> parts = {}, const GlbLimits& limits = {}) {
    return GlbReader({reinterpret_cast<const std::uint8_t*>(file.data()), file.size()}, read_png, parts, limits);
}

std::optional<GlbModel> read(std::string_view file, const PngReader* read_png, std::span<const std::string> parts, std::string& problem, const GlbLimits& limits) {
    try {
        return readerOf(file, read_png, parts, limits).read();
    } catch (const BadGlb& bad) {
        problem = bad.what();
        return std::nullopt;
    }
}

}  // namespace

TextId glbTexture(std::size_t number) { return TextId::parse(std::format("glb:{}", number)).value_or(TextId()); }

std::optional<GlbModel> checkGlb(std::string_view file, std::string& problem, std::span<const std::string> parts, const GlbLimits& limits) { return read(file, nullptr, parts, problem, limits); }
bool isSafePng(ByteSpan png, const std::string& name, std::string& problem) {
    try {
        checkPng(png, name);
        return true;
    } catch (const BadGlb& bad) {
        problem = bad.what();
        return false;
    }
}

std::optional<GlbModel> readGlb(std::string_view file, const PngReader& read_png, std::string& problem, std::span<const std::string> parts, const GlbLimits& limits) {
    return read(file, &read_png, parts, problem, limits);
}

std::optional<Animation> readGlbAnimation(std::string_view file, const Skeleton& skeleton, std::string_view name, std::string& problem) {
    try {
        return readerOf(file, nullptr).readMovement(skeleton, name);
    } catch (const BadGlb& bad) {
        problem = bad.what();
        return std::nullopt;
    }
}
