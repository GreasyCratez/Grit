"""panel_paint.py - the print on Grit's panel (3x screen pixels) and on its key caps.

    python tools/panel_paint.py     writes tools/chassis/print_<page>.png and tools/chassis/keys/<page>_<n>[_on].png

White ink on charcoal sampler paint. Uses gc_mark.stamp for the Greasy.wtf logo (never text).
"""
import math
import os
import random
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gc_mark  # noqa: E402
import panel_geom as G  # noqa: E402
import spec  # noqa: E402

S = 3
PAINT, INK, SOFT = G.PAINT, G.INK, G.SOFT
RULE = (104, 108, 114)
OUT = os.path.join(HERE, "chassis")
KEYS = os.path.join(OUT, "keys")
GREY = (G.KEY_GREY, G.DARK_INK)
LIT = (G.YELLOW, (36, 20, 2))
CREAM = (G.KEY_CREAM, G.DARK_INK)
RECD = (G.KEY_RED, (255, 244, 238))
RECL = (G.KEY_REC, (50, 4, 0))
KEY_SMALL = 19


def font(size, kind="semi"):
    if kind == "logo":
        f = ImageFont.truetype(os.path.join(HERE, "fonts", "Montserrat-VF.ttf"), int(round(size * S)))
        f.set_variation_by_axes([900])
        return f
    name = {"semi": "BarlowSemiCondensed-SemiBold.ttf", "medium": "BarlowSemiCondensed-Medium.ttf"}[kind]
    return ImageFont.truetype(os.path.join(HERE, "fonts", name), int(round(size * S)))


def width(s, size, track=0.0, kind="semi"):
    f = font(size, kind)
    return sum(f.getlength(c) for c in s) / S + track * (len(s) - 1) if track else f.getlength(s) / S


def text(d, x, y, s, size, fill=INK, anchor="lm", track=0.0, kind="semi"):
    f = font(size, kind)
    if not track:
        d.text((x * S, y * S), s, font=f, fill=fill, anchor=anchor)
        return f.getlength(s) / S
    w = width(s, size, track, kind)
    cx = x - w / 2.0 if anchor[0] == "m" else x - w if anchor[0] == "r" else x
    for c in s:
        d.text((cx * S, y * S), c, font=f, fill=fill, anchor="l" + anchor[1])
        cx += f.getlength(c) / S + track
    return w


def fit(s, size, room, track):
    """the largest size and tracking that fit the room"""
    while width(s, size, track) > room and size > 17:
        if track > 0.3:
            track -= 0.3
        else:
            size -= 0.5
    return size, track


def frame(d, box, title, tab):
    x0, y0, x1, y1 = box
    d.rounded_rectangle([x0 * S, y0 * S, x1 * S, y1 * S], radius=8 * S, outline=RULE, width=int(1.2 * S))
    d.rounded_rectangle([x0 * S, y0 * S, x1 * S, (y0 + 5) * S], radius=2 * S, fill=tab)      # the thick rule over a group
    w = width(title, 19, 1.8)
    d.rounded_rectangle([x0 * S, y0 * S, (x0 + w + 30) * S, (y0 + G.TAB_H) * S], radius=8 * S, fill=tab)
    d.rectangle([x0 * S, (y0 + 12) * S, (x0 + 12) * S, (y0 + G.TAB_H) * S], fill=tab)
    d.rectangle([(x0 + w + 18) * S, y0 * S, (x0 + w + 30) * S, (y0 + 12) * S], fill=tab)
    text(d, x0 + 15, y0 + G.TAB_H / 2.0 - 0.5, title, 19, INK if tab == G.RED else G.DARK_INK, "lm", 1.8)


