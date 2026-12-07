"""Draws docs/images/icon.png: a puzzle piece (a plug-in) on a night-sea blue tile. Original art, no game assets."""
import os

from PIL import Image, ImageDraw

S = 2048  # drawn large, then downscaled to smooth the edges
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def circle(draw, x, y, r, fill):
    draw.ellipse((x - r, y - r, x + r, y + r), fill=fill)


def piece_mask():
    mask = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(mask)
    d.rounded_rectangle((470, 610, 1430, 1570), radius=110, fill=255)
    d.rectangle((830, 500, 1070, 640), fill=255)   # neck, top
    circle(d, 950, 450, 190, 255)                  # knob, top
    d.rectangle((1410, 970, 1540, 1210), fill=255)  # neck, right
    circle(d, 1590, 1090, 190, 255)                # knob, right
    circle(d, 470, 1090, 190, 0)                   # socket, left
    circle(d, 950, 1570, 190, 0)                   # socket, bottom
    return mask


def gradient(top, bottom):
    column = Image.new("RGB", (1, S))
    for y in range(S):
        t = y / (S - 1)
        column.putpixel((0, y), tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    return column.resize((S, S))


def main():
    tile = Image.new("L", (S, S), 0)
    ImageDraw.Draw(tile).rounded_rectangle((40, 40, S - 40, S - 40), radius=420, fill=255)
    icon = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    icon.paste(gradient((22, 52, 92), (8, 20, 40)), (0, 0), tile)

    piece = piece_mask()
    shadow = Image.new("L", (S, S), 0)
    shadow.paste(piece, (34, 44))
    icon.paste((4, 10, 22), (0, 0), shadow)
    icon.paste(gradient((255, 214, 102), (224, 143, 38)), (0, 0), piece)

    out = os.path.join(ROOT, "docs", "images")
    os.makedirs(out, exist_ok=True)
    icon.resize((512, 512), Image.LANCZOS).save(os.path.join(out, "icon.png"))


if __name__ == "__main__":
    main()
