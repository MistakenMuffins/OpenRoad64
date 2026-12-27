#include "glb.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

#include "core/json.hpp"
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
    const auto move = numbersOf<3>(node, "translation", {0, 0, 0});
    const auto turn = numbersOf<4>(node, "rotation", {0, 0, 0, 1});
    const auto scale = numbersOf<3>(node, "scale", {1, 1, 1});
    const float length = std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3]);
    if (!(length > 0.5f && length < 2)) {
        refuse("a node is turned by what is no rotation");
    }
    const Quat rotation = {turn[0] / length, turn[1] / length, turn[2] / length, turn[3] / length};
    const std::array<Vec3f, 3> columns = {RR_quatRotate(rotation, {scale[0], 0, 0}), RR_quatRotate(rotation, {0, scale[1], 0}), RR_quatRotate(rotation, {0, 0, scale[2]})};
    for (int column = 0; column < 3; column++) {
        transform.rows[0][column] = columns[static_cast<std::size_t>(column)].x;
        transform.rows[1][column] = columns[static_cast<std::size_t>(column)].y;
        transform.rows[2][column] = columns[static_cast<std::size_t>(column)].z;
    }
    for (std::size_t row = 0; row < 3; row++) {
        transform.rows[row][3] = move[row];
    }
    return transform;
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
    GlbReader(ByteSpan file, const PngReader* read_png) : m_read_png(read_png) {
        constexpr std::uint32_t GLB = 0x46546C67, JSON = 0x4E4F534A, BIN = 0x004E4942;
        constexpr std::size_t MAX_JSON = 1024 * 1024;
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
        if (json_size > MAX_JSON) {
            refuse("its description is longer than {} bytes", MAX_JSON);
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
        m_level.bones.emplace_back();
        readNodes();
        if (m_triangle_count == 0) {
            refuse("there is no triangle in it");
        }
        setNormals();
        // One part for each material, whatever meshes it is on.
        for (const auto& [material, corners] : m_triangles) {
            m_level.parts.push_back({0, glbTexture(m_out.textures.size()), SkinPicture::NONE, static_cast<std::uint32_t>(m_level.indices.size()), static_cast<std::uint32_t>(corners.size())});
            m_level.indices.insert(m_level.indices.end(), corners.begin(), corners.end());
            m_out.textures.push_back(textureOf(material));
        }
        // What one sees through comes last.
        std::ranges::stable_partition(m_level.parts, [&](const ModelPart& part) {
            const auto is_its = [&](const Texture& texture) { return glbTexture(static_cast<std::size_t>(&texture - m_out.textures.data())) == part.texture; };
            return std::ranges::find_if(m_out.textures, is_its)->draw_mode != DrawMode::SEE_THROUGH;
        });
        m_out.model.levels.push_back(std::move(m_level));
        measureModel(m_out.model);
        return std::move(m_out);
    }

private:
    static constexpr std::size_t NO_MATERIAL = SIZE_MAX;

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
        const std::size_t size = each * (type == "VEC3" ? 3 : type == "VEC2" ? 2 : 1);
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

    void readNodes() {
        const Json::List& nodes = listOf(m_json, "nodes");
        if (nodes.size() > MAX_GLB_NODES) {
            refuse("it has {} nodes, but at most {} are allowed", nodes.size(), MAX_GLB_NODES);
        }
        struct Waiting {
            std::size_t node;
            Transform parent;
        };
        std::vector<Waiting> waiting;
        const auto add = [&](const Json::List& list, const Transform& parent) {
            for (auto node = list.rbegin(); node != list.rend(); ++node) {
                waiting.push_back({countFrom(*node, "nodes"), parent});
            }
        };
        if (!isThere(member(m_json, "scenes"))) {
            refuse("there is no scene in it");
        }
        add(listOf(entry("scenes", countOf(m_json, "scene", 0)), "nodes"), {});
        std::vector<bool> is_done(nodes.size());
        while (!waiting.empty()) {
            const Waiting next = waiting.back();
            waiting.pop_back();
            const Json& node = entry("nodes", next.node);
            if (is_done[next.node]) {
                refuse("its {} is in two places at once", shownName(node, "node", next.node));
            }
            is_done[next.node] = true;
            const Transform transform = combine(next.parent, transformOf(node));
            if (isThere(member(node, "mesh"))) {
                const std::size_t mesh = countOf(node, "mesh");
                for (const Json& primitive : listOf(entry("meshes", mesh), "primitives")) {
                    readTriangles(primitive, transform, shownName(entry("meshes", mesh), "mesh", mesh));
                }
            }
            add(listOf(node, "children"), transform);
        }
    }

    void readTriangles(const Json& primitive, const Transform& transform, const std::string& mesh) {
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

        const std::size_t first = m_level.vertices.size();
        if (places.count > MAX_GLB_CORNERS - first) {
            refuse("it has more than {} corners", MAX_GLB_CORNERS);
        }
        for (std::size_t i = 0; i < places.count; i++) {
            const std::size_t at = places.at(i);
            const Vec3f place = transform({f32At(places.bytes, at), f32At(places.bytes, at + 4), f32At(places.bytes, at + 8)});
            Vertex& vertex = m_level.vertices.emplace_back();
            vertex.position = {place.z, place.x, place.y};
            for (const float distance : {place.x, place.y, place.z}) {
                if (!(std::abs(distance) <= MAX_GLB_SIZE)) {
                    refuse("the {} goes further than {} metres from the middle", mesh, MAX_GLB_SIZE);
                }
            }
            if (on_picture) {
                const std::size_t uv = on_picture->at(i);
                vertex.u = f32At(on_picture->bytes, uv);
                vertex.v = f32At(on_picture->bytes, uv + 4);
                if (!(std::abs(vertex.u) < 1000 && std::abs(vertex.v) < 1000)) {
                    refuse("the places on the picture of the {} are damaged", mesh);
                }
            }
        }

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
        if (count % 3 != 0 || triangles > MAX_GLB_TRIANGLES || m_triangle_count > MAX_GLB_TRIANGLES - triangles) {
            refuse("{}", count % 3 != 0 ? std::format("the triangles of the {} are damaged", mesh) : std::format("it has more than {} triangles", MAX_GLB_TRIANGLES));
        }
        m_triangle_count += triangles;
        if (!m_triangles.contains(material) && m_triangles.size() == MAX_GLB_MATERIALS) {
            refuse("it has more than {} materials", MAX_GLB_MATERIALS);
        }
        std::vector<std::uint32_t>& corners = m_triangles[material];
        const bool is_mirrored = transform.isMirrored();
        for (std::size_t i = 0; i < count; i += 3) {
            std::array<std::uint32_t, 3> triangle;
            for (std::size_t corner = 0; corner < 3; corner++) {
                const std::size_t number = order ? indexAt(*order, i + corner) : i + corner;
                if (number >= places.count) {
                    refuse("the triangles of the {} are damaged", mesh);
                }
                triangle[corner] = static_cast<std::uint32_t>(first + number);
            }
            if (is_mirrored) {
                std::swap(triangle[1], triangle[2]);
            }
            addNormal(triangle);
            corners.insert(corners.end(), triangle.begin(), triangle.end());
            if (has_back) {
                corners.insert(corners.end(), {triangle[0], triangle[2], triangle[1]});
            }
        }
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
        if (m_pixel_count > MAX_GLB_PIXELS) {
            refuse("the pictures of its materials have more than {} pixels together", MAX_GLB_PIXELS);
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
    ByteSpan m_bin;
    Json m_json;
    DetailLevel m_level;
    std::map<std::size_t, std::vector<std::uint32_t>> m_triangles;  // by material, three corners each
    std::size_t m_triangle_count = 0;
    std::map<std::size_t, GlbPixels> m_pixels;  // by the picture's number
    std::size_t m_pixel_count = 0;
    GlbModel m_out;
};

std::optional<GlbModel> read(std::string_view file, const PngReader* read_png, std::string& problem) {
    try {
        return GlbReader({reinterpret_cast<const std::uint8_t*>(file.data()), file.size()}, read_png).read();
    } catch (const BadGlb& bad) {
        problem = bad.what();
        return std::nullopt;
    }
}

}  // namespace

TextId glbTexture(std::size_t number) { return TextId::parse(std::format("glb:{}", number)).value_or(TextId()); }

std::optional<GlbModel> checkGlb(std::string_view file, std::string& problem) { return read(file, nullptr, problem); }
std::optional<GlbModel> readGlb(std::string_view file, const PngReader& read_png, std::string& problem) { return read(file, &read_png, problem); }
