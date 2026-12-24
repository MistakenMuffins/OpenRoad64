"""Makes icon.ico from icon.png. Run it after changing the picture, then build.

A picture that isn't square is cropped to its middle. Needs Pillow.
"""
from pathlib import Path

from PIL import Image

SIZES = [256, 128, 64, 48, 40, 32, 24, 20, 16]

folder = Path(__file__).parent
picture = Image.open(folder / "icon.png").convert("RGBA")
side = min(picture.size)
left = (picture.width - side) // 2
top = (picture.height - side) // 2
square = picture.crop((left, top, left + side, top + side))
square.resize((SIZES[0], SIZES[0]), Image.Resampling.LANCZOS).save(
    folder / "icon.ico",
    sizes=[(size, size) for size in SIZES],
    append_images=[square.resize((size, size), Image.Resampling.LANCZOS) for size in SIZES[1:]],
)
