# Makes the release images from logo.jpeg (2048x2048, emblem on top, "NARC SENTRY" under it):
#   narc-sentry-banner.png   wide banner for READMEs and download pages
#   narc-sentry-arena.bmp    100x50 logo Arena shows next to the engine (copied next to every .exe)
#   narc-sentry-icon.png / narc-sentry.ico   square emblem, the .ico gets embedded in the .exe
# python make_logos.py   (needs Pillow and numpy)
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
FONT = "C:/Windows/Fonts/bahnschrift.ttf"
BG = (14, 17, 29)            # the logo's background
GOLD = (245, 190, 30)
VERSION = "7.5"

logo = Image.open(os.path.join(HERE, "logo.jpeg")).convert("RGB")

# rows of the logo, found by looking for anything that isnt background
EMBLEM = (430, 200, 1615, 1400)     # crown, piece and the glow around it
PIECE = (690, 330, 1360, 1290)      # just the piece, for the small sizes
WORDS = (440, 1400, 1610, 1800)     # NARC / SENTRY lettering


def font(size, weight="Bold"):
    f = ImageFont.truetype(FONT, size)
    try:
        f.set_variation_by_name(weight)
    except Exception:
        pass
    return f


def paste_soft(dst, src, pos, feather):
    # crops come off a dark background that isnt perfectly flat, fade the edges so no seam shows
    mask = Image.new("L", src.size, 0)
    ImageDraw.Draw(mask).rectangle((feather, feather, src.width - feather, src.height - feather), fill=255)
    mask = mask.filter(ImageFilter.GaussianBlur(feather / 2))
    dst.paste(src, pos, mask)


def fit_height(im, h):
    return im.resize((round(im.width * h / im.height), h), Image.LANCZOS)


def banner():
    W, H = 2560, 780
    out = Image.new("RGB", (W, H), BG)
    emblem = fit_height(logo.crop(EMBLEM), 740)
    paste_soft(out, emblem, (90, 20), 40)

    words = fit_height(logo.crop(WORDS), 430)
    x = 90 + emblem.width + (W - 90 - emblem.width - words.width) // 2
    paste_soft(out, words, (x, 90), 30)

    d = ImageDraw.Draw(out)
    f = font(66, "SemiBold")
    line = f"Version {VERSION}   \u2022   by Madushan Dissanayake   \u2022   Sri Lanka"
    tw = d.textlength(line, font=f)
    d.text((x + (words.width - tw) / 2, 590), line, font=f, fill=(225, 228, 235))
    out.save(os.path.join(HERE, "narc-sentry-banner.png"))


def arena_bmp():
    # Arena draws this at 100x50 in the engine window, too small for the lettering of the
    # logo, so the name is set again in a plain font next to the piece
    big = 8                                     # draw at 8x and shrink, smoother edges
    out = Image.new("RGB", (100 * big, 50 * big), BG)
    piece = fit_height(logo.crop(PIECE), 48 * big)
    paste_soft(out, piece, (2 * big, 1 * big), 3 * big)
    d = ImageDraw.Draw(out)
    x = 2 * big + piece.width + 3 * big
    d.text((x, 4 * big), "NARC", font=font(15 * big), fill=(255, 255, 255))
    d.text((x, 19 * big), "SENTRY", font=font(12 * big), fill=GOLD)
    d.text((x, 34 * big), VERSION, font=font(11 * big, "SemiBold"), fill=(200, 205, 215))
    out = out.resize((100, 50), Image.LANCZOS)
    out.save(os.path.join(HERE, "narc-sentry-arena.bmp"))


def icon():
    x0, y0, x1, y1 = EMBLEM
    side = max(x1 - x0, y1 - y0)
    cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
    sq = logo.crop((cx - side // 2, cy - side // 2, cx + side // 2, cy + side // 2))
    sq.resize((512, 512), Image.LANCZOS).save(os.path.join(HERE, "narc-sentry-icon.png"))
    # at 16-48 px the glow is just noise, use the piece alone there
    px0, py0, px1, py1 = PIECE
    side = max(px1 - px0, py1 - py0) + 40
    cx, cy = (px0 + px1) // 2, (py0 + py1) // 2
    small = logo.crop((cx - side // 2, cy - side // 2, cx + side // 2, cy + side // 2))
    sq.resize((256, 256), Image.LANCZOS).save(
        os.path.join(HERE, "narc-sentry.ico"),
        sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)],
        append_images=[small.resize((s, s), Image.LANCZOS) for s in (16, 24, 32, 48)])


if __name__ == "__main__":
    banner()
    arena_bmp()
    icon()
    print("done")
