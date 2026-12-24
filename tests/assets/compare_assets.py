"""Decodes the ROM a second time, independently of src/assets, and compares every value.

    asset_sheets ROM FOLDER
    python compare_assets.py ROM FOLDER/values.txt

Needs no packages. The ROM must be in the cartridge's byte order (.z64).
"""
import itertools
import math
import re
import struct
import sys
import zlib
from pathlib import Path

ROM = b""
WORLD_WORDS = {"ground", "triangle", "wall", "thing", "kind", "node", "ends", "pickup", "track"}
BIKES = [0xB7900, 0xBCDC0, 0xC21C0, 0xC72C0, 0xCCA40, 0xD1B40, 0xD6FC0, 0xDC640, 0xE18C0, 0xE8240, 0xEF140, 0xF5680,
         0xFD2C0, 0x104F00, 0x10CFC0, 0x1156C0, 0x11AF80, 0x122580, 0x12A540, 0x12F980, 0x134E00, 0x13A2C0, 0x13F940,
         0x1448C0, 0x149880, 0x14E8C0, 0x153740, 0x1586C0, 0x15D280]


def get(form, at):
    values = struct.unpack_from(">" + form, ROM, at)
    return values if len(values) > 1 else values[0]


def follow(at):
    """Most lists hold offsets from the entry itself."""
    return at + get("i", at)


# --- Pictures ---

