"""Draw the project's icon: original pixel art, no game assets.

    python tools/make_icon.py

A haunted-house silhouette with lit windows under a crescent moon, drawn on
a 32x32 grid (and a simplified 16x16 one), then written as
launcher/sweet-home.ico (16, 24, 32, 48, 64, 128, 256; larger sizes are
nearest-neighbour enlargements) and launcher/icon-preview.png. It also writes
launcher/hero.jpg, the launcher's picture, from the owner's art in
art/shrp-cover.jpg, and art/social-preview.jpg from art/github-hero.jpg. Needs Pillow.
Recorded in docs/art.md.
"""
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
SKY = [(0x4a, 0x1d, 0x6e), (0x3a, 0x15, 0x58), (0x2a, 0x0e, 0x42), (0x1b, 0x08, 0x2c)]
EDGE = (0x0b, 0x05, 0x12)
HOUSE = (0x06, 0x03, 0x09)
MOON = (0xf3, 0xe7, 0xc4)
GLOW = (0xff, 0xc8, 0x4f)
EMBER = (0xff, 0x84, 0x2c)


def tile(size):
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    r = 3 if size == 16 else 6
    d.rounded_rectangle([0, 0, size - 1, size - 1], radius=r, fill=EDGE)
    inner = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    di = ImageDraw.Draw(inner)
    band = size // len(SKY)
    for i, c in enumerate(SKY):   # banded sky, like a palette-limited gradient
        di.rectangle([0, i * band, size - 1, (i + 1) * band - 1 if i < len(SKY) - 1 else size - 1], fill=c)
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).rounded_rectangle([1, 1, size - 2, size - 2], radius=r - 1, fill=255)
    img.paste(inner, (0, 0), mask)
    return img, d


def draw32():
    img, d = tile(32)
    # Crescent moon.
    d.ellipse([20, 4, 27, 11], fill=MOON)
    d.ellipse([18, 3, 25, 10], fill=SKY[0])
    # The house: a main block, a central tower and two gables.
    d.polygon([(15, 4), (19, 10), (12, 10)], fill=HOUSE)          # tower roof
    d.rectangle([13, 10, 18, 17], fill=HOUSE)                     # tower
    d.polygon([(9, 11), (14, 17), (4, 17)], fill=HOUSE)           # left gable
    d.polygon([(22, 11), (27, 17), (17, 17)], fill=HOUSE)         # right gable
    d.rectangle([5, 17, 26, 28], fill=HOUSE)                      # main block
    d.rectangle([2, 28, 29, 29], fill=HOUSE)                      # ground
    # Lit windows and a door.
    d.rectangle([15, 12, 16, 14], fill=GLOW)
    for x in (8, 22):
        d.rectangle([x, 20, x + 1, 21], fill=GLOW)
    d.rectangle([12, 20, 13, 21], fill=EMBER)
    d.rectangle([14, 23, 17, 28], fill=EDGE)                      # door
    d.point([(16, 25)], fill=EMBER)
    return img


def draw16():
    img, d = tile(16)
    d.point([(11, 2), (12, 2), (12, 3), (12, 4), (11, 5)], fill=MOON)   # crescent
    d.polygon([(7, 3), (9, 6), (6, 6)], fill=HOUSE)
    d.rectangle([6, 6, 9, 9], fill=HOUSE)
    d.polygon([(4, 6), (7, 9), (2, 9)], fill=HOUSE)
    d.polygon([(11, 6), (14, 9), (8, 9)], fill=HOUSE)
    d.rectangle([3, 9, 12, 13], fill=HOUSE)
    d.rectangle([1, 13, 14, 13], fill=HOUSE)
    d.point([(7, 7), (4, 10), (11, 10)], fill=GLOW)
    d.rectangle([7, 11, 8, 13], fill=EDGE)
    return img


def hero():
    """The launcher's picture: the owner's cover art (art/shrp-cover.jpg),
    downscaled to 800 px wide (enough for the 400-unit panel at 200 % DPI)."""
    img = Image.open(ROOT / "art/shrp-cover.jpg").convert("RGB")
    img = img.resize((800, round(img.height * 800 / img.width)), Image.LANCZOS)
    img.save(ROOT / "launcher/hero.jpg", quality=88, optimize=True)
    # GitHub's social preview (1280 x 640, uploaded by hand in the repository
    # settings), cut from the owner's wide banner, art/github-hero.jpg.
    wide = Image.open(ROOT / "art/github-hero.jpg").convert("RGB")
    h = wide.width // 2
    top = (wide.height - h) // 2
    wide.crop((0, top, wide.width, top + h)).resize((1280, 640), Image.LANCZOS).save(
        ROOT / "art/social-preview.jpg", quality=88, optimize=True)


def main():
    a16, a32 = draw16(), draw32()
    sizes = {16: a16, 24: a32.resize((24, 24), Image.NEAREST),
             32: a32, 48: a16.resize((48, 48), Image.NEAREST), 64: a32.resize((64, 64), Image.NEAREST),
             128: a32.resize((128, 128), Image.NEAREST), 256: a32.resize((256, 256), Image.NEAREST)}
    out = ROOT / "launcher/sweet-home.ico"
    # Hand the writer every size, so none is resampled from the largest.
    frames = [sizes[s] for s in sorted(sizes)]
    frames[-1].save(out, format="ICO", sizes=[(s, s) for s in sorted(sizes)], append_images=frames[:-1])
    preview = Image.new("RGBA", (16 + 32 + 256 + 40, 256), (18, 16, 22, 255))
    preview.paste(a16, (8, 8), a16)
    preview.paste(a32, (32, 8), a32)
    preview.paste(sizes[256], (72, 0), sizes[256])
    preview.save(ROOT / "launcher/icon-preview.png")
    hero()
    print("Wrote", out, "and launcher/hero.jpg")


main()
