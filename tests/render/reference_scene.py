# Turns scene files of the original's frames (scene.json, see ORIGINAL_LOOK.md beside them) into the
# plain text that render_pictures reads: reference_scene.py ROM FRAMES_FOLDER OUT_FOLDER
#
#   view VIEW eye at up fov near far columns left top right bottom
#   cell VIEW number
#   thing VIEW KIND model level skin near_fog faces_eye red green blue x y z qx qy qz qw poses (x y z qx qy qz qw)...
import json
import math
import pathlib
import struct
import sys

rom = pathlib.Path(sys.argv[1]).read_bytes()
BIKE_FILES = [0xB7900, 0xBCDC0, 0xC21C0, 0xC72C0, 0xCCA40, 0xD1B40, 0xD6FC0, 0xDC640, 0xE18C0, 0xE8240, 0xEF140, 0xF5680, 0xFD2C0, 0x104F00,
              0x10CFC0, 0x1156C0, 0x11AF80, 0x122580, 0x12A540, 0x12F980, 0x134E00, 0x13A2C0, 0x13F940, 0x1448C0, 0x149880, 0x14E8C0,
              0x153740, 0x1586C0, 0x15D280, 0x162A00]


def entry(place):
    start, size = struct.unpack('>ii', rom[place:place + 8])
    return place + start, place + start + size


# Where each model lies, and its number in asset_names.inc.
SPANS = [(first, last, 1000 + i) for i, (first, last) in enumerate(zip(BIKE_FILES, BIKE_FILES[1:]))]
SKINS = 0xF6C440
skin_textures = struct.unpack('>H', rom[SKINS + 0xC:SKINS + 0xE])[0]
SPANS += [(*entry(SKINS + 0x10 + (skin_textures + i) * 12), 1100 + i) for i in range(18)]
for table, first, count in ((0x101D440, 0, 373), (0x12FA240, 1200, 13), (0x18B280, 1300, 5)):
    SPANS += [(*entry(table + 0x40 + i * 12), first + i) for i in range(count)]


SKIN_PICTURES = [entry(SKINS + 0x10 + i * 12) for i in range(skin_textures)]  # four for each skin


def skin_of(thing):
    """From the pictures really used: the scene's own `skin` is the number of a racer."""
    if thing.get('type') not in ('rider', 'pedestrian'):
        return 0
    used = thing['texture_roms'][0]
    return next(i for i, (start, end) in enumerate(SKIN_PICTURES) if start <= used < end) // 4


def model_of(address):
    """The model, and which level of it."""
    number = next(n for start, end, n in SPANS if start <= address < end)
    if 1112 <= number < 1118:  # pedestrians: the second file is a copy that isn't used
        return (1112, 0 if number == 1112 else 1) if number < 1115 else (1115, 0 if number == 1115 else 1)
    if 1100 <= number < 1112:
        return number - (number - 1100) % 3, (number - 1100) % 3
    return number, 0


def pose(matrix, scale):
    """Place and turn from a matrix for row vectors."""
    m = [[matrix[row * 4 + column] for row in range(3)] for column in range(3)]
    trace = m[0][0] + m[1][1] + m[2][2]
    if trace > 0:
        s = math.sqrt(trace + 1) * 2
        q = ((m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, s / 4)
    else:
        i = max(range(3), key=lambda n: m[n][n])
        j, k = (i + 1) % 3, (i + 2) % 3
        s = math.sqrt(1 + m[i][i] - m[j][j] - m[k][k]) * 2
        q = [0, 0, 0, (m[k][j] - m[j][k]) / s]
        q[i], q[j], q[k] = s / 4, (m[j][i] + m[i][j]) / s, (m[k][i] + m[i][k]) / s
    return [matrix[12] / scale, matrix[13] / scale, matrix[14] / scale, *q]


def convert(scene):
    width, height = scene['screen']
    lines = []
    for v in scene['views']:
        left, top, right, bottom = v['scissor']
        lines.append(['view', v['view'], *v['eye'], *v['at'], *v['up'], v['fov_y_degrees'], v['near'], v['far'],
                      320, left / width, top / height, right / width, bottom / height])
    lines += [['cell', c['view'], c['index']] for c in scene['cells']]
    for kind in ('scenery', 'shadows', 'skid_marks', 'instances', 'weapons', 'objects'):
        for o in scene[kind]:
            model, level = model_of(o['entity_rom'])
            if o.get('type') == 'bike':
                level = o['level_of_detail']
            scale = scene['views'][o['view']]['bases'][o['basis']]['scale']
            # The first bone is the whole model, which stays where it is.
            poses = [0, 0, 0, 0, 0, 0, 1] + [n for group in o['groups'] for n in pose(group, scale)]
            # Turned by the renderer: only its matrix here says how the original did it.
            faces_eye = o.get('group') == 'trees'
            lines.append(['thing', o['view'], kind, model, level, skin_of(o), int(o['basis'] == 'near'), int(faces_eye), *o['env_color'],
                          *o['position'], *o['rotation'], len(o['groups']) + 1, *poses])
    return ''.join(' '.join(map(str, line)) + '\n' for line in lines)


out = pathlib.Path(sys.argv[3])
out.mkdir(parents=True, exist_ok=True)
for path in sorted(pathlib.Path(sys.argv[2]).glob('*/scene.json')):
    (out / f'{path.parent.name}.txt').write_text(convert(json.loads(path.read_text())))