def palette(at, bits):
    out = []
    for value in get("%dH" % (1 << bits), at):
        five = [value >> 11, value >> 6 & 31, value >> 1 & 31]
        out.append(bytes([c * 8 + c // 4 for c in five] + [255 * (value & 1)]))
    return out


def unpack(at, count, bits):
    if bits == 8:
        return ROM[at:at + count]
    return bytes(half for byte in ROM[at:at + (count + 1) // 2] for half in (byte >> 4, byte & 15))[:count]


def paint(values, colors, solid):
    pixels = b"".join(colors[v] for v in values)
    if solid:
        pixels = bytearray(pixels)
        pixels[3::4] = b"\xff" * (len(pixels) // 4)
    return bytes(pixels)


def grey(bits):
    return [bytes([v * 255 // ((1 << bits) - 1)] * 4) for v in range(1 << bits)]


def texture(at, upside_down=True):
    """(width, height, frames, mode, pixels), and the original's name."""
    kind, name = get("I", at), ROM[at + 12:at + 32].split(b"\0")[0].decode("latin1")
    frames, _, flags, palette_at = get("4H", at + 0x20)
    width, height = get("2I", at + 0x2C)
    bits, frame_size = get("h", at + 0x36), get("i", at + 0x3C)
    frames = frames if kind == 0x17 else 1
    mode = 1 if flags & 0x4000 else 2 if flags & 0x8000 else 0
    row = -(-width * bits // 64) * 64 // bits
    out = b""
    for frame in range(frames):
        start = at + 0x40 + frame * frame_size
        values = unpack(start, row * height, bits)
        rows = [values[y * row:y * row + width] for y in range(height)]
        rows = rows[::-1] if upside_down else rows
        out += paint(b"".join(rows), grey(bits) if flags & 0x8000 else palette(start + palette_at, bits), mode == 0)
    return (width, height, frames, mode, out), name


def sprite(number):
    bank, data = 0x1E08690, 0x1E0A7B0
    at = bank + get("I", bank) + number * 24
    pixels, tiles, height, width, row, bits, flags, colors = get("2I6H", at)
    if bits not in (4, 8):
        return None
    canvas = [[0] * width for _ in range(height)]
    size = (64, 32 if bits == 8 else 64) if flags & 2 else (row, height)
    index = 0
    for top in range(0, height, size[1]):
        for left in range(0, row, size[0]):
            w, h = min(size[0], row - left), min(size[1], height - top)
            start = data + pixels + (get("I", bank + tiles + index * 4) if flags & 2 else 0)
            index += 1
            values = unpack(start, w * h, bits)
            for i, value in enumerate(values):
                if left + i % w < width:
                    canvas[top + h - 1 - i // w][left + i % w] = value
    mode = 2 if flags & 1 else 1 if flags & 4 else 0
    table = grey(bits) if flags & 1 else palette(data + get("I", bank + get("I", bank + 8) + colors * 4), bits)
    return width, height, 1, mode, paint(bytes(v for line in canvas for v in line), table, mode == 0)


# --- Models: matrices instead of the loader's quaternions ---

def multiply(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def matrix(rotation, position):
    x, y, z, w = rotation
    return [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), position[0]],
            [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x), position[1]],
            [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y), position[2]], [0, 0, 0, 1]]


def polysets(at, place):
    kind = get("I", at)
    if kind == 0x10:
        yield at, place
        return
    if kind == 0x13:
        count, children = get("H", at + 0xC), at + 0x40
        place = multiply(place, matrix(get("4f", at + 0x18), get("3f", at + 0x28)))
    elif kind == 0x12:
        count, children = get("H", at + 0x10), at + 0x58 + get("H", at + 0x18) * 24 + get("H", at + 0x20) * 16
        place = multiply(place, matrix(get("4f", at + 0x28), get("3f", at + 0x38)))
    else:
        count, children = get("H", at + 0xC), at + 0x38
    for i in range(count):
        yield from polysets(follow(children + i * 12), place)


def corners(tree, body_size=None):
    """(texture's place in the ROM or None, x, y, z, u, v) of every triangle's corners."""
    scale = {1: 100, 2: 10}[get("H", tree + 0x12)]
    identity = [[float(i == j) for j in range(4)] for i in range(4)]
    for at, place in polysets(tree, identity):
        picture, (width, height) = None, body_size or (0, 0)
        if not body_size:
            picture = at - get("H", at + 0xE) * 8
            width, height = get("2I", picture + 0x2C)
        mesh = at + 0x28
        for _ in range(get("H", at + 0xC)):
            triangles, _, size, vertex_bytes = get("4H", mesh)
            for t in range(triangles):
                packed = get("H", mesh + 8 + vertex_bytes + t * 2)
                for index in (packed >> 10 & 31, packed & 31, packed >> 5 & 31):
                    x, y, z, _, s, r = get("3hH2h", mesh + 8 + index * 16)
                    point = [sum(place[i][j] * (x, y, z, 1)[j] for j in range(4)) / scale for i in range(3)]
                    yield (picture, *point, (s / 64 + 0.5) / width, 1 - (r / 64 + 0.5) / height)
            mesh += size


def bundle(at):
    for i in range(get("i", at + 0xC)):
        start = follow(at + 0x40 + i * 12)
        yield i, start + get("H", start + 0xE) * 8


def all_trees():
    """(number of the model, level, tree, size of the skin's picture for bodies)"""
    for i, tree in bundle(0x101D440):
        yield i, 0, tree, (64, 32) if 364 <= i <= 369 else None
    for i, bike in enumerate(BIKES):
        for level in range(3):
            start = follow(bike + 0x40 + level * 12)
            yield 1000 + i, level, start + get("H", start + 0xE), None
    for body, levels in ((0, (0, 1, 2)), (3, (3, 4, 5)), (6, (6, 7, 8)), (9, (9, 10, 11)), (12, (12, 14)), (15, (15, 17))):
        for level, file in enumerate(levels):
            yield 1100 + body, level, follow(0xF6C440 + 16 + 12 * (272 + file)), (64, 32) if level == 0 else (32, 16)
    for first, at in ((1200, 0x12FA240), (1300, 0x18B280), (1400, 0x101C300)):
        for i, tree in bundle(at):
            yield first + i, 0, tree, None


# --- The world: the same lines as in values.txt, but with numbers ---

def world_lines(names):
    """Everything as (first word, numbers and names ...), in the loader's order."""
    file, scenery = 0x18D380, 0x1265C40
    size, count, width = get("H", file + 0x10), get("H", file + 0x14), ROM[file + 0x17]
    kinds, models = [], (0, 13, 68, 143, 250, 291)
    at = 0x1303208
    for _ in range(get("i", at - 4)):
        shapes, parts, _, model, group = ROM[at:at + 5]
        kinds.append((names["MODEL", models[group] + model] if ("MODEL", models[group] + model) in names else
                      "base:model_%d" % (models[group] + model), group, get("3hH", at + 14)))
        at += 8 + shapes * 16 + parts * 14
    for number in range(width * width):
        entry = file + 0x18 + 12 * (count + number)
        if get("i", entry) == 0:
            continue
        cell = follow(entry)
        parts, walls, squares, wall_table = get("2H2i", cell + 0xC)
        origin = [(n * 2 + 1 - width) * size / 2 for n in divmod(number, width)]
        for i in range(parts):
            part = follow(cell + 0xF0 + 12 * i)
            drawn, surface, slot = get("3H", part + 0xE)
            name, shape = "-", (1, 1)
            if slot != 0xFFFF:
                name, shape = names["TEXTURE", slot], get("2I", follow(file + 0x18 + 12 * slot) + 0x2C)
            mesh = part + 0x18
            for _ in range(drawn):
                triangles, _, mesh_size, vertex_bytes = get("4H", mesh)
                for t in range(triangles):
                    packed = get("H", mesh + 8 + vertex_bytes + 2 * t)
                    for corner in (packed >> 10 & 31, packed & 31, packed >> 5 & 31):
                        x, y, z, _, s, r, *color = get("3hH2h4B", mesh + 8 + 16 * corner)
                        yield ("ground", number, name, surface, (origin[0] + x) / 4, (origin[1] + y) / 4, z / 8,
                               (s / 64 + 0.5) / shape[0], 1 - (r / 64 + 0.5) / shape[1], *color)
                mesh += mesh_size
        lists = {}
        for i in range(get("I", cell + squares + 12)):
            item = cell + squares + get("H", cell + squares + 16 + 2 * i)
            lists[get("H", item)] = item
        things = scenery + 16 + 4 * number
        things = follow(things) if get("i", things) else 0
        for square in range(64):
            key = int("".join(a + b for a, b in zip(format(square & 7, "03b"), format(square >> 3, "03b"))), 2)
            item = lists[max(k for k in lists if k <= key)]
            group = item + 4
            for _ in range(ROM[item + 3]):
                vertices, surface, triangles = get("H2B", group)
                for t in range(triangles):
                    packed = get("H", group + 4 + 2 * t)
                    line = ["triangle", number, square, surface]
                    for corner in (packed >> 10 & 31, packed >> 5 & 31, packed & 31):
                        x, y, z, _, _, _, *color, _ = get("3hH2h4B", cell + vertices + 16 * corner)
                        line += [x, y, z, *color]
                    yield tuple(line)
                group += 4 + (triangles + 1) // 2 * 4
            table = cell + wall_table + 2 * square
            if walls and wall_table and get("H", table):
                table += get("H", table)
                for kind in range(3):
                    for i in range(get("h", table + 2 * kind)):
                        place = table + get("h", table + 6 + 2 * kind) + 2 * i
                        wall = place - get("H", place)
                        n = get("9h", wall + 4)
                        point = lambda x, y, z: ((origin[0] + x) / 4, (origin[1] + y) / 4, z / 8)
                        if kind == 0:
                            values = *point(n[0], n[1], n[4]), *point(n[2], n[3], n[5]), 0, 0, 0, n[6] / 8, 0
                        elif kind == 1:
                            values = *point(n[0], n[1], n[4]), *point(n[2], n[3], n[4]), 0, 0, 0, n[5] / 8, get("f", wall)
                        else:
                            values = *point(*n[:3]), *point(*n[3:6]), *point(*n[6:]), 0, 0
                        yield ("wall", number, square, kind, *values)
            if things and get("H", things + 8 + 2 * square):
                table = things + 8 + 2 * square
                table += get("H", table)
                for i in range(get("H", table)):
                    place = table + 8 + 2 * i
                    item = place - get("H", place)
                    kind = kinds[get("H", item + 0x28)]
                    place = get("3f", item + 16)
                    inside = all(abs(p - o / 4) <= size / 8 for p, o in zip(place, origin))
                    yield ("thing", number, square, kind[0], int(inside), int(kind[1] == 1), *place, *get("4f", item), *get("2f", item + 0x1C))
    for model, _, (wide, deep, high, box) in kinds:
        yield "kind", model, int(box != 0), wide, deep, high
    at = 0xAA4C0
    for i in range(get("i", at + 1028)):
        node = at + 1032 + 16 * i
        if ROM[node] == 5:
            yield ("node", 5, *(road for road in get("4h", node + 2) if road >= 0))
        else:
            yield ("node", *get("BBH4B2f", node))
    yield ("ends", *get("%dh" % get("i", at), at + 4))
    for i in range(get("i", 0x1304DC0)):
        *place, kind = get("4f", 0x1304DC4 + 16 * i)
        yield ("pickup", int(kind), *place)
    for i in range(get("i", 0xB67C0)):
        at = 0xB67C4 + 0x4C * i
        yield ("track", names["TRACK", i], *get("6f", at + 0x34), *ROM[at + 0x1C:at + 0x34].split(b"\xff")[0])


def is_same(mine, theirs):
    if len(mine) != len(theirs):
        return False
    if mine[0] == "triangle":  # only whole numbers
        return list(map(str, mine)) == theirs
    for i, (a, b) in enumerate(zip(mine, theirs)):
        if isinstance(a, str):
            if a != b:
                return False
        elif mine[0] == "ground" and i in (7, 8):  # places in textures are rounded
            if abs(a - float(b)) > 1e-5 * max(1, abs(a)):
                return False
        elif a != struct.unpack("f", struct.pack("f", float(b)))[0]:  # everything else is exact
            return False
    return True


def main():
    global ROM
    ROM = Path(sys.argv[1]).read_bytes()
    names = {}
    for kind, number, name in re.findall(r"^(\w+)\((\d+), (\w+),", (Path(__file__).parents[2] / "src/assets/asset_names.inc").read_text(), re.M):
        names[kind, int(number)] = "base:" + name.lower()
    pictures, points = {}, {}
    file = open(sys.argv[2])  # the world comes last and is millions of lines, so they are read one by one
    world = []
    for line in file:
        words = line.split()
        if words[0] in WORLD_WORDS:
            world = itertools.chain([words], map(str.split, file))
            break
        if words[0] == "texture":
            pictures[words[1]] = tuple(map(int, words[2:]))
        else:
            points.setdefault((words[1], int(words[2])), []).append((words[3], *map(float, words[4:])))

    wrong = []

    def compare_picture(name, decoded):
        *shape, pixels = decoded
        if pictures.pop(name, None) != (*shape, zlib.adler32(pixels)):
            wrong.append(name)

    count = len(pictures)
    for i in range(926):
        compare_picture(names["TEXTURE", i], texture(follow(0x18D380 + 0x18 + 12 * i))[0])
    for i in range(272):
        compare_picture(names["TEXTURE", 1000 + i], texture(follow(0xF6C440 + 16 + 12 * i))[0])
    for i, at in enumerate((0x1017080, 0x1018100, 0x1019180, 0x101A200, 0x101B280)):
        compare_picture(names["TEXTURE", 1300 + i], texture(at + 0x40, upside_down=False)[0])
    for i in range(216):
        if (decoded := sprite(i)) is not None:
            compare_picture(names["SPRITE", i], decoded)

    compared = {word: 0 for word in sorted(WORLD_WORDS)}
    lines = iter(world)
    for mine in world_lines(names):
        theirs = next(lines, ())
        compared[mine[0]] += 1
        if not is_same(mine, theirs):
            if len(wrong) > 1000:
                break
            wrong.append("%s and %s" % (mine, theirs))
    if (left := sum(1 for _ in lines)):
        wrong.append("%d lines of the world too many" % left)

    used, total, furthest = {}, 0, 0.0
    for number, level, tree, body_size in all_trees():
        mine = list(corners(tree, body_size))
        theirs = points.pop((names.get(("MODEL", number)), level), [])
        if len(mine) != len(theirs):
            wrong.append("%d: %d and %d corners" % (number, len(mine), len(theirs)))
            continue
        total += len(mine)
        for (picture, *a), (name, *b) in zip(mine, theirs):
            distance = max(map(abs, (p - q for p, q in zip(a, b))), default=0)
            furthest = max(furthest, distance)
            if distance > 1e-4 or not math.isfinite(distance) or (picture is None) != (name == "-"):
                wrong.append("%d: %s and %s" % (number, a, b))
            if picture is not None:
                used.setdefault(picture, set()).add(name)
    for picture, found in used.items():
        *shape, pixels = texture(picture)[0]
        if len(found) != 1 or (theirs := pictures.get(next(iter(found)))) != (*shape, zlib.adler32(pixels)):
            wrong.append("texture at %#x: %s" % (picture, found))
    unused = set(pictures) - {name for found in used.values() for name in found}
    print("%d pictures and %d corners of triangles compared, largest difference %.6f" % (count, total, furthest))
    print("the world: " + ", ".join("%d %s" % (n, word) for word, n in compared.items()))
    print("%d wrong, %d pictures and %d models only in the loader's list" % (len(wrong), len(unused), len(points)))
    print("\n".join(map(str, wrong[:20])))
    return 1 if wrong or unused or points else 0


if __name__ == "__main__":
    sys.exit(main())