def scale(d, x, y, bipolar, steps=0):
    r = G.KNOB[0] * G.PPU
    n = steps if 2 <= steps <= 14 else 11
    for i in range(n):
        a = math.radians(-G.SWEEP / 2.0 + G.SWEEP * i / (n - 1))
        major = i in (0, n - 1) or (n % 2 == 1 and i == n // 2) or 2 <= steps <= 14
        centre = bipolar and n % 2 == 1 and i == n // 2
        p = [(x + q * math.sin(a), y - q * math.cos(a)) for q in (r + 5, r + (12.5 if centre else 11.5 if major else 9))]
        d.line([(p[0][0] * S, p[0][1] * S), (p[1][0] * S, p[1][1] * S)], fill=INK if major else SOFT,
               width=int((3.2 if centre else 2.2 if major else 1.5) * S))


def ground():
    """painted steel: an even charcoal with the faintest unevenness"""
    rng = np.random.default_rng(1987)
    h, w = G.H * S, G.W * S
    big = np.asarray(Image.fromarray((rng.random((8, 14)) * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC), np.float32) - 127
    speck = np.asarray(Image.fromarray((rng.random((h // 2, w // 2)) * 255).astype(np.uint8)).resize((w, h), Image.BILINEAR)
                       .filter(ImageFilter.GaussianBlur(1.2)), np.float32) - 127
    v = big * .010 + speck * .055
    im = np.array(PAINT, np.float32)[None, None] + v[..., None] * np.array([1, .98, .93], np.float32)
    return Image.fromarray(np.clip(im, 0, 255).astype(np.uint8))


def wordmark(size=33):
    """GRIT: heavy capitals, the letters eaten away a little"""
    f = font(size, "logo")
    l, t, r, b = f.getbbox("GRIT")
    m = Image.new("L", (r - l, b - t), 0)
    d = ImageDraw.Draw(m)
    d.text((-l, -t), "GRIT", font=f, fill=255)
    rnd = random.Random(12)
    for _ in range(85):
        x, y, q = rnd.randint(0, m.width), rnd.randint(0, m.height), rnd.uniform(.3, .85) * S
        d.ellipse([x - q, y - q, x + q, y + q], fill=0)
    return m


def header(im, d, p):
    y = G.HEADER_Y
    gc_mark.stamp(im, 64 * S, int((y - 100 / gc_mark.ASPECT / 2) * S), 100 * S, INK)
    d.rectangle([184 * S, (y - 13) * S, 189 * S, (y + 13) * S], fill=G.RED)
    m = wordmark()
    im.paste(Image.new("RGB", m.size, G.YELLOW), (198 * S, y * S - m.height // 2), m)
    x = 198 + m.width / S + 20
    d.line([x * S, (y - 14) * S, x * S, (y + 14) * S], fill=SOFT, width=int(1.4 * S))
    text(d, x + 20, y, p.subtitle, 22, SOFT, "lm", 0.4, "medium")
    title = p.tab if p.tab == p.key else "%s  %s" % (p.key, p.tab)
    w = text(d, G.W - 74, y, title, 22, INK, "rm", 2.6)
    x1 = G.W - 74 - w - 14
    d.rounded_rectangle([(x1 - 20) * S, (y - 9) * S, x1 * S, (y + 9) * S], 3 * S, fill=G.YELLOW)
    d.line([44 * S, 57 * S, (G.W - 44) * S, 57 * S], fill=INK, width=int(1.8 * S))


def wrap(s, w, size, kind):
    out, line = [], ""
    for word in s.split():
        t = (line + " " + word).strip()
        if line and width(t, size, 0.2, kind) > w:
            out.append(line)
            line = word
        else:
            line = t
    return out + [line]


def note(d, x, y, w, paragraphs, bottom):
    for s in paragraphs:
        if not s:
            y += 13
        elif s[0] == "#":
            text(d, x, y, s[1:], 21, INK, "lm", 1.4)
            y += 27
        else:
            for line in wrap(s, w, 22, "medium"):
                text(d, x, y, line, 22, SOFT, "lm", 0.2, "medium")
                y += 27
    assert y - 27 + 10 <= bottom, "a note runs out of its frame: %d > %d (%s)" % (y - 17, bottom, paragraphs[0])


def adsr(d, x0, y0, x1, y1):
    """an engraved envelope with its four parts named"""
    w, h = x1 - x0, y1 - y0
    pts = [(0, 1), (.17, 0), (.40, .48), (.72, .48), (1, 1)]
    q = [((x0 + w * a) * S, (y0 + h * b) * S) for a, b in pts]
    for a, _ in pts[1:4]:
        for k in range(0, int(h), 10):
            d.line([(x0 + w * a) * S, (y0 + k) * S, (x0 + w * a) * S, (y0 + k + 4) * S], fill=RULE, width=S)
    d.line([x0 * S, y1 * S, x1 * S, y1 * S], fill=SOFT, width=int(1.4 * S))
    d.line(q, fill=G.YELLOW, width=5 * S, joint="curve")
    for a, b in q[1:4]:
        d.ellipse([a - 7 * S, b - 7 * S, a + 7 * S, b + 7 * S], fill=PAINT, outline=G.YELLOW, width=3 * S)
    for a, s in ((.085, "ATTACK"), (.285, "DECAY"), (.56, "SUSTAIN"), (.86, "RELEASE")):
        text(d, x0 + w * a, y1 + 20, s, 20, INK, "mm", 1.2)


def paint(p, base):
    im = base.copy()
    d = ImageDraw.Draw(im)
    header(im, d, p)
    for box, title, colour in p.frames:
        frame(d, box, title, colour)
    for c in p.cells:
        q = G.parts(c["box"])
        par = spec.PARAMS[spec.IDX[c["pid"]]]
        scale(d, q["knob"][0], q["knob"][1], par["lo"] < 0, par["hi"] + 1 if par["kind"] == "choice" else 0)
        size, track = fit(c["name"], 22, c["box"][2] - 4 - q["name"][0], 1.4)
        text(d, q["name"][0], q["name"][1], c["name"], size, INK, "lm", track)
    for x, y, s, size, colour, anchor in p.words:
        text(d, x, y, s, size, colour, anchor, 1.2 if s.isupper() else 0.2, "semi" if s.isupper() else "medium")
    for x, y, w, paragraphs in p.notes:
        box = next(b for b, _, _ in p.frames if b[0] <= x <= b[2] and b[1] <= y <= b[3])
        note(d, x, y, w, paragraphs, box[3])
    for a in p.art:
        if a[0] == "adsr":
            adsr(d, *a[1:])
    im.save(os.path.join(OUT, "print_%s.png" % p.id), compress_level=1)


def icon(d, kind, cx, cy, ink):
    """one cycle of an LFO shape"""
    w, h = 40, 22
    if kind == "sh":
        lv = [.6, .1, .85, .35, 1, .5]
        p = [q for k, v in enumerate(lv) for q in ((k / 6, v), ((k + 1) / 6, v))]
    elif kind == "drift":
        p = [(t / 24, .5 + .28 * math.sin(t * .42) + .2 * math.sin(t * .23 + 2)) for t in range(25)]
    else:
        p = {"tri": [(0, 1), (.25, 0), (.75, 1), (1, 0)], "down": [(0, 0), (.5, 1), (.5, 0), (1, 1)], "up": [(0, 1), (.5, 0), (.5, 1), (1, 0)],
             "square": [(0, 1), (0, 0), (.5, 0), (.5, 1), (1, 1), (1, 0)]}[kind]
    d.line([((cx - w / 2 + w * a) * S, (cy - h / 2 + h * b) * S) for a, b in p], fill=ink, width=int(2.6 * S), joint="curve")


def key_print(k, file, colours):
    x0, y0, x1, y1 = k["box"]
    w, h = x1 - x0, y1 - y0
    base, ink = colours
    im = Image.new("RGB", (w * S, h * S), base)
    d = ImageDraw.Draw(im)
    s, sub = k["text"], k["sub"]
    cx, cy = w / 2.0, h / 2.0
    if s in "<>":
        q = -1 if s == "<" else 1
        d.polygon([((cx - 8 * q) * S, (cy - 12) * S), ((cx + 11 * q) * S, cy * S), ((cx - 8 * q) * S, (cy + 12) * S)], fill=ink)
    elif k["kind"] == "rec":
        d.ellipse([(cx - 78) * S, (cy - 11) * S, (cx - 56) * S, (cy + 11) * S], fill=ink)
        text(d, cx - 38, cy, s, 27, ink, "lm", 2.0)
    elif k["kind"] == "toggle" and w > G.WIDE_KEY:
        text(d, 38, cy - (13 if sub else 0), s, 23, ink, "lm", 1.0)
        if sub:
            text(d, 38, cy + 14, sub, 21, ink, "lm", 0.2, "medium")
        if k.get("icon"):
            icon(d, k["icon"], w - 42, cy, ink)
    else:
        lamp = 10 if k["kind"] == "toggle" else 0
        size, track = fit(s, 22, w - 12, 1.0)
        if k["kind"] == "toggle" and h < 64:
            lamp = 7
        text(d, cx, cy + (lamp - 11 if sub else lamp), s, size, ink, "mm", track)
        if sub:
            text(d, cx, cy + 27, sub, fit(sub, 21, w - 12, 0)[0], ink, "mm", 0, "medium")
    im.save(os.path.join(KEYS, file), compress_level=1)


if __name__ == "__main__":
    os.makedirs(KEYS, exist_ok=True)
    base = ground()
    with ThreadPoolExecutor(4) as ex:
        list(ex.map(lambda p: paint(p, base), G.PAGES))
    n = 0
    for p in G.PAGES:
        for i, k in enumerate(p.keys):
            rest, lit = {"toggle": (GREY, LIT), "rec": (RECD, RECL), "push": (CREAM, None)}[k["kind"]]
            if k["pid"] == "brdel":
                rest = (G.KEY_CREAM, G.KEY_RED)          # the one key that takes something away
            key_print(k, "%s_%02d.png" % (p.id, i), rest)
            if lit:
                key_print(k, "%s_%02d_on.png" % (p.id, i), lit)
            n += 1
    print("print: %d pages, %d keys" % (len(G.PAGES), n))
