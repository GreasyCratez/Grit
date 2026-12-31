#!/usr/bin/env python3
"""Grit's skin: the live controls over the Blender plates.

    python tools/make_skin.py <build/params.json> <out skins dir> [--preview <dir>]

Everything that stands still (panel, print, knobs, glass, keys) is in tools/chassis/plate_<page>.png. This script adds
what moves: the knob pointers, the values, the green displays with the waveform, the lit keys (cut from plate_<page>_on.png,
so their light and shadow match), the two pick-lists of MAIN, and the touch areas. Positions: panel_geom.py.

Q-Links: one bank per column, top to bottom. The banks hold the same controls in the same order as the rows of 0.3.x.
"""
import argparse
import json
import math
import os
import shutil
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
import gc_mark  # noqa: E402,F401   the Greasy.wtf logo is printed on every plate by panel_paint.py
import panel_geom as G  # noqa: E402
import spec  # noqa: E402
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, overlay_component)
from knob_indent_line import indent_line_strip  # noqa: E402

CHASSIS = os.path.join(HERE, "chassis")
P = spec.IDX
SS = 4
KNOB_BOX, KNOB_FRAMES = 72, 101
LCD_TOP, LCD_BOT = (14, 52, 32), (10, 40, 25)
LCD_INK = G.LED
LCD_LINE = (30, 82, 52)
LCD_BAND = G.LED                               # the chosen line of the browser
VALUE = G.LED                                  # live text on dark glass
FOCUS = G.YELLOW
WAVE_INK = [LCD_INK, (52, 122, 78), (255, 96, 74)]       # inside the selection, outside it, loop start
NLIST = len(spec.MENUS) + 1                    # values of "Open List": 0 = none, k + 1 = the list of spec.MENUS[k]


def H(pid):
    return "Parameter %d" % P[pid]


def rect(*v):
    return " ".join(str(int(round(x))) for x in v)


def rgba(c, a=255):
    return tuple(c) + (a,)


def argb(c, a=255):
    return "%02x%02x%02x%02x" % (a, c[0], c[1], c[2])


_F = {}


def font(size, kind="live"):
    key = (size, kind)
    if key not in _F:
        name = {"live": "TitilliumWeb-Bold.ttf", "semi": "BarlowSemiCondensed-SemiBold.ttf", "medium": "BarlowSemiCondensed-Medium.ttf"}[kind]
        _F[key] = ImageFont.truetype(os.path.join(HERE, "fonts", name), size)
    return _F[key]


# ---------------------------------------------------------------------------------------------------------------------
# pictures
# ---------------------------------------------------------------------------------------------------------------------
def pointer_strip():
    ptr = json.load(open(os.path.join(CHASSIS, "pointer.json"), encoding="utf-8"))
    c = KNOB_BOX / 2.0
    return indent_line_strip(KNOB_BOX, KNOB_FRAMES, (c, c + ptr["dy"]), (ptr["rx"], 0), (0, -ptr["ry"]),
                             sweep=G.SWEEP, rho=(-0.10, 0.98), width=0.21, depth=1.0, paint=(250, 248, 240))


def lcd(w, h):
    """the green filter glass of the display, shaded under the bezel"""
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    t = (y / max(1, h - 1))[..., None]
    im = np.array(LCD_TOP, np.float32) * (1 - t) + np.array(LCD_BOT, np.float32) * t
    edge = np.minimum(np.minimum(x, w - 1 - x), np.minimum(y * 0.8, h - 1 - y))
    im *= (0.86 + 0.14 * np.clip(edge / 16.0, 0, 1))[..., None]
    im *= (1 - 0.32 * np.clip(1 - y / 5.0, 0, 1))[..., None]
    return Image.fromarray(np.clip(im, 0, 255).astype(np.uint8)).convert("RGBA")


