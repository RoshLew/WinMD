"""Draws res/winmd.ico: a blue tile with an M and a down arrow. Needs Pillow.

    python res/make_icon.py
"""
from pathlib import Path

from PIL import Image, ImageDraw

SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
BLUE, WHITE = (24, 100, 171, 255), (255, 255, 255, 255)
SCALE = 8  # supersampling, for smooth edges

# Shapes on a 256 x 256 grid.
LETTER = [(30, 182), (30, 74), (60, 74), (90, 112), (120, 74), (150, 74),
          (150, 182), (120, 182), (120, 121), (90, 158), (60, 121), (60, 182)]
ARROW = [(178, 74), (208, 74), (208, 128), (232, 128), (193, 182), (154, 128), (178, 128)]


def draw(size):
    big = size * SCALE
    k = big / 256
    image = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    pen = ImageDraw.Draw(image)
    pen.rounded_rectangle([4 * k, 4 * k, 252 * k, 252 * k], radius=52 * k, fill=BLUE)
    for shape in (LETTER, ARROW):
        pen.polygon([(x * k, y * k) for x, y in shape], fill=WHITE)
    return image.resize((size, size), Image.LANCZOS)


images = [draw(size) for size in SIZES]
images[-1].save(Path(__file__).with_name("winmd.ico"),
                sizes=[(s, s) for s in SIZES], append_images=images[:-1])
