"""Draws the Pedalo icon: a P whose bowl is an amp knob, next to a pedal's LED.

    python assets/make_icon.py        writes icon.png, icon-small.png and icon.ico next to this file

Small sizes are drawn separately, with less detail and heavier lines, not scaled down.
"""
from math import cos, radians, sin
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = Path(__file__).parent
AMBER, DARK, LIGHT, GREEN = (242, 163, 60), (21, 23, 26), (233, 236, 239), (95, 208, 138)


def draw(size: int) -> Image.Image:
    detail = size >= 64
    s = 8 if size <= 256 else 4
    n = size * s
    u = lambda v: v * n / 100  # design units: 0..100

    # Case: dark, slightly lighter at the top
    gradient = Image.new("RGB", (1, n))
    for y in range(n):
        k = y / n
        gradient.putpixel((0, y), tuple(round(a + (b - a) * k) for a, b in zip((50, 57, 66), DARK)))
    mask = Image.new("L", (n, n), 0)
    margin = 4 if detail else 0
    ImageDraw.Draw(mask).rounded_rectangle([u(margin), u(margin), n - 1 - u(margin), n - 1 - u(margin)], u(21), fill=255)
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    img.paste(gradient.resize((n, n)), (0, 0), mask)
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([u(margin), u(margin), n - 1 - u(margin), n - 1 - u(margin)], u(21), outline=(78, 87, 97), width=round(u(1.2 if detail else 3)))
    disc = lambda cx, cy, r, c: d.ellipse([u(cx - r), u(cy - r), u(cx + r), u(cy + r)], fill=c)

    cx, cy, r, w = (48, 41, 24.5, 9.5) if detail else (47, 41, 29, 14)
    # The P: ring and stem
    left = cx - r
    bottom = 78.5 if detail else 90
    d.rectangle([u(left), u(cy), u(left + w), u(bottom)], fill=AMBER)
    if detail:
        disc(left + w / 2, bottom, w / 2, AMBER)
    disc(cx, cy, r, AMBER)
    disc(cx, cy, r - w, (32, 36, 41))

    # The knob's pointer
    a = radians(-45)
    if detail:
        x0, y0, x1, y1 = (cx + 2 * cos(a), cy + 2 * sin(a), cx + 11 * cos(a), cy + 11 * sin(a))
        t = 4.6
        d.line([u(x0), u(y0), u(x1), u(y1)], fill=LIGHT, width=round(u(t)))
        disc(x0, y0, t / 2, LIGHT)
        disc(x1, y1, t / 2, LIGHT)

    # The LED
    lx, ly, lr = (70, 76, 6.5) if detail else (75, 80, 11)
    if detail:
        glow = Image.new("L", (n, n), 0)
        ImageDraw.Draw(glow).ellipse([u(lx - 10), u(ly - 10), u(lx + 10), u(ly + 10)], fill=120)
        glow = ImageChops.multiply(glow.filter(ImageFilter.GaussianBlur(u(4))), mask)
        img.paste(Image.new("RGBA", (n, n), GREEN + (255,)), (0, 0), glow)
        d = ImageDraw.Draw(img)
    disc(lx, ly, lr, GREEN)
    return img.resize((size, size), Image.LANCZOS)


if __name__ == "__main__":
    draw(1024).save(HERE / "icon.png")
    draw(48).save(HERE / "icon-small.png")
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    images = [draw(x) for x in sizes]
    images[-1].save(HERE / "icon.ico", sizes=[(x, x) for x in sizes], append_images=images[:-1])