def wave_frame(colw, h, value):
    """one column of the waveform for a display value: a bar about the centre line"""
    lv, shade = value % spec.WAVE_LEVELS, value // spec.WAVE_LEVELS
    im = Image.new("RGBA", (colw, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    half = 1 + int(round(lv / float(spec.WAVE_LEVELS - 1) * (h // 2 - 3)))
    if shade == 2:
        d.rectangle([0, 0, 1, h - 1], fill=rgba(WAVE_INK[2]))
    d.rectangle([0, h // 2 - half, colw - (2 if colw > 2 else 1), h // 2 + half - 1], fill=rgba(WAVE_INK[shade]))
    return im


def strip(frames):
    w, h = frames[0].size
    im = Image.new("RGBA", (w, h * len(frames)))
    for i, f in enumerate(frames):
        im.paste(f, (0, i * h))
    assert im.height <= 16384
    return im


def lit_key(page, on, k):
    """a lit key cut from the lit plate; its outermost pixels fade into the resting picture"""
    x0, y0, x1, y1 = k["box"]
    im = on.crop((x0, y0, x1, y1)).convert("RGBA")
    m = Image.new("L", im.size, 110)
    ImageDraw.Draw(m).rectangle([1, 1, im.width - 2, im.height - 2], fill=255)
    im.putalpha(m)
    return im


def pressed(w, h):
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(im).rounded_rectangle([3, 3, w - 4, h - 4], 5, fill=G.YELLOW + (120,))
    return im


# ---------------------------------------------------------------------------------------------------------------------
# Pick-lists. The MPC's own MenuOverlay opens with empty rows for a third-party plugin (seen on MPC OS 3.10.1.12), so the
# two menus of MAIN are drawn here: touching the menu window sets "Open List" to that menu's number, and while it has that
# number the page shows, on top of everything else, a dimming layer (touch it: the list closes), the list with one
# radio Button per name on the menu's own parameter, and a Close key. The plugin sets Open List back to 0 as soon as the
# menu's parameter changes. (The other four menus are keys on their own pages since 0.4.0.)
# ---------------------------------------------------------------------------------------------------------------------
CELL, GAP, HEAD, PAD = (276, 56), 8, 66, 18
CLOSE = (110, 50)


def list_geom(pid):
    n = len(spec.PARAMS[P[pid]]["choices"])
    cols = 1 if n <= 5 else 2
    rows = (n + cols - 1) // cols
    pw = 2 * PAD + cols * CELL[0] + (cols - 1) * GAP
    ph = HEAD + rows * CELL[1] + (rows - 1) * GAP + PAD
    px, py = (G.W - pw) // 2, (G.H - ph) // 2
    cells = [(px + PAD + (j // rows) * (CELL[0] + GAP), py + HEAD + (j % rows) * (CELL[1] + GAP)) for j in range(n)]
    assert ph <= G.H - 8 and pw <= G.W - 8, pid
    return dict(px=px, py=py, pw=pw, ph=ph, cells=cells, close=(px + pw - PAD - CLOSE[0], py + 8))


def cap(w, h, base, words, ink, lamp=None):
    """a key drawn flat, for the pick-lists: a cap in its well, lit from above"""
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], 6 * SS, fill=(12, 12, 13, 255))
    m = 3 * SS
    d.rounded_rectangle([m, m, w * SS - m - 1, h * SS - m - 1], 5 * SS, fill=rgba(tuple(min(255, int(v * 1.12) + 8) for v in base)))
    d.rounded_rectangle([m + SS, m + 2 * SS, w * SS - m - SS - 1, h * SS - m - 1], 4 * SS, fill=rgba(tuple(int(v * .82) for v in base)))
    d.rounded_rectangle([m + 2 * SS, m + 2 * SS, w * SS - m - 2 * SS - 1, h * SS - m - 2 * SS - 1], 4 * SS, fill=rgba(base))
    if lamp:
        d.rounded_rectangle([15 * SS, (h / 2 - 11) * SS, 22 * SS, (h / 2 + 11) * SS], 2 * SS, fill=rgba(lamp), outline=(20, 12, 10, 255), width=SS)
        d.text((38 * SS, h / 2 * SS), words, font=font(24 * SS, "semi"), fill=rgba(ink), anchor="lm")
    else:
        d.text((w / 2 * SS, h / 2 * SS), words, font=font(22 * SS, "semi"), fill=rgba(ink), anchor="mm")
    return big.resize((w, h), Image.LANCZOS)


GREY_LAMP, LIT_LAMP = (110, 44, 38), (255, 240, 210)


def list_panel(pid):
    g = list_geom(pid)
    p = spec.PARAMS[P[pid]]
    w, h = g["pw"], g["ph"]
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], 10 * SS, fill=rgba(G.INK))
    d.rounded_rectangle([2 * SS, 2 * SS, w * SS - 2 * SS - 1, h * SS - 2 * SS - 1], 9 * SS, fill=(52, 55, 61, 255))
    im = big.resize((w, h), Image.LANCZOS)
    d = ImageDraw.Draw(im)
    d.rectangle([PAD, 22, PAD + 5, 46], fill=rgba(G.RED))
    d.text((PAD + 18, 34), p["name"].upper(), font=font(26, "semi"), fill=rgba(G.INK), anchor="lm")
    for (x, y), name in zip(g["cells"], p["choices"]):
        im.alpha_composite(cap(*CELL, G.KEY_GREY, name, G.DARK_INK, GREY_LAMP), (x - g["px"], y - g["py"]))
    im.alpha_composite(cap(*CLOSE, G.KEY_CREAM, "CLOSE", G.DARK_INK), (g["close"][0] - g["px"], g["close"][1] - g["py"]))
    return im


# ---------------------------------------------------------------------------------------------------------------------
# what the previews show: the default values and a small selection, as the MPC shows a page
# ---------------------------------------------------------------------------------------------------------------------
DEMO = {"smpstart": 120, "smpend": 820}         # a selection, so that the waveform shows what it does


def demo(pid):
    return DEMO.get(pid, spec.PARAMS[P[pid]]["default"])


def demo_text(pid):
    p = spec.PARAMS[P[pid]]
    v, d = demo(pid), p["disp"]
    if pid == "sample":
        return "01 Dusty Keys"
    if pid == "status":
        return "Mirage 29.4k 8 bit 3.00 s"
    if p["kind"] in ("choice", "bool"):
        return p["choices"][v]
    if d == "db":
        return "0 dB" if v == 0 else "%+d dB" % v
    if d == "edinfo":
        return "3.00 s  sel 0.36 - 2.46 s"
    if d == "brpath":
        return "/media/az01-internal-sd/Samples"
    if d == "bline":
        return ["[Breaks]", "[Drums]", "[Keys]", "Amen 170.wav", "Chord Stab Cm9.wav", "Kick Tight.wav", "Rhodes C3.wav"][int(pid[3:]) - 1]
    if d == "browse":
        return "4 / 12"
    if d == "bip":
        return "0" if v == 0 else "%+d" % v
    if d == "cents":
        return "%+d ct" % v if v else "0 ct"
    if d == "semi":
        return "%d st" % v
    if d == "note":
        return "%s %d" % (spec.NOTE[v % 12], v // 12 - 2)
    if d == "permille":
        return "%.1f %%" % (v * 0.1)
    if d == "pct":
        return "%d %%" % v
    if d == "pan":
        return "Centre" if v == 0 else ("L %d" % -v if v < 0 else "R %d" % v)
    if d == "cut":
        hz = min(15000.0, 20.0 * 2 ** (v * 10.0 / 127.0))
        return "%.1f kHz" % (hz / 1000) if hz >= 10000 else ("%.2f kHz" % (hz / 1000) if hz >= 1000 else "%.0f Hz" % hz)
    if d == "time":
        if v == 0 and pid.endswith("fade"):
            return "Off"
        s = 0.001 * 2 ** (v * 0.1429)
        return "%.1f s" % s if s >= 1 else "%.0f ms" % (s * 1000)
    if d == "lfo":
        hz = 0.02 * 2 ** (v * 0.115)
        return "%.2f Hz" % hz if hz < 1 else "%.1f Hz" % hz
    if d == "glide":
        return "Off" if v == 0 else "%.0f ms" % (((v * 0.01) ** 2 * 0.6 + 0.002) * 1000)
    if d == "mrate":
        return "(29.4k)" if v >= 100 else "%.1f kHz" % (29.41176 * 2 ** (-(100 - v) * 0.045))
    if d == "mbits":
        return "(8 bit)" if v == 0 else "%d bit" % (v + 3)
    if d == "cbits":
        return "Off" if v >= 16 else "%d bit" % v
    if d == "crate":
        return "Off" if v >= 100 else "%.1f kHz" % (0.3 * 2 ** (v * 0.072))
    if d == "speed":
        n = 4096 if v < 20 else (2048 if v < 40 else (1024 if v < 60 else (512 if v < 80 else 256)))
        return "%d  %.0f ms" % (v, n * 1000.0 / 44100)
    if d == "lfreq":
        hz = 80.0 * 2 ** (v * 0.0766)
        return "%.1f kHz" % (hz / 1000) if hz >= 1000 else "%.0f Hz" % hz
    if d == "gate":
        return "Off" if v == 0 else "%.0f dB" % (-96 + 0.76 * v)
    if d == "recthr":
        return "At once" if v == 0 else "%.0f dB" % (-60 + 0.6 * v)
    if d == "oddeven":
        return "Both" if v == 0 else ("Odd %d" % v if v > 0 else "Even %d" % -v)
    return str(v)


def norm(pid):
    p = spec.PARAMS[P[pid]]
    return (demo(pid) - p["lo"]) / float(max(1, p["hi"] - p["lo"]))


def demo_wave(c):
    """a plucked note, dark inside the selection"""
    t = c / float(spec.WAVE_COLS)
    amp = math.exp(-t * 3.2) * (0.75 + 0.25 * math.sin(t * 40.0)) * min(1.0, t * 60.0)
    shade = 0 if DEMO["smpstart"] <= t * 1000 < DEMO["smpend"] else 1
    return int(round(amp ** 0.6 * (spec.WAVE_LEVELS - 1))) + shade * spec.WAVE_LEVELS


# ---------------------------------------------------------------------------------------------------------------------
# the skin
# ---------------------------------------------------------------------------------------------------------------------
def value_label(colour, size, just="left"):
    return obj(("version", 1),
               ("textStyle", obj(("version", 1),
                                 ("font", obj(("version", 1), ("name", "Titillium Web"), ("style", "SemiBold"), ("height", float(size)))),
                                 ("colour", argb(colour)), ("justification", just + " verticallyCentred"), ("case", "Original"))),
               ("type", "Value"), ("handleName", "Data"))


DATA = obj(("version", 1), ("handleName", "Data"))
ACTS = [action("Mouse Down", "Q-Link", "Data", ""), action("Double Click", "Show Overlay", "Data", "knob overlay"),
        action("Enter Pressed", "Show Overlay", "Data", "knob overlay")]


class Skin:
    def __init__(self, preview):
        self.preview = preview
        self.assets, self.defs = {}, {}
        self.tabs, self.maps = [], []
        self.subs = {}
        self.defs["knob overlay"] = overlay_component("KnobOverlay", knob_overlay_data(False), "ff26262a")
        self.defs["touchShield"] = component_definition([], [], "00000000")
        self.asset("pointer.png", pointer_strip)

    def asset(self, name, make):
        if name not in self.assets:
            self.assets[name] = make()
        return name

    def clear(self, w, h):
        return self.asset("clear_%dx%d.png" % (w, h), lambda: Image.new("RGBA", (w, h), (0, 0, 0, 0)))

    # ---- one page
    def text(self, x, y, w, h, s, size, colour):
        ImageDraw.Draw(self.fg).text((x, y + h / 2.0), s, font=font(int(round(size * 0.72))), fill=rgba(colour), anchor="lm")

    def add(self, *a, **k):
        self.kids.append(entry(*a, **k))

    def touched(self, name, x0, y0, x1, y1):
        for n, (a0, b0, a1, b1) in self.touch:
            if x0 < a1 and a0 < x1 and y0 < b1 and b0 < y1:
                sys.exit("%s: touch areas overlap: %s / %s" % (self.page.tab, name, n))
        self.touch.append((name, (x0, y0, x1, y1)))

    def cell(self, c):
        x0, y0, x1, y1 = c["box"]
        w, h = x1 - x0, y1 - y0
        q = G.parts(c["box"])
        (kx, ky), (wx0, wy0, wx1, wy1) = q["knob"], q["window"]
        narrow = w < 220
        s = demo_text(c["pid"])
        m, size = (7, 25) if narrow else (11, 28)
        name, z = "cell %d" % w, KNOB_BOX
        if name not in self.defs:
            self.defs[name] = component_definition(ACTS, [
                entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "12ffffff"), ("outlineColour", argb(FOCUS)),
                                            ("backgroundInset", 1.0), ("outlineThickness", 2.0)), rect(0, 0, w, h), "No", "Show", "WhenFocussed"),
                entry("knob", "Knob", knob_filmstrip_data("pointer.png", KNOB_FRAMES), rect(kx - x0 - z / 2, ky - y0 - z / 2, z, z), "No", "Show", "Always"),
                entry("value", "Label", value_label(VALUE, size), rect(wx0 - x0 + m, wy0 - y0, wx1 - wx0 - m - 2, wy1 - wy0), "No", "Show", "Always")],
                "00000000")
        self.add("knob " + c["pid"], name, DATA, rect(x0, y0, w, h), "Yes", "Hide", "Always", remap=[("Data", H(c["pid"]))])
        self.touched(c["pid"], x0, y0, x1, y1)
        room = wx1 - wx0 - m - 2
        assert font(int(round(size * .72))).getlength(s) <= room, "%s: '%s' does not fit its read-out" % (c["pid"], s)
        self.text(wx0 + m, wy0, room, wy1 - wy0, s, size, VALUE)
        f = int(round(norm(c["pid"]) * (KNOB_FRAMES - 1)))
        self.fg.alpha_composite(self.assets["pointer.png"].crop((0, f * z, z, (f + 1) * z)), (int(kx - z / 2), int(ky - z / 2)))

    def key(self, n, k):
        x0, y0, x1, y1 = k["box"]
        w, h = x1 - x0, y1 - y0
        off = self.clear(w, h)
        if k["kind"] == "push":
            on = self.asset("press_%dx%d.png" % (w, h), lambda: pressed(w, h))
        else:
            on = self.asset("lit_%s_%02d.png" % (self.page.id, n), lambda: lit_key(self.page, self.lit, k))
            if spec.PARAMS[P[k["pid"]]]["default"] == k["idx"]:
                self.fg.alpha_composite(self.assets[on], (x0, y0))
        self.add("key %s %d" % (k["pid"], k["idx"]), "Button", button_data(on, off, k["idx"], k["n"]), rect(x0, y0, w, h), "No", "Hide", "Always",
                 remap=[("Data", H(k["pid"]))])
        self.touched("%s %d" % (k["pid"], k["idx"]), x0, y0, x1, y1)

    def screens(self):
        p = self.page
        d = ImageDraw.Draw(self.bg)
        for x0, y0, x1, y1 in p.lcds:
            self.bg.paste(lcd(x1 - x0, y1 - y0).convert("RGB"), (x0, y0))
        if p.wave:
            x, y, cw, h = p.wave
            w = cw * spec.WAVE_COLS
            soft = LCD_LINE
            for q in (0, 1, 2, 3, 4):
                a = min(x + w - 1, x + w * q // 4)
                if 0 < q < 4:
                    d.line([a, y, a, y + h - 1], fill=soft)
            for b in (y - 1, y + h // 2, y + h):
                d.line([x + 4, b, x + w - 5, b], fill=soft)
        for l in p.lines:
            if l["ink"] == "inverse":
                x0, y0, x1, y1 = l["box"]
                d.rounded_rectangle([x0 - 8, y0 + 2, x1 + 2, y1 - 3], 4, fill=LCD_BAND)
            elif l["pid"].startswith("brl") and l["pid"] not in ("brl1", "brl5"):
                x0, y0, x1, _ = l["box"]
                d.line([x0 - 4, y0, x1, y0], fill=LCD_LINE)

    def live(self):
        p = self.page
        self.screens()
        if p.wave:
            x, y, cw, h = p.wave
            file = self.asset("wave_%d.png" % cw, lambda: strip([wave_frame(cw, h, f) for f in range(3 * spec.WAVE_LEVELS)]))
            comp = "wavecol %d" % cw
            self.defs.setdefault(comp, component_definition([], [entry("strip", "Knob", knob_filmstrip_data(file, 3 * spec.WAVE_LEVELS),
                                                                       rect(0, 0, cw, h), "No", "Show", "Always")], "00000000"))
            for c in range(spec.WAVE_COLS):
                self.add("wave %03d" % (c + 1), comp, DATA, rect(x + c * cw, y, cw, h), "No", "Hide", "Always",
                         remap=[("Data", "Parameter %d" % (P["wv001"] + c))])
                self.fg.alpha_composite(wave_frame(cw, h, demo_wave(c)), (x + c * cw, y))
            # nothing under here is for touching: the shield swallows it, so no column is ever dragged
            self.add("wave shield", "touchShield", DATA, rect(x, y, cw * spec.WAVE_COLS, h), "No", "Show", "Always")
        for l in p.lines:
            x0, y0, x1, y1 = l["box"]
            colour = LCD_TOP if l["ink"] == "inverse" else LCD_INK
            self.add("text " + l["pid"], "Label", value_label(colour, l["size"]), rect(x0, y0, x1 - x0, y1 - y0), "No", "Show", "Always",
                     remap=[("Data", H(l["pid"]))])
            self.text(x0, y0, x1 - x0, y1 - y0, demo_text(l["pid"]), l["size"], colour)
        for n, (x0, y0, x1, y1) in p.picks:
            w, h = x1 - x0, y1 - y0
            self.add("pick %d" % n, "Button", button_data(self.asset("press_%dx%d.png" % (w, h), lambda: pressed(w, h)), self.clear(w, h), 1, 1),
                     rect(x0, y0, w, h), "No", "Hide", "Always", remap=[("Data", H("brpk%d" % n))])
            self.touched("line %d" % n, x0, y0, x1, y1)
        for m in p.menus:
            (x0, y0, x1, y1), (a0, b0, a1, b1) = m["box"], m["window"]
            d = ImageDraw.Draw(self.bg)
            cy = (b0 + b1) // 2
            d.polygon([(a1 - 26, cy - 4), (a1 - 10, cy - 4), (a1 - 18, cy + 6)], fill=G.YELLOW)
            self.add("menu " + m["pid"], "Label", value_label(VALUE, 28), rect(a0 + 11, b0, a1 - a0 - 42, b1 - b0), "No", "Show", "Always",
                     remap=[("Data", H(m["pid"]))])
            self.text(a0 + 11, b0, 0, b1 - b0, demo_text(m["pid"]), 28, VALUE)
            hit = self.clear(x1 - x0, y1 - y0)
            self.add("menu %s open" % m["pid"], "Button", button_data(hit, hit, spec.MENUS.index(m["pid"]) + 1, NLIST), rect(x0, y0, x1 - x0, y1 - y0),
                     "No", "Hide", "Always", remap=[("Data", H("uiopen"))])
            self.touched("menu " + m["pid"], x0, y0, x1, y1)

    def lists(self):
        """last on the page = on top of everything"""
        for m in self.page.menus:
            pid = m["pid"]
            k = spec.MENUS.index(pid) + 1
            only = dict(remap=[("Data", H("uiopen"))], invalidating=["IndexedEnabling/%d/%d/%s" % (k, NLIST, H("uiopen"))])
            g = list_geom(pid)
            n = len(spec.PARAMS[P[pid]]["choices"])
            dim = self.asset("list_dim.png", lambda: Image.new("RGBA", (G.W, G.H), (10, 10, 12, 150)))
            panel = self.asset("list_%s.png" % pid, lambda: list_panel(pid))
            self.add("list %s dim" % pid, "Button", button_data(dim, dim, 0, NLIST), rect(0, 0, G.W, G.H), "No", "Hide", "Always", **only)
            self.add("list %s panel" % pid, "Button", button_data(panel, panel, k, NLIST), rect(g["px"], g["py"], g["pw"], g["ph"]), "No", "Hide",
                     "Always", **only)
            for j, (x, y) in enumerate(g["cells"]):
                on = self.asset("list_%s_%02d.png" % (pid, j), lambda: cap(*CELL, G.YELLOW, spec.PARAMS[P[pid]]["choices"][j], (40, 20, 4), LIT_LAMP))
                self.add("list %s %d" % (pid, j), "Button", button_data(on, self.clear(*CELL), j, n), rect(x, y, *CELL), "No", "Hide", "Always",
                         remap=[("Data", H(pid))], invalidating=only["invalidating"])
            shut = self.clear(*CLOSE)
            self.add("list %s close" % pid, "Button", button_data(shut, shut, 0, NLIST), rect(*g["close"], *CLOSE), "No", "Hide", "Always", **only)
            if self.preview:
                im = self.shot.convert("RGBA")
                im.alpha_composite(self.assets[dim])
                im.alpha_composite(self.assets[panel], (g["px"], g["py"]))
                j = spec.PARAMS[P[pid]]["default"]
                im.alpha_composite(self.assets["list_%s_%02d.png" % (pid, j)], g["cells"][j])
                im.convert("RGB").save(os.path.join(self.preview, "Grit - list %s.png" % pid))

    def build(self, num, page):
        self.page = page
        self.bg = Image.open(os.path.join(CHASSIS, "plate_%s.png" % page.id)).convert("RGB")
        assert self.bg.size == (G.W, G.H)
        lit = os.path.join(CHASSIS, "plate_%s_on.png" % page.id)
        self.lit = Image.open(lit).convert("RGB") if os.path.isfile(lit) else None
        self.fg = Image.new("RGBA", self.bg.size)
        self.kids, self.touch = [], []
        self.live()
        for n, k in enumerate(page.keys):
            self.key(n, k)
        for c in page.cells:
            self.cell(c)
        frames, m = [], {n: -1 for n in range(1, 17)}
        for g, (_, ids) in enumerate(page.pg["groups"]):
            col = [c for c in page.cells if c["group"] == g]
            assert [c["pid"] for c in col] == ids, page.tab
            x0, y0, x1, y1 = col[0]["box"][0] - 2, col[0]["box"][1] - 3, col[0]["box"][2] + 2, col[-1]["box"][3] + 3
            for name, (a0, b0, a1, b1) in self.touch:
                if name not in ids and x0 < a1 and a0 < x1 and y0 < b1 and b0 < y1:
                    sys.exit("%s: the Q-Link frame %d cuts %s" % (page.tab, g + 1, name))
            frames.append(rect(x0, y0, x1 - x0, y1 - y0))
            for r, pid in enumerate(ids):
                m[13 + g - 4 * r] = P[pid]                       # column g, top to bottom: 13+g, 9+g, 5+g, 1+g
        for k, pid in enumerate(page.pg.get("knobs", [])):       # Bank: not drawn, the top of the first free column
            m[13 + len(page.pg["groups"]) + k] = P[pid]
        im = self.bg.convert("RGBA")
        im.alpha_composite(self.fg)
        self.shot = im.convert("RGB")
        if self.preview:
            name = "Grit - %02d %s %s" % (num + 1, page.key, page.tab)
            self.shot.save(os.path.join(self.preview, name + ".png"))
            d = ImageDraw.Draw(im)
            for f in frames:
                x, y, w, h = map(int, f.split())
                d.rounded_rectangle([x, y, x + w, y + h], 8, outline=(255, 60, 40, 255), width=3)
            im.convert("RGB").save(os.path.join(self.preview, name + " (Q-Link frames).png"))
        self.lists()
        file = "bg_%s.png" % page.id
        self.assets[file] = self.bg
        key = G.KEYS.index(page.key)
        sub = self.subs[page.key] = self.subs.get(page.key, -1) + 1
        self.tabs.append(obj(("version", 1), ("tabName", page.tab), ("fnKeyIndex", key), ("fnKeySubIndex", sub),
                             ("componentDefinition", component_definition([], self.kids, "ff292c31", bg_image=file)), ("qlinkBoundsData", frames)))
        self.maps.append(obj(("Tab", key + 1), ("SubTab", sub + 1), ("Bank Direction", "Column"),
                             ("Q-Links", Obj(("Q-Link %d" % q, v) for q, v in m.items()))))

    def write(self, out):
        info = obj(("version", 1), ("type", "CompleteDescription"))
        reps = [obj(("key", H(p["id"])), ("value", list(p["choices"]))) for p in spec.PARAMS if p["kind"] in ("choice", "bool")]
        tui = obj(("pageData", obj(("version", 1),
                                   ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                                                ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in self.defs.items()]))),
                                   ("replacementStrings", reps), ("info", info), ("tabs", self.tabs))))
        # Program mode: the columns of MAIN > MAIN
        q = {13 + i // 4 - 4 * (i % 4): P[pid] for i, pid in enumerate(spec.PROGRAM_QLINKS)}
        links = obj(("version", 4), ("info", info), ("Screen Mode Q-Links", obj(("version", 4), ("map", self.maps))),
                    ("Program Mode Q-Links", Obj(("Q-Link %d" % n, q[n]) for n in range(1, 17))))
        for name, data in (("TUI", tui), ("Q-Links", links)):
            with open(os.path.join(out, name + ".json"), "w", encoding="utf-8", newline="\n") as f:
                f.write(dump_json(data) + "\n")
        for name, im in self.assets.items():
            im.save(os.path.join(out, name), optimize=True)


def check_params(path):
    with open(path, encoding="utf-8") as f:
        names = [p["name"] for p in json.load(f)["params"]]
    want = [p["name"] for p in spec.PARAMS]
    if names != want:
        for i, (a, b) in enumerate(zip(names, want)):
            if a != b:
                sys.exit('make_skin: parameter %d is "%s", the skin expects "%s"' % (i, a, b))
        sys.exit("make_skin: the plugin has %d parameters, the skin expects %d" % (len(names), len(want)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    a = ap.parse_args()
    spec.check()
    if a.params != "-":
        check_params(a.params)
    shutil.rmtree(a.out, ignore_errors=True)
    os.makedirs(a.out)
    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        for f in os.listdir(a.preview):
            if f.startswith("Grit - "):
                os.remove(os.path.join(a.preview, f))
    skin = Skin(a.preview)
    for num, page in enumerate(G.PAGES):
        skin.build(num, page)
    # everything a player can turn or press must be on a page
    placed = {c["pid"] for p in G.PAGES for c in p.cells} | {k["pid"] for p in G.PAGES for k in p.keys} | \
             {m["pid"] for p in G.PAGES for m in p.menus} | {l["pid"] for p in G.PAGES for l in p.lines}
    rest = [p["id"] for p in spec.PARAMS if p["id"] not in placed and not p["id"].startswith(("wv", "brpk")) and p["id"] not in ("uiopen", "bank")]      # Bank is a Q-Link only
    assert not rest, "not on any page: %s" % rest
    skin.write(a.out)
    raw = sum(im.width * im.height * 4 for im in skin.assets.values()) / 1e6
    disk = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out)) / 1e6
    print("make_skin: %d tabs, %d pictures, %.1f MB on disk, %.1f MB unpacked" % (len(skin.tabs), len(skin.assets), disk, raw))


if __name__ == "__main__":
    main()
