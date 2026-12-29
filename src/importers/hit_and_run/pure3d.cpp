#include "pure3d.hpp"

#include <algorithm>
#include <bit>
#include <map>
#include <optional>

#include "importers/importer.hpp"

namespace p3d {
namespace {

constexpr std::size_t HEADER = 12, HOLD_SIZE = 8, LARGEST_FILE = 256 << 20;
constexpr int DEEPEST = 40;

[[noreturn]] void fail(const char* why) { throw ImportProblem(IMPORT_DAMAGED, why); }

// --- Compressed files ---

std::vector<std::uint8_t> unpack(std::vector<std::uint8_t> packed) {
    Reader in(packed);
    if (packed.size() < 8 || in.u32() != 0x5A443350) {  // "P3DZ"
        return packed;
    }
    const std::size_t total = in.u32();
    if (total > LARGEST_FILE) {
        fail("a packed file is too large");
    }
    std::vector<std::uint8_t> out;
    out.reserve(total);
    while (out.size() < total) {
        const std::size_t packed_size = in.u32(), size = in.u32();
        Reader block(in.take(packed_size));
        if (size == 0 || size > total - out.size()) {
            fail("a packed file has a wrong block");
        }
        const std::size_t end = out.size() + size;
        while (out.size() < end) {
            const std::uint8_t token = block.u8();
            std::size_t count = token & 15;
            if (count == 0) {
                count = 15;
                std::uint8_t more = block.u8();
                for (; more == 0; more = block.u8()) {
                    count += 255;
                }
                count += more;
            }
            if (count > end - out.size()) {
                fail("a packed file has a wrong length");
            }
            if (token > 15) {
                const std::size_t back = token >> 4 | static_cast<std::size_t>(block.u8()) << 4;
                if (back == 0 || back > out.size()) {
                    fail("a packed file points before its beginning");
                }
                for (std::size_t i = 0; i < count; i++) {
                    out.push_back(out[out.size() - back]);
                }
            } else {
                const Bytes plain = block.take(count);
                out.insert(out.end(), plain.begin(), plain.end());
            }
        }
    }
    return out;
}

std::vector<Chunk> readChunks(Bytes bytes, int depth) {
    if (depth > DEEPEST) {
        fail("chunks are nested too deeply");
    }
    std::vector<Chunk> chunks;
    while (bytes.size() >= HEADER) {
        Reader header(bytes);
        const std::uint32_t kind = header.u32();
        const std::size_t own = header.u32(), whole = header.u32();
        if (own < HEADER || whole < own || whole > bytes.size()) {
            fail("a chunk has a wrong size");
        }
        chunks.push_back({kind, bytes.subspan(HEADER, own - HEADER), readChunks(bytes.subspan(own, whole - own), depth + 1)});
        bytes = bytes.subspan(whole);
    }
    return chunks;
}

// --- Triangles ---

enum MeshData : std::uint32_t { PLACES = 0x10005, ON_PICTURE = 0x10007, COLORS = 0x10008, INDICES = 0x1000A, CHIP_VALUES = 0x10012, CHIP_COMMANDS = 0x10013, CHIP_COLUMNS = 0x10014 };
enum ChipColumn : std::uint8_t { COLUMN_PLACE = 9, COLUMN_NORMAL = 10, COLUMN_COLOR = 11, COLUMN_ON_PICTURE = 13, COLUMN_HOLD = 255 };
enum ChipIndex : std::uint8_t { NOT_THERE = 0, IN_COMMANDS = 1, INDEX_U8 = 2, INDEX_U16 = 3 };
enum ChipCommand : std::uint8_t { TRIANGLES = 0x90, STRIP = 0x98, FAN = 0xA0 };

// A column of the table that says how the corners are stored.
struct Column {
    std::uint32_t start = 0;
    std::uint8_t what = 0, index = 0, type = 0, shift = 0, step = 0;

