"""Draws res/app.ico: a blue rounded tile with a white speaker and sound waves.

Each size is drawn separately (at 8x, then downsampled), and the small tray sizes use a bolder glyph with a
single wave, which reads much better at 16 px than two thin arcs.

Run with the bundled Python (needs Pillow), from the project root:
    python tools/make-icon.py
"""
import io
import struct

from PIL import Image, ImageDraw

SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
OUT = "res/app.ico"
SUPERSAMPLE = 8


def lerp(a, b, t):
    return tuple(int(x + (y - x) * t) for x, y in zip(a, b))


def draw(size):
    """The tile at `size` pixels, composited from transparent background."""
    s = size * SUPERSAMPLE
    tile = Image.new("RGBA", (s, s), (0, 0, 0, 0))

    gradient = Image.new("RGBA", (s, s))
    pen = ImageDraw.Draw(gradient)
    top, bottom = (66, 148, 255), (26, 86, 210)
    for y in range(s):
        pen.line([(0, y), (s, y)], fill=lerp(top, bottom, y / (s - 1)) + (255,))
    mask = Image.new("L", (s, s), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, s - 1, s - 1], radius=int(s * 0.22), fill=255)
    tile.paste(gradient, (0, 0), mask)

    glyph = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    pen = ImageDraw.Draw(glyph)
    white = (255, 255, 255, 255)
    small = size <= 24

    body_left, body_right = (0.20, 0.40) if small else (0.24, 0.38)
    cone_x, cone_tip = 0.40 if small else 0.545, 0.545 if small else 0.545
    pen.rounded_rectangle(
        [s * body_left, s * 0.385, s * body_right, s * 0.615], radius=s * 0.03, fill=white
    )
    pen.polygon(
        [
            (s * (body_right - 0.015), s * 0.39),
            (s * cone_tip, s * (0.245 if not small else 0.255)),
            (s * cone_tip, s * (0.755 if not small else 0.745)),
            (s * (body_right - 0.015), s * 0.61),
        ],
        fill=white,
    )

    if small:
        # One thick wave: at 16 px two arcs turn into mush.
        radius, width = 0.235, 0.075
        box = [s * (cone_tip - radius), s * (0.5 - radius), s * (cone_tip + radius), s * (0.5 + radius)]
        pen.arc(box, start=-50, end=50, fill=white, width=int(s * width))
    else:
        for radius, width in ((0.115, 0.038), (0.205, 0.038)):
            box = [s * (cone_tip - radius), s * (0.5 - radius), s * (cone_tip + radius), s * (0.5 + radius)]
            pen.arc(box, start=-52, end=52, fill=white, width=int(s * width))

    tile = Image.alpha_composite(tile, glyph)
    return tile.resize((size, size), Image.LANCZOS)


def write_ico(path, images):
    """A 32-bit ICO whose frames are PNG streams (Windows Vista and later read them)."""
    frames = []
    for image in images:
        buffer = io.BytesIO()
        image.save(buffer, format="PNG")
        frames.append(buffer.getvalue())

    header = struct.pack("<HHH", 0, 1, len(frames))
    entries = b""
    offset = 6 + 16 * len(frames)
    for image, data in zip(images, frames):
        width = 0 if image.width >= 256 else image.width
        height = 0 if image.height >= 256 else image.height
        entries += struct.pack("<BBBBHHII", width, height, 0, 0, 1, 32, len(data), offset)
        offset += len(data)

    with open(path, "wb") as handle:
        handle.write(header)
        handle.write(entries)
        for data in frames:
            handle.write(data)


def main():
    images = [draw(size) for size in SIZES]
    write_ico(OUT, images)
    print(f"wrote {OUT} ({', '.join(str(s) for s in SIZES)})")


if __name__ == "__main__":
    main()