    std::size_t valueCount() const { return what == COLUMN_COLOR ? 4 : what == COLUMN_ON_PICTURE ? 2 : 3; }
    std::size_t valueSize() const { return what == COLUMN_COLOR || type < 2 ? 1 : type < 4 ? 2 : 4; }
    std::size_t size() const { return valueCount() * valueSize(); }
};

std::uint16_t bigU16(Bytes bytes) { return static_cast<std::uint16_t>(bytes[0] << 8 | bytes[1]); }
std::uint32_t bigU32(Bytes bytes) { return static_cast<std::uint32_t>(bigU16(bytes)) << 16 | bigU16(bytes.subspan(2)); }

float valueAt(const Column& column, Bytes bytes, std::size_t number) {
    bytes = bytes.subspan(number * column.valueSize());
    const float unit = static_cast<float>(1u << (column.shift & 31));
    switch (column.type) {
    case 0: return bytes[0] / unit;
    case 1: return static_cast<std::int8_t>(bytes[0]) / unit;
    case 2: return bigU16(bytes) / unit;
    case 3: return static_cast<std::int16_t>(bigU16(bytes)) / unit;
    case 4: return std::bit_cast<float>(bigU32(bytes));
    default: fail("a mesh has values of an unknown type");
    }
}

void setCorner(Corner& corner, const Column& column, Bytes bytes) {
    switch (column.what) {
    case COLUMN_PLACE: corner.place = {valueAt(column, bytes, 0), valueAt(column, bytes, 1), valueAt(column, bytes, 2)}; break;
    case COLUMN_COLOR: std::copy_n(bytes.begin(), 4, corner.color.begin()); break;
    case COLUMN_ON_PICTURE:
        corner.u = valueAt(column, bytes, 0);
        corner.v = valueAt(column, bytes, 1);
        break;
    default: break;
    }
}

void addTriangles(MeshPart& part, std::uint8_t command, const std::vector<std::uint32_t>& corners) {
    const std::size_t step = command == TRIANGLES ? 3 : 1;
    for (std::size_t i = 0; i + 2 < corners.size(); i += step) {
        if (command == FAN) {
            part.triangles.push_back({corners[0], corners[i + 1], corners[i + 2]});
        } else if (command == STRIP && i % 2 == 1) {
            part.triangles.push_back({corners[i + 1], corners[i], corners[i + 2]});
        } else {
            part.triangles.push_back({corners[i], corners[i + 1], corners[i + 2]});
        }
    }
}

Hold holdAt(Bytes stored, std::size_t at, const std::vector<std::uint32_t>& joints) {
    if (at > stored.size() || HOLD_SIZE > stored.size() - at) {
        fail("a skin points behind its end");
    }
    const Bytes bytes = stored.subspan(at, HOLD_SIZE);
    const std::size_t count = bytes[0];
    Hold hold;
    if (count == 0 || count > hold.joints.size()) {
        fail("a skin is held by too many joints");
    }
    float left = 1;
    for (std::size_t i = 0; i < count; i++) {
        if (bytes[1 + i] >= joints.size()) {
            fail("a skin is held by an unknown joint");
        }
        hold.joints[i] = joints[bytes[1 + i]];
        hold.parts[i] = i + 1 < count ? static_cast<float>(bigU16(bytes.subspan(4 + 2 * i, 2))) / 32768 : left;
        left -= hold.parts[i];
    }
    return hold;
}

void readForChip(MeshPart& part, const Chunk& chunk, const Chunk& table) {
    std::vector<Column> columns;
    std::optional<std::uint32_t> holds_start;
    Reader rows(table.data);
    rows.take(HEADER);
    while (rows.left() >= HEADER) {
        Column column;
        column.start = bigU32(rows.take(4));
        column.what = rows.u8();
        column.index = rows.u8();
        rows.u8();  // how many values: known from what it is
        column.type = rows.u8();
        column.shift = rows.u8();
        column.step = rows.u8();
        rows.take(2);
        if (column.what == COLUMN_HOLD && chunk.find(SKIN_JOINTS) != nullptr) {
            holds_start = column.start;  // in the order of the places
        } else if (column.index != NOT_THERE) {
            columns.push_back(column);
        }
    }
    const Chunk* const values = chunk.find(CHIP_VALUES);
    const Chunk* const commands = chunk.find(CHIP_COMMANDS);
    if (commands == nullptr) {
        fail("a mesh has no triangles");
    }
    const Bytes stored = values != nullptr && values->data.size() > HEADER ? values->data.subspan(HEADER) : Bytes();
    std::vector<std::uint32_t> joints;
    if (const Chunk* const found = chunk.find(SKIN_JOINTS)) {
        Reader numbers(found->data);
        for (std::uint32_t left = numbers.u32(); left > 0; left--) {
            joints.push_back(numbers.u32());
        }
    }
    Reader list(commands->data);
    list.take(HEADER);
    while (list.left() >= 3) {
        const std::uint8_t command = list.u8();
        if (command == 0) {
            break;
        }
        if (command != TRIANGLES && command != STRIP && command != FAN) {
            fail("a mesh has an unknown command");
        }
        std::vector<std::uint32_t> numbers(bigU16(list.take(2)));
        for (std::uint32_t& number : numbers) {
            number = static_cast<std::uint32_t>(part.corners.size());
            Corner& corner = part.corners.emplace_back();
            for (const Column& column : columns) {
                if (column.index == IN_COMMANDS) {
                    setCorner(corner, column, list.take(column.size()));
                    continue;
                }
                const std::size_t index = column.index == INDEX_U16 ? bigU16(list.take(2)) : list.u8();
                if (column.what == COLUMN_PLACE && holds_start) {
                    part.holds.push_back(holdAt(stored, *holds_start + index * HOLD_SIZE, joints));
                }
                if (column.what != COLUMN_PLACE && column.what != COLUMN_COLOR && column.what != COLUMN_ON_PICTURE) {
                    continue;
                }
                const std::size_t at = column.start + index * column.step;
                if (at > stored.size() || column.size() > stored.size() - at) {
                    fail("a mesh points behind its end");
                }
                setCorner(corner, column, stored.subspan(at, column.size()));
            }
        }
        addTriangles(part, command, numbers);
    }
}

void readPlain(MeshPart& part, const Chunk& chunk, std::uint32_t kind, std::size_t corner_count, std::size_t index_count) {
    const Chunk* const places = chunk.find(PLACES);
    if (places == nullptr) {
        return;
    }
    Reader place(places->data);
    place.u32();
    if (place.left() / 12 < corner_count) {
        fail("a mesh has too few corners");
    }
    part.corners.resize(corner_count);
    for (Corner& corner : part.corners) {
        corner.place = place.vec();
    }
    if (const Chunk* const found = chunk.find(ON_PICTURE)) {
        Reader values(found->data);
        values.take(8);
        for (Corner& corner : part.corners) {
            corner.u = values.f32();
            corner.v = values.f32();
        }
    }
    if (const Chunk* const found = chunk.find(COLORS)) {
        Reader values(found->data);
        values.u32();
        for (Corner& corner : part.corners) {
            const Bytes color = values.take(4);
            corner.color = {color[2], color[1], color[0], color[3]};
        }
    }
    std::vector<std::uint32_t> numbers;
    if (const Chunk* const found = chunk.find(INDICES)) {
        Reader values(found->data);
        values.u32();
        for (std::size_t i = 0; i < index_count; i++) {
            numbers.push_back(values.u32());
            if (numbers.back() >= corner_count) {
                fail("a mesh points behind its corners");
            }
        }
    } else {
        for (std::uint32_t i = 0; i < corner_count; i++) {
            numbers.push_back(i);
        }
    }
    addTriangles(part, kind == 1 ? STRIP : TRIANGLES, numbers);
}

}  // namespace

const Chunk* Chunk::find(std::uint32_t wanted) const {
    const auto found = std::ranges::find(parts, wanted, &Chunk::kind);
    return found != parts.end() ? &*found : nullptr;
}

Bytes Reader::take(std::size_t count) {
    if (count > left()) {
        fail("a chunk ends too early");
    }
    m_at += count;
    return m_bytes.subspan(m_at - count, count);
}

std::uint16_t Reader::u16() {
    const Bytes bytes = take(2);
    return static_cast<std::uint16_t>(bytes[0] | bytes[1] << 8);
}

std::uint32_t Reader::u32() {
    const std::uint32_t low = u16();
    return low | static_cast<std::uint32_t>(u16()) << 16;
}

float Reader::f32() { return std::bit_cast<float>(u32()); }

Vec3f Reader::vec() {
    const float x = f32(), y = f32();
    return {x, y, f32()};
}

std::string Reader::name() {
    const Bytes bytes = take(u8());
    return {bytes.begin(), std::ranges::find(bytes, 0)};
}

File::File(std::vector<std::uint8_t> packed) : m_bytes(unpack(std::move(packed))) {
    Reader header(m_bytes);
    header.u32();
    const std::size_t start = header.u32();
    if (start < HEADER || start > m_bytes.size()) {
        fail("it isn't a Pure3D file");
    }
    m_chunks = readChunks(Bytes(m_bytes).subspan(start), 0);
}

std::vector<MeshPart> readMesh(const Chunk& mesh) {
    std::vector<MeshPart> parts;
    for (const Chunk& chunk : mesh.parts) {
        if (chunk.kind != MESH_PART) {
            continue;
        }
        Reader reader(chunk.data);
        reader.u32();
        MeshPart part;
        part.shader = reader.name();
        const std::uint32_t kind = reader.u32();
        reader.u32();
        const std::uint32_t corner_count = reader.u32(), index_count = reader.u32();
        if (const Chunk* const table = chunk.find(CHIP_COLUMNS)) {
            readForChip(part, chunk, *table);
        } else {
            readPlain(part, chunk, kind, corner_count, index_count);
        }
        parts.push_back(std::move(part));
    }
    return parts;
}

Vec3f Matrix::direction(const Vec3f& d) const {
    const auto& [a, b, c, move] = rows;
    return {d.x * a[0] + d.y * b[0] + d.z * c[0], d.x * a[1] + d.y * b[1] + d.z * c[1], d.x * a[2] + d.y * b[2] + d.z * c[2]};
}

Vec3f Matrix::place(const Vec3f& p) const { return RR_vec3Add(direction(p), {rows[3][0], rows[3][1], rows[3][2]}); }

Matrix Matrix::then(const Matrix& outer) const {
    Matrix both;
    for (std::size_t row = 0; row < 4; row++) {
        for (std::size_t column = 0; column < 4; column++) {
            both.rows[row][column] = 0;
            for (std::size_t i = 0; i < 4; i++) {
                both.rows[row][column] += rows[row][i] * outer.rows[i][column];
            }
        }
    }
    return both;
}

bool Matrix::isMirrored() const {
    const auto row = [&](std::size_t i) { return Vec3f{rows[i][0], rows[i][1], rows[i][2]}; };
    return RR_vec3Dot(RR_vec3Cross(row(0), row(1)), row(2)) < 0;
}

Matrix readMatrix(Reader& reader) {
    Matrix matrix;
    for (auto& row : matrix.rows) {
        for (float& value : row) {
            value = reader.f32();
        }
    }
    return matrix;
}

}  // namespace p3d
