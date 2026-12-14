#!/usr/bin/env python3
"""Grit skin: writes Plugin Skins (TUI.json, Q-Links.json, PNGs) from tools/spec.py, plus previews.

Look: the front panel of a late-80s rack sampler that has seen some use. A bone-coloured steel panel with a few
scuffs, printed section frames with a coloured tab per function key, dark lettering, grey knobs with a white line,
grey rubber keys with a red LED, and green-grey LCD windows for everything that shows a value.

Every page follows the same rules:
  * knobs on the Q-Links sit in rows of four, one bank per row (spec.PAGES); the MPC frames the bank whose knobs
    are live;
  * keys, menus and displays sit beside the knobs they belong to, each with its own touch area (checked: no two
    touch areas overlap, and no Q-Link frame cuts through a control). They are parameters too.
  * everything that never changes (labels, value windows, frames, hints) is painted into the page background:
    the MPC draws only knobs, keys and live text over it.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>]
"""
import argparse
import json
import math
import os
import random
import re
import shutil
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
import spec  # noqa: E402
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, overlay_component)

FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
FONT_MED = os.path.join(HERE, "fonts", "BarlowSemiCondensed-Medium.ttf")
FONT_PANEL = os.path.join(HERE, "fonts", "Montserrat-VF.ttf")
FONT_NAME = "Titillium Web"
P = spec.IDX
W, HT, SS = 1280, 628, 4

# palette
PANEL_TOP, PANEL_BOT = (206, 202, 190), (188, 184, 171)
SEC_FILL, SEC_EDGE = (214, 210, 199), (118, 114, 104)
DARK_TOP, DARK_BOT = (54, 55, 60), (40, 41, 46)
INK, INK_DIM = (34, 34, 38), (92, 90, 84)
PAPER, PAPER_DIM = (232, 230, 220), (176, 176, 168)
LCD_BG, LCD_HI, LCD_TEXT = (160, 178, 142), (178, 194, 158), (22, 34, 24)
LED_ON = (255, 52, 36)
ACCENT = {"MAIN": (222, 96, 30), "SAMPLE": (192, 44, 40), "ENGINES": (38, 94, 164), "FILTER": (24, 124, 112),
          "MOD": (112, 70, 152), "GRIT": (30, 30, 34)}

# geometry
WAVE_W, WAVE_H = 7, 170        # one waveform column (96 frames x 170 px keeps wave_strip.png under 16384 px)
K = 64                         # knob
CW = 116                       # knob cell width (touch area)
CELL_H = K + 46
KEY = (76, 44)                 # key image (w, h)
MENU_H = 38
PITCH = 128                    # knob to knob in a row

# selectors (stepped lists on a knob): drawn with a dot instead of a line
ENC = [r"^edzoom$", r"^machine$", r"^m\dsrc$", r"^m\ddest$", r"^voices$", r"^bend$", r"^xpose$", r"^smproot$", r"coarse$", r"^addparts$",
       r"^mbits$", r"^crbits$", r"^restune$"]


def is_enc(pid):
    return any(re.search(pat, pid) for pat in ENC)


def H(pid):
    return "Parameter %d" % P[pid]


def font(path, size):
    return ImageFont.truetype(path, size)


_PF = {}


def panel_font(size, weight=800):
    key = (size, weight)
    if key not in _PF:
        f = ImageFont.truetype(FONT_PANEL, size)
        try:
            f.set_variation_by_axes([weight])
        except Exception:
            pass
        _PF[key] = f
    return _PF[key]


def rgba(c, a=255):
    return tuple(c) + (a,)


def argb(c, a=255):
    return "%02x%02x%02x%02x" % (a, c[0], c[1], c[2])


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


# ------------------------------------------------------------------------------------------------------------------
# lettering: condensed semi-bold, drawn 4x and scaled down
# ------------------------------------------------------------------------------------------------------------------
_TEXT = {}


def ink_text(s, size, fill, path=FONT_SEMI):
    key = (s, size, tuple(fill), path)
    if key not in _TEXT:
        f = font(path, size * SS)
        l, t, r, b = f.getbbox(s)
        asc, desc = f.getmetrics()
        w, h = r - l + 2 * SS, asc + desc + 2 * SS
        m = Image.new("L", (max(1, w), h), 0)
        ImageDraw.Draw(m).text((SS - l, SS), s, font=f, fill=255)
        m = m.resize((max(1, w // SS), max(1, h // SS)), Image.LANCZOS)
        g = Image.new("RGBA", m.size, tuple(fill) + (0,))
        g.putalpha(m)
        _TEXT[key] = g
    return _TEXT[key]


def put(im, g, xy, anchor="mm"):
    x, y = xy
    w, h = g.size
    x -= {"l": 0, "m": w / 2.0, "r": w}[anchor[0]]
    y -= {"t": 0, "m": h / 2.0, "b": h}[anchor[1]]
    im.alpha_composite(g, (int(round(x)), int(round(y))))


def label(im, xy, s, size=16, fill=INK, anchor="mm", path=FONT_SEMI):
    for i, ln in enumerate(s.split("|")):
        put(im, ink_text(ln, size, fill, path), (xy[0], xy[1] + i * (size + 2)), anchor)


# ------------------------------------------------------------------------------------------------------------------
# labels
# ------------------------------------------------------------------------------------------------------------------
LABELS = {"volume": "Volume", "smplevel": "Level", "smpstart": "Start", "smpend": "End", "smplstart": "Loop Start",
          "smpxfade": "Loop X-Fade", "smproot": "Root Key", "smpcoarse": "Coarse", "smpfine": "Fine",
          "machine": "Machine", "mrate": "Rate", "mbits": "Bits", "osclevel": "Level", "oscshape": "Shape",
          "osccoarse": "Coarse", "oscfine": "Fine", "oscsub": "Sub", "wtlevel": "Level", "wtpos": "Position",
          "wtcoarse": "Coarse", "wtfine": "Fine", "addlevel": "Level", "addparts": "Partials", "addtilt": "Tilt",
          "addodd": "Odd / Even", "addstretch": "Stretch", "adddecay": "Partial Decay", "addcoarse": "Coarse",
          "addfine": "Fine", "inlevel": "Input Level", "recthr": "Threshold", "resmix": "Mix", "restune": "Tune",
          "resstruct": "Structure", "resbright": "Brightness", "resdecay": "Decay", "fcut": "Cutoff", "fres": "Resonance",
          "fenv": "Env Amount", "fkey": "Key Follow", "fvel": "Velocity", "fdrive": "Drive", "fa": "Attack", "fd": "Decay",
          "fs": "Sustain", "fr": "Release", "aa": "Attack", "ad": "Decay", "as": "Sustain", "ar": "Release",
          "avel": "Velocity", "pan": "Pan", "spread": "Spread", "l1rate": "LFO 1 Rate", "l1fade": "LFO 1 Fade",
          "l2rate": "LFO 2 Rate", "l2fade": "LFO 2 Fade", "ma": "Attack", "md": "Decay", "ms": "Sustain", "mr": "Release",
          "drvamt": "Drive", "drvtone": "Tone", "crbits": "Bits", "crrate": "Rate", "crjit": "Jitter", "crmix": "Mix",
          "lsloss": "Loss", "lsspeed": "Speed", "lsmix": "Global", "lsverb": "Verb", "lsfreq": "Freq", "lsfilt": "Filter",
          "lsgate": "Gate", "lsdecay": "Verb Decay", "vncomp": "Comp", "vnnoise": "Noise", "vnwow": "Wow",
          "vnflut": "Flutter", "width": "Width", "voices": "Polyphony", "glide": "Glide", "bend": "Bend Range",
          "xpose": "Transpose", "tune": "Master Tune", "edzoom": "Zoom", "edfade": "Fade Length", "edgain": "Gain",
          "brpos": "Scroll", "mphamt": "Morph"}


def lab(pid):
    if pid in LABELS:
        return LABELS[pid]
    m = re.match(r"^m(\d)(src|dest|amt)$", pid)
    if m:
        return {"src": "Source", "dest": "Destination", "amt": "Amount"}[m.group(2)]
    return spec.PARAMS[P[pid]]["name"]


def bipolar(pid):
    p = spec.PARAMS[P[pid]]
    return p["kind"] == "int" and p["lo"] < 0


# ------------------------------------------------------------------------------------------------------------------
# layout
# ------------------------------------------------------------------------------------------------------------------
class Lay:
    def __init__(self, pg):
        self.pg = pg
        self.w = []          # controls (touchable or live text)
        self.d = []          # painted decoration, in order
        self.q = {pid: g for g, (_, ids) in enumerate(pg["groups"]) for pid in ids}
        self.accent = ACCENT[pg["key"]]

    def section(self, x0, y0, x1, y1, title=None, dark=False):
        self.d.append(("section", x0, y0, x1, y1, dark, title))

    def text(self, x, y, s, size=16, fill=INK, anchor="mm"):
        self.d.append(("text", x, y, s, size, fill, anchor))

    def note(self, x, y, lines, size=16, fill=PAPER, gap=6):
        self.d.append(("note", x, y, lines, size, fill, gap))

    def art(self, kind, *a):
        self.d.append((kind,) + a)

    def knob(self, pid, cx, cy, text=None, value=True, cw=CW):
        self.w.append(dict(kind="knob", param=pid, cx=cx, cy=cy, size=K, value=value, enc=is_enc(pid), cw=cw,
                           label=text if text is not None else lab(pid), qlink=pid in self.q))

    def row(self, ids, cy, x0, labels=None, pitch=PITCH):
        for c, pid in enumerate(ids):
            self.knob(pid, x0 + c * pitch, cy, labels[c] if labels else None)

    def key(self, pid, cx, y, text, idx=None):
        p = spec.PARAMS[P[pid]]
        self.w.append(dict(kind="key", param=pid, cx=cx, y=y, label=text,
                           idx=1 if idx is None else idx, n=1 if idx is None else len(p["choices"])))

    def keys(self, pid, cx0, y, pitch=92, labels=None):
        ch = spec.PARAMS[P[pid]]["choices"]
        for i, c in enumerate(ch):
            self.key(pid, cx0 + i * pitch, y, labels[i] if labels else c, idx=i)

    def menu(self, pid, cx, y, w, text):
        self.w.append(dict(kind="menu", param=pid, cx=cx, y=y, w=w, h=MENU_H, label=text))

    def lcd(self, pid, x, y, w, h, size):
        self.w.append(dict(kind="lcd", param=pid, x=x, y=y, w=w, h=h, size=size))

    def wave(self, x, y, colw, h):
        """The waveform: spec.WAVE_COLS film-strip columns written by the plugin, under a touch shield."""
        self.w.append(dict(kind="wave", param="wv001", x=x, y=y, w=colw * spec.WAVE_COLS, h=h, colw=colw))

    def bline(self, k, x, y, w, h, size):
        """One line of the browser list: live text, and a touch area that picks the line."""
        self.w.append(dict(kind="bline", param="brl%d" % k, pick="brpk%d" % k, x=x, y=y, w=w, h=h, size=size,
                           mid=k == (spec.BROWSE_LINES + 1) // 2))


def bounds(wd):
    k = wd["kind"]
    if k == "knob":
        return wd["cx"] - wd["cw"] // 2, wd["cy"] - wd["size"] // 2, wd["cw"], CELL_H
    if k == "key":
        return wd["cx"] - KEY[0] // 2, wd["y"], KEY[0], KEY[1]
    if k == "menu":
        return wd["cx"] - wd["w"] // 2, wd["y"], wd["w"], wd["h"]
    return wd["x"], wd["y"], wd["w"], wd["h"]


LX = 86            # first knob of a row in a section that starts at x = 10
RX = 720           # first knob of a row in the right half


def sample_bar(L, rescan=False):
    """The strip every sample page starts with: name window, - / + keys, status."""
    L.section(10, 8, 1270, 150, None, dark=True)
    L.art("logo", 30, 44)
    L.art("tagline", 190, 44, "DISCOLORATION SAMPLER")
    L.lcd("sample", 30, 72, 500, 62, 34)
    L.key("smpprev", 590, 80, "Sample -")
    L.key("smpnext", 680, 80, "Sample +")
    if rescan:
        L.key("rescan", 770, 80, "Rescan")
    L.lcd("status", 860, 84, 390, 40, 24)
    L.text(862, 66, "STATUS", 13, PAPER_DIM, "lm")


def lay_main(L):
    g = L.pg["groups"]
    L.section(10, 8, 1270, 196, None, dark=True)
    L.art("logo", 30, 44)
    L.art("tagline", 190, 44, "DISCOLORATION SAMPLER")
    L.lcd("sample", 30, 72, 520, 62, 34)
    L.key("smpprev", 606, 80, "Sample -")
    L.key("smpnext", 696, 80, "Sample +")
    L.lcd("status", 30, 146, 520, 38, 24)
    L.menu("machine", 900, 52, 230, "MACHINE")
    L.menu("ftype", 1146, 52, 210, "FILTER")
    L.text(800, 136, "Filter mode", 15, PAPER_DIM, "lm")
    L.keys("fmode", 960, 112, 100, ["LP", "BP", "HP"])
    for r, (y0, y1) in enumerate(((204, 408), (416, 620))):
        cy = y0 + 84
        L.section(10, y0, 636, y1, g[r * 2][0].upper())
        L.section(644, y0, 1270, y1, g[r * 2 + 1][0].upper())
        # two Rates and two Losses share this page: say whose
        own = {"mrate": "Sample Rate", "crrate": "Crush Rate", "lsmix": "Lossy Mix", "lsloss": "Lossy Loss", "vnwow": "Vinyl Wow"}
        L.row(g[r * 2][1], cy, LX + 40, labels=[own.get(i, lab(i)) for i in g[r * 2][1]])
        L.row(g[r * 2 + 1][1], cy, RX + 40, labels=[own.get(i, lab(i)) for i in g[r * 2 + 1][1]])


def lay_setup(L):
    g = L.pg["groups"]
    L.section(10, 8, 636, 212, "VOICES")
    L.row(g[0][1], 92, LX + 40)
    L.section(10, 220, 636, 424, "TUNING / OUTPUT")
    L.row(g[1][1], 304, LX + 40)
    L.section(10, 432, 636, 620, "VOICE MODE")
    L.keys("vmode", 150, 478, 130)
    L.text(40, 580, "Mono retriggers every key; Legato glides between held keys", 14, INK_DIM, "lm")
    L.section(644, 8, 1270, 620, "GETTING AROUND", dark=True)
    L.note(668, 60, ["MAIN       the sample, the machine that plays it, the sixteen",
                     "                 controls worth having under your hands",
                     "SAMPLE   start / end / loop / pitch;  MACHINE: which sampler,",
                     "                 its rate and word length;  INPUT: record from Grit In",
                     "ENGINES  oscillator + wavetable, additive, resonator",
                     "FILTER     the voice filter (one model per sampler) and the amp",
                     "MOD         two LFOs, a mod envelope, eight mod slots",
                     "GRIT          drive + crusher, lossy (codec), vinyl sim",
                     "",
                     "Your own samples: put WAV files in a folder called",
                     "\"Grit Samples\" at the top of any drive, then SAMPLE > Rescan.",
                     "Samples are played mono; up to 23 seconds each.",
                     "",
                     "Sampling: insert the effect \"Grit In\" on the track you want",
                     "to hear, then SAMPLE > INPUT.",
                     "",
                     "Lossy adds one frame of delay while Global is up (Speed",
                     "sets the frame: 6 ms at the fast end, 93 ms at the slow end)."], 16)


def lay_sample(L):
    g = L.pg["groups"]
    sample_bar(L, rescan=True)
    L.section(10, 158, 636, 386, "REGION")
    L.row(g[0][1], 242, LX + 40)
    L.section(10, 394, 636, 620, "LOOP FADE / PITCH")
    L.row(g[1][1], 478, LX + 40)
    L.section(644, 158, 1270, 386, "PLAYBACK")
    L.text(672, 214, "Loop", 16, INK, "lm")
    L.keys("smploop", 776, 196, 100)
    L.key("smprev", 776, 286, "Reverse")
    L.key("smponeshot", 876, 286, "One Shot")
    L.key("smpkey", 976, 286, "Key Track")
    L.text(1050, 214, "the loop is left when the key comes up", 13, INK_DIM, "lm")
    L.text(1036, 300, "One Shot: plays to the end|Key Track off: every key plays the root", 13, INK_DIM, "lm")
    L.section(644, 394, 1270, 620, "WHERE SAMPLES COME FROM", dark=True)
    L.note(668, 444, ["1 - 16: built in (clean on purpose; the Machine adds the character)",
                      "then: every WAV in \"Grit Samples\" at the top of a drive",
                      "         (save a sample there from the MPC, press Rescan)",
                      "and: what you record on the INPUT page (kept as Rec 001...)",
                      "Loop Start counts from Start; X-Fade smooths the loop point."], 15)


MACHINE_NOTES = [("Clean", "the file as it is, 4-point interpolation"),
                 ("Mirage", "8 bit, 29.4 kHz, no interpolation (ES5503)"),
                 ("EPS", "13 bit, 31.3 kHz, linear interpolation"),
                 ("EPS-16+", "16 bit, 29.8 kHz, linear interpolation"),
                 ("ASR-10", "16 bit at 44.1 kHz, replayed at 29.8 kHz"),
                 ("S612", "12 bit, 32 kHz, variable clock per voice"),
                 ("S950", "12 bit, 40 kHz, variable clock per voice"),
                 ("MPC60", "12 bit + pre-emphasis, 40 kHz, nearest sample"),
                 ("MPC3000", "16 bit, 44.1 kHz, sinc interpolation"),
                 ("SP-1200", "12 bit, 26.04 kHz, drop-sample, 7-bit pitch steps"),
                 ("TX16W", "12 bit, 33.3 kHz, hold lengths on a 400 kHz grid"),
                 ("FZ-1", "16 bit, 36 kHz, interpolation in eighths"),
                 ("S-10", "12 bit, 30 kHz, 13.7 kHz output filter"),
                 ("SP-303", "16 bit, 44.1 kHz")]


def lay_edit(L):
    g = L.pg["groups"]
    L.section(10, 8, 1270, 250, None, dark=True)
    L.wave(80, 18 + (180 - WAVE_H) // 2, WAVE_W, WAVE_H)   # centred where the 180 px window was
    L.text(44, 108, "WAVE", 13, PAPER_DIM, "mm")
    L.lcd("sample", 80, 210, 330, 32, 22)
    L.lcd("edinfo", 424, 210, 340, 32, 22)
    L.lcd("status", 778, 210, 422, 32, 22)
    L.section(10, 258, 636, 440, "SELECTION")
    L.row(g[0][1], 340, LX + 40)
    L.section(10, 448, 636, 620, "FADE / GAIN")
    L.row(g[1][1], 528, LX + 40)
    L.key("edzero", LX + 40 + 2 * PITCH + 50, 506, "Zero Snap")
    L.text(LX + 40 + 2 * PITCH + 110, 528, "cuts land on|zero crossings", 13, INK_DIM, "lm")
    L.section(644, 258, 1270, 620, "EDIT (START .. END IS THE SELECTION)")
    for i, (pid, t) in enumerate((("edtrim", "Trim"), ("edcut", "Cut"), ("edsil", "Silence"), ("edrev", "Reverse"), ("ednorm", "Normalize"))):
        L.key(pid, 716 + i * 118, 306, t)
    for i, (pid, t) in enumerate((("edfin", "Fade In"), ("edfout", "Fade Out"), ("edgainap", "Apply Gain"))):
        L.key(pid, 716 + i * 118, 406, t)
    L.key("edundo", 716 + 4 * 118, 406, "Undo")
    L.text(668, 506, "Trim keeps the selection, Cut removes it, Normalize is the whole sample.|"
                     "Your file is never changed: an edit is kept as \"<name> E1\" in Grit Samples|"
                     "(recordings are edited in place). Undo takes back the last edit.|"
                     "Dark = inside the selection, red = loop start. Zoom follows the marker you moved last.", 14, INK_DIM, "lm")


def lay_load(L):
    g = L.pg["groups"]
    L.section(10, 8, 830, 620, None, dark=True)
    L.text(34, 30, "FOLDER", 13, PAPER_DIM, "lm")
    L.lcd("brpath", 30, 44, 780, 40, 22)
    for k in range(1, spec.BROWSE_LINES + 1):
        L.bline(k, 30, 100 + (k - 1) * 73, 780, 64, 30)
    L.section(838, 8, 1270, 250, "BROWSE")
    L.knob(g[0][1][0], 930, 110, value=False)
    L.key("brup", 1070, 62, "Up")
    L.key("brdown", 1070, 160, "Down")
    L.key("brback", 1190, 62, "Back")
    L.key("bropen", 1190, 160, "Open / Load")
    L.section(838, 258, 1270, 420, "LOADED")
    L.lcd("sample", 860, 304, 388, 44, 24)
    L.lcd("status", 860, 364, 388, 38, 22)
    L.section(838, 428, 1270, 620, "HOW", dark=True)
    L.note(858, 474, ["Touch a line to move to it. Touch the middle line",
                      "(or Open / Load) to open a folder or load a WAV.",
                      "A loaded file is copied into \"Grit Samples\" the way",
                      "Grit holds it: mono, 16 bit, at most 23.8 s.",
                      "WAV only. To sample live audio: SAMPLE > INPUT."], 15)


def lay_machine(L):
    g = L.pg["groups"]
    sample_bar(L)
    L.section(10, 158, 500, 386, "MACHINE")
    L.row(g[0][1], 242, LX + 36, pitch=140)
    L.section(10, 394, 500, 620, "ROUTING")
    L.text(36, 448, "Through the converter", 16, INK, "lm")
    L.keys("mroute", 290, 426, 110, ["Sample", "All Engines"])
    L.text(36, 540, "Fixed output filter", 16, INK, "lm")
    L.key("mout", 290, 518, "Output Filter")
    L.text(360, 540, "(SP-1200, MPC60, S-10)", 13, INK_DIM, "lm")
    L.section(508, 158, 1270, 620, "WHAT EACH MACHINE DOES TO A SAMPLE", dark=True)
    L.art("table", 532, 206, MACHINE_NOTES, 28)
    L.text(532, 604, "In brackets: the machine's own. Rate only goes down from there (aliasing included); Bits goes both ways.", 14, PAPER_DIM, "lm")


def lay_input(L):
    g = L.pg["groups"]
    sample_bar(L)
    L.section(10, 158, 540, 386, "INPUT (FROM GRIT IN)")
    L.row(g[0][1], 242, LX + 20, pitch=132)
    L.text(446, 214, "Route", 15, INK, "mm")
    L.keys("inroute", 400, 232, 92)
    L.section(10, 394, 540, 620, "RECORD")
    L.key("rec", 110, 446, "Record")
    L.text(190, 462, "press, play, press again", 15, INK_DIM, "lm")
    L.text(36, 540, "With a Threshold it waits for sound. The recording becomes|the sample and is saved in \"Grit Samples\" as Rec 001...", 14, INK_DIM, "lm")
    L.section(548, 158, 1270, 620, "HOW TO GET SOUND IN", dark=True)
    L.note(570, 208, ["An MPC instrument has no audio input, so Grit listens through a small",
                      "insert effect of its own:",
                      "",
                      "1  Put the effect \"Grit In\" on the track you want to hear: an audio track",
                      "    with input monitoring on (microphone, turntable, synth), or any other.",
                      "2  Voices: hold keys and the input plays through the resonator, the filter",
                      "    and the envelopes like any other source.",
                      "    Direct: the input goes straight into drive / crusher / lossy / vinyl.",
                      "3  Record: makes a sample of it (mono, up to 23 s), played by the Machine.",
                      "",
                      "Turn Thru off on Grit In if the track should only be heard through Grit."], 16)


def lay_oscwave(L):
    g = L.pg["groups"]
    L.section(10, 8, 1270, 310, "OSCILLATOR")
    L.text(40, 66, "Wave", 16, INK, "lm")
    L.keys("oscwave", 130, 48, 96)
    L.row(g[0][1], 190, LX + 40)
    L.knob(g[1][1][0], LX + 40 + 4 * PITCH + 60, 190)
    L.text(820, 150, "Shape:  Saw - a second, detuned saw|Square - pulse width|Triangle - folds over|Sine - feeds back into itself|Noise - lowers its clock (pitched)", 14, INK_DIM, "lm")
    L.section(10, 318, 1270, 620, "WAVETABLE")
    L.menu("wttable", 170, 382, 260, "Table")
    L.row(g[2][1], 504, LX + 40)
    L.text(690, 420, "16 frames per table; Position moves through them (try a mod slot:|Mod Env or LFO > Wave Position).", 14, INK_DIM, "lm")
    L.text(690, 500, "\"Sample Scan\" builds the table from the loaded sample: sixteen|places between Start and End, read at the Root Key's pitch.", 14, INK_DIM, "lm")


def lay_morph(L):
    g = L.pg["groups"]
    L.section(10, 8, 636, 310, "MORPH: SAMPLE > PARTNER")
    L.text(40, 66, "Mode", 16, INK, "lm")
    L.keys("mphmode", 130, 48, 96)
    L.row(g[0][1], 190, LX + 40, labels=["Morph", "Sample Level", "Osc Shape", "Wave Position"])
    L.section(10, 318, 636, 620, "PARTNER")
    L.text(40, 376, "With", 16, INK, "lm")
    L.keys("mphsrc", 150, 358, 120)
    L.text(340, 372, "its wave / table is chosen|on OSC+WAVE", 13, INK_DIM, "lm")
    L.row(g[1][1], 504, LX + 40, labels=["Osc Coarse", "Osc Fine", "Wave Coarse", "Wave Fine"])
    L.section(644, 8, 1270, 620, "HOW THE TWO BECOME ONE", dark=True)
    L.note(668, 60, ["Morph 0 is the sample, 100 is the partner: the oscillator or",
                     "the wavetable. Sample Level is the level of the result; the",
                     "partner's own Level (OSC+WAVE) can stay at 0.",
                     "",
                     "Mix           a crossfade: both are heard side by side",
                     "Splice       every cycle of the partner is cut in two: one part",
                     "                  its own wave, the rest the sample's. The sample",
                     "                  takes on the partner's pitch and edge",
                     "Spectral   a new spectrum made from both: the partner's",
                     "                  harmonics shaped by the sample, moving the way",
                     "                  the sample moves. Half way it is neither one nor",
                     "                  the other. The voice is 12 ms late in this mode",
                     "                  and it costs the most CPU",
                     "",
                     "Morph is a mod destination (MOD > MODS): Mod Env, Velocity",
                     "or an LFO > Morph. Without a loop the sample ends and only",
                     "the partner's share is left."], 16)


def lay_additive(L):
    g = L.pg["groups"]
    L.section(10, 8, 636, 310, "ADDITIVE - SPECTRUM")
    L.menu("addspec", 170, 72, 260, "Spectrum")
    L.row(g[0][1], 190, LX + 40)
    L.section(10, 318, 636, 620, "PARTIALS")
    L.row(g[1][1], 440, LX + 40)
    L.section(644, 8, 1270, 620, "UP TO 32 SINE PARTIALS", dark=True)
    L.note(668, 60, ["Spectrum     where the partials start: classic shapes, or",
                     "                    \"From Sample\": the harmonics found in the loaded",
                     "                    sample at its Root Key (a little after Start)",
                     "Partials       how many are sounding (fewer = lighter on the CPU)",
                     "Tilt              darker / brighter",
                     "Odd / Even  towards odd partials only (hollow) or even only",
                     "Stretch        pulls the partials off the harmonic series:",
                     "                    up for bells and bars, down for squeezed tones",
                     "Partial Decay  upper partials die away first, like a plucked",
                     "                    or struck sound",
                     "",
                     "Tilt and Stretch are mod destinations (MOD > MODS)."], 16)


def lay_resonator(L):
    g = L.pg["groups"]
    L.section(10, 8, 636, 310, "RESONATOR")
    L.text(40, 66, "Model", 16, INK, "lm")
    L.keys("resmodel", 150, 48, 100)
    L.key("reskey", 420, 48, "Key Track")
    L.row(g[0][1], 190, LX + 40)
    L.section(10, 318, 636, 620, "DECAY")
    L.knob(g[1][1][0], LX + 40, 440)
    L.text(250, 430, "how long it rings", 14, INK_DIM, "lm")
    L.section(644, 8, 1270, 620, "WHAT IT IS", dark=True)
    L.note(668, 60, ["Everything the voice plays (sample, oscillators, the live input)",
                     "strikes a tuned body before it reaches the filter.",
                     "",
                     "String    a plucked-string loop. Structure moves the pickup",
                     "               along the string, Brightness opens the string.",
                     "Modal     ten resonances. Structure stretches them from a",
                     "               harmonic series (0.25) towards bars and bells;",
                     "               Brightness lets the upper ones ring as long.",
                     "",
                     "Mix at 100 leaves only the resonator. Short, noisy samples make",
                     "the best strikers: try Hat or Kick with Key Track off on the",
                     "SAMPLE page, so the striker stays the same on every key.",
                     "Key Track here: off = the body keeps one pitch (Tune)."], 16)


FILTER_NOTES = [("Mirage", "CEM3328 4-pole, smooth, bass thins as Q rises"),
                ("SP-1200", "SSM2044 4-pole; Resonance up to oscillation"),
                ("S950 / S612", "MF6 6-pole 36 dB, cutoff moves in clock steps"),
                ("MPC3000", "digital 2-pole, 16 resonance steps"),
                ("ASR / EPS", "4 one-pole stages, no Q: Resonance moves F2"),
                ("TX16W", "32-tap FIR tables, weak and stepped"),
                ("FZ-1", "switched-capacitor 2-pole, Q to 10.9"),
                ("S-10", "its offline digital filter, back to 12 bit"),
                ("SP-303", "Filter + Drive: 4-pole after an overdrive")]


def lay_filter(L):
    g = L.pg["groups"]
    X0 = 86
    L.section(10, 8, 560, 212, "FILTER")
    L.row(g[0][1], 92, X0)
    L.section(10, 220, 560, 416, "FILTER ENVELOPE")
    L.row(g[1][1], 300, X0)
    L.section(10, 424, 560, 620, "TRACKING")
    L.row(g[2][1], 504, X0)
    L.section(568, 8, 1270, 212, "MODEL")
    L.menu("ftype", 720, 72, 250, "Type")
    L.keys("fmode", 940, 68, 104)
    L.text(600, 150, "Every model has all three modes; on a sampler that only had a|low-pass, band-pass and high-pass come from the same circuit.", 14, INK_DIM, "lm")
    L.section(568, 220, 1270, 620, "THE MODELS", dark=True)
    L.art("table", 592, 266, FILTER_NOTES, 38)


def lay_amp(L):
    g = L.pg["groups"]
    L.section(10, 8, 636, 310, "AMP ENVELOPE")
    L.row(g[0][1], 150, LX + 40)
    L.art("adsr", LX, 236, 4 * PITCH - 20, 50)
    L.section(10, 318, 636, 620, "LEVEL / STEREO")
    L.row(g[1][1], 440, LX + 40)
    L.section(644, 8, 1270, 620, "NOTES", dark=True)
    L.note(668, 60, ["Velocity     how much key velocity changes the level",
                     "Spread      places the voices left and right of Pan",
                     "",
                     "A sample without a loop ends on its own; the voice is then",
                     "free again. With One Shot (SAMPLE page) it ignores the key",
                     "coming up.",
                     "",
                     "Polyphony, Glide, Voice Mode: MAIN > SETUP."], 16)


def lay_lfoenv(L):
    g = L.pg["groups"]
    L.section(10, 8, 1270, 310, "LFO 1 / LFO 2")
    L.row(g[0][1], 190, LX + 40)
    L.menu("l1shape", LX + 40 + PITCH // 2, 70, 220, "LFO 1 Shape")
    L.menu("l2shape", LX + 40 + 2 * PITCH + PITCH // 2, 70, 220, "LFO 2 Shape")
    L.key("l1sync", 700, 60, "LFO 1 Key Sync")
    L.key("l2sync", 840, 60, "LFO 2 Key Sync")
    L.text(660, 170, "Key Sync: the LFO starts again with every key (otherwise all|voices share one). Fade brings it in after the key.|The mod wheel adds vibrato through mod slot 1 (LFO 1 x Wheel).", 14, INK_DIM, "lm")
    L.section(10, 318, 636, 620, "MOD ENVELOPE")
    L.row(g[1][1], 440, LX + 40)
    L.art("adsr", LX, 530, 4 * PITCH - 20, 50)
    L.section(644, 318, 1270, 620, "USING THEM", dark=True)
    L.note(668, 368, ["LFOs and the Mod Envelope do nothing until a mod slot",
                      "sends them somewhere: MOD > MODS 1-4 / 5-8.",
                      "",
                      "Sources: LFO 1, LFO 2, LFO 1 x Wheel, Mod Env, Filter Env,",
                      "Amp Env, Velocity, Key, Mod Wheel, Aftertouch, Pitch Bend,",
                      "Random (per note), Input Level (follows Grit In)."], 16)


def lay_mods(L):
    g = L.pg["groups"]
    first = L.pg["first"]
    xs0 = 420
    pitch = 230
    L.section(10, 8, 220, 620, "MOD SLOTS %d-%d" % (first, first + 3), dark=True)
    L.note(26, 62, ["each column is one", "route: a source, a", "destination and an", "amount (-100..+100)", "",
                    "Pitch amounts are", "fine near zero:", "+12 is a vibrato,", "+50 an octave", "",
                    "Cutoff: 100 = eight", "octaves", "",
                    "Crush Rate, Lossy", "Loss and Drive act", "on the whole", "instrument (from the", "newest note)"], 15)
    for r, (name, ids) in enumerate(g):
        y0 = 8 + r * 204
        L.section(228, y0, 1270, y0 + 196, name.upper())
        for c, pid in enumerate(ids):
            L.knob(pid, xs0 + c * pitch, y0 + 84, cw=200)
            if r == 0:
                L.text(xs0 + c * pitch, y0 + 22, "MOD %d" % (first + c), 15, L.accent, "mm")


def lay_crush(L):
    g = L.pg["groups"]
    L.section(10, 8, 1270, 310, "DRIVE")
    L.text(40, 66, "Type", 16, INK, "lm")
    L.keys("drvtype", 130, 48, 96)
    L.row(g[0][1], 190, LX + 40)
    L.text(420, 180, "Tape: soft, even.  Tube: lopsided, warm.  Clip: a hard ceiling (an overloaded input).|Fold: the wave turns over on itself.  Drive at 0 takes the stage out of the path.", 14, INK_DIM, "lm")
    L.section(10, 318, 1270, 620, "CRUSHER")
    L.row(g[1][1], 440, LX + 40)
    L.text(640, 430, "Bits and Rate after the voices, with nothing to hide the aliasing.|Jitter makes each hold a little longer or shorter (a clock that is not steady).|The Machine (SAMPLE > MACHINE) is the authentic way to lower rate and bits;|this one is the blunt instrument.", 14, INK_DIM, "lm")


def lay_lossy(L):
    g = L.pg["groups"]
    L.section(10, 8, 636, 310, "LOSSY")
    L.row(g[0][1], 150, LX + 40)
    L.text(40, 268, "Loss: how much is thrown away.  Speed: frame length.  Global: how much lossy.", 14, INK_DIM, "lm")
    L.section(10, 318, 636, 620, "FILTER / GATE / VERB")
    L.row(g[1][1], 440, LX + 40)
    L.text(40, 564, "Freq + Filter: a band-pass (Filter at 0 = none).  Verb sits before the loss.", 14, INK_DIM, "lm")
    L.section(644, 8, 1270, 620, "MODES")
    for r, (pid, name, hint) in enumerate((("lsmode", "Loss mode", "Inverse keeps what Standard throws away"),
                                            ("lspkt", "Packets", "dropouts (Loss) or smeared repeats"),
                                            ("lsslope", "Filter slope", "6 = tone knob, 96 = emphasised edges"),
                                            ("lsfreeze", "Freeze", "holds the spectrum; Slushy keeps listening"))):
        y = 52 + r * 142
        L.text(668, y, name, 16, INK, "lm")
        L.text(668, y + 106, hint, 14, INK_DIM, "lm")
        L.keys(pid, 860, y + 24, 128)


def lay_vinyl(L):
    g = L.pg["groups"]
    L.section(10, 8, 636, 310, "VINYL SIM")
    L.row(g[0][1], 150, LX + 40)
    L.section(10, 318, 636, 620, "IN THE GROOVE")
    L.art("record", 323, 470, 120)
    L.section(644, 8, 1270, 620, "AFTER THE SP-303'S VINYL SIM", dark=True)
    L.note(668, 60, ["Comp        a fast, heavy compressor that pumps, with a little",
                     "                 presence and a rolled-off top: the sound of the",
                     "                 effect that name comes from",
                     "Noise        hiss and crackle (it is there with no note playing)",
                     "Wow          slow pitch drift at the speed of a 33 1/3 record",
                     "Flutter     the fast, small kind",
                     "",
                     "Nobody has published measurements of the original, so these",
                     "are the usual estimates rather than a clone.",
                     "",
                     "Order of the chain: machine output filter > Drive > Crusher >",
                     "Verb > Lossy > Vinyl Sim > Width > Volume."], 16)


LAYOUTS = {"main": lay_main, "setup": lay_setup, "sample": lay_sample, "edit": lay_edit, "load": lay_load,
           "machine": lay_machine, "input": lay_input,
           "oscwave": lay_oscwave, "morph": lay_morph, "additive": lay_additive, "resonator": lay_resonator, "filter": lay_filter,
           "amp": lay_amp, "lfoenv": lay_lfoenv, "mods": lay_mods, "crush": lay_crush, "lossy": lay_lossy,
           "vinyl": lay_vinyl}


def page_layout(pg):
    """Lay a page out; return (Lay, Q-Link rectangles). Checks the layout rules."""
    L = Lay(pg)
    LAYOUTS[pg["lay"]](L)
    touch = [wd for wd in L.w if wd["kind"] in ("knob", "key", "menu", "wave", "bline")]
    rects = []
    for g, (gname, ids) in enumerate(pg["groups"]):
        cells = []
        for pid in ids:
            hit = [wd for wd in touch if wd["param"] == pid and wd.get("qlink")]
            assert len(hit) == 1, "%s: %s is not placed exactly once as a Q-Link control" % (pg["tab"], pid)
            cells.append(hit[0])
        assert len({c["cy"] for c in cells}) == 1, "%s: group %s is not in line" % (pg["tab"], gname)
        order = [bounds(c)[0] for c in cells]
        assert order == sorted(order), "%s: group %s is out of order" % (pg["tab"], gname)
        bs = [bounds(c) for c in cells]
        x0, y0 = min(b[0] for b in bs) - 5, min(b[1] for b in bs) - 12
        x1, y1 = max(b[0] + b[2] for b in bs) + 5, max(b[1] + b[3] for b in bs) + 5
        rects.append((x0, y0, x1 - x0, y1 - y0))
        for wd in touch:
            if wd in cells:
                continue
            bx, by, bw, bh = bounds(wd)
            assert bx >= x1 or bx + bw <= x0 or by >= y1 or by + bh <= y0, \
                "%s: the %s frame cuts %s %s" % (pg["tab"], gname, wd["kind"], wd["param"])
    allw = touch + [wd for wd in L.w if wd["kind"] == "lcd"]
    for i, a in enumerate(allw):
        ax, ay, aw, ah = bounds(a)
        assert ax >= 0 and ay >= 0 and ax + aw <= W and ay + ah <= HT, "%s: %s %s is off the page" % (pg["tab"], a["kind"], a["param"])
        for b in allw[i + 1:]:
            bx, by, bw, bh = bounds(b)
            assert ax >= bx + bw or bx >= ax + aw or ay >= by + bh or by >= ay + ah, \
                "%s: %s %s overlaps %s %s" % (pg["tab"], a["kind"], a["param"], b["kind"], b["param"])
    return L, ["%d %d %d %d" % r for r in rects]


# ------------------------------------------------------------------------------------------------------------------
# images
# ------------------------------------------------------------------------------------------------------------------
def knob_strip(size, enc, frames=128):
    """A grey sampler knob from above: dark skirt, lighter flat cap, a white line (pots) or a white dot (selectors)."""
    big = size * SS
    c, cy, R = big / 2.0, big * 0.47, big * 0.455
    base = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    sh = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([c - R + big * 0.04, cy - R + big * 0.10, c + R + big * 0.04, cy + R + big * 0.10], fill=(20, 18, 10, 170))
    base = Image.alpha_composite(base, sh.filter(ImageFilter.GaussianBlur(big * 0.04)))
    d = ImageDraw.Draw(base)
    for i in range(40):                                      # skirt: dark, lighter towards the top edge
        t = i / 39.0
        r = R * (1 - 0.14 * t)
        d.ellipse([c - r, cy - r, c + r, cy + r], fill=rgba(mix((70, 71, 76), (26, 27, 30), t)))
    d.ellipse([c - R, cy - R, c + R, cy + R], outline=(12, 12, 14, 255), width=SS)
    # grip lines round the skirt
    for i in range(36):
        a = math.radians(i * 10)
        d.line([(c + math.cos(a) * R * 0.86, cy + math.sin(a) * R * 0.86), (c + math.cos(a) * R * 0.98, cy + math.sin(a) * R * 0.98)],
               fill=(14, 14, 16, 150), width=max(1, SS // 2))
    rc = R * 0.74
    cap = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    cd = ImageDraw.Draw(cap)
    for i in range(36):                                      # cap: flat grey with a soft sheen from the upper left
        t = i / 35.0
        r = rc * (1.0 - 0.7 * t)
        ox, oy = -rc * 0.22 * t, -rc * 0.30 * t
        cd.ellipse([c + ox - r, cy + oy - r, c + ox + r, cy + oy + r], fill=rgba(mix((96, 97, 102), (150, 151, 156), t ** 1.4)))
    mask = Image.new("L", (big, big), 0)
    ImageDraw.Draw(mask).ellipse([c - rc, cy - rc, c + rc, cy + rc], fill=255)
    base.paste(cap, (0, 0), mask)
    ImageDraw.Draw(base).ellipse([c - rc, cy - rc, c + rc, cy + rc], outline=(30, 30, 34, 255), width=max(1, SS // 2))
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    for fi in range(frames):
        ang = math.radians(-90 - 150 + 300 * fi / (frames - 1.0))
        im = base.copy()
        dd = ImageDraw.Draw(im)
        if enc:
            px_, py_ = c + math.cos(ang) * rc * 0.66, cy + math.sin(ang) * rc * 0.66
            rr = big * 0.05
            dd.ellipse([px_ - rr, py_ - rr, px_ + rr, py_ + rr], fill=(250, 250, 244, 255), outline=(20, 20, 24, 200), width=max(1, SS // 2))
        else:
            p0 = (c + math.cos(ang) * rc * 0.10, cy + math.sin(ang) * rc * 0.10)
            p1 = (c + math.cos(ang) * R * 0.96, cy + math.sin(ang) * R * 0.96)
            dd.line([p0, p1], fill=(0, 0, 0, 140), width=int(big * 0.10))
            dd.line([p0, p1], fill=(250, 250, 244, 255), width=int(big * 0.062))
        strip.paste(im.resize((size, size), Image.LANCZOS), (0, fi * size))
    return strip


def key_img(on):
    """A grey rubber key with an LED window along its top edge."""
    iw, ih = KEY
    big = Image.new("RGBA", (iw * SS, ih * SS), (0, 0, 0, 0))
    bw, bh = 64 * SS, 34 * SS
    bx, by = (iw * SS - bw) // 2, (ih * SS - bh) // 2
    sh = Image.new("RGBA", big.size, (0, 0, 0, 0))
    ImageDraw.Draw(sh).rounded_rectangle([bx + SS, by + 3 * SS, bx + bw + SS, by + bh + 4 * SS], radius=6 * SS, fill=(20, 18, 10, 190))
    big = Image.alpha_composite(big, sh.filter(ImageFilter.GaussianBlur(2.0 * SS)))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([bx, by, bx + bw, by + bh], radius=6 * SS, fill=(22, 22, 26, 255))
    for i in range(18):                                      # cap, slightly dished
        t = i / 17.0
        ins = 2 * SS + i * SS * 0.5
        d.rounded_rectangle([bx + ins, by + ins, bx + bw - ins, by + bh - ins - SS * (1 - t)], radius=max(SS, 5 * SS - i * SS // 4),
                            fill=rgba(mix((92, 93, 100), (128, 129, 136), t)))
    lx0, ly0, lx1, ly1 = bx + bw * 0.32, by + bh * 0.20, bx + bw * 0.68, by + bh * 0.40
    if on:
        gl = Image.new("RGBA", big.size, (0, 0, 0, 0))
        ImageDraw.Draw(gl).rounded_rectangle([lx0 - 5 * SS, ly0 - 5 * SS, lx1 + 5 * SS, ly1 + 5 * SS], radius=5 * SS, fill=rgba(LED_ON, 170))
        big = Image.alpha_composite(big, gl.filter(ImageFilter.GaussianBlur(3.5 * SS)))
        d = ImageDraw.Draw(big)
        d.rounded_rectangle([lx0, ly0, lx1, ly1], radius=2 * SS, fill=(255, 96, 70, 255), outline=(120, 10, 0, 255), width=max(1, SS // 2))
        d.rounded_rectangle([lx0 + 3 * SS, ly0 + SS, lx1 - 3 * SS, ly0 + 2.5 * SS], radius=SS, fill=(255, 220, 206, 230))
    else:
        d.rounded_rectangle([lx0, ly0, lx1, ly1], radius=2 * SS, fill=(74, 22, 20, 255), outline=(30, 10, 10, 255), width=max(1, SS // 2))
    return big.resize((iw, ih), Image.LANCZOS)


WAVE_INK = [LCD_TEXT, (116, 134, 104), (196, 44, 30)]         # inside the selection, outside it, loop start


def wave_frame(colw, h, value):
    """One column of the waveform for a display value: a bar about the centre line."""
    lv, shade = value % spec.WAVE_LEVELS, value // spec.WAVE_LEVELS
    im = Image.new("RGBA", (colw, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    half = 1 + int(round(lv / float(spec.WAVE_LEVELS - 1) * (h // 2 - 3)))
    if shade == 2:
        d.rectangle([colw // 2 - 1, 0, colw // 2, h - 1], fill=rgba(WAVE_INK[2], 210))
    d.rectangle([0, h // 2 - half, colw - 2, h // 2 + half - 1], fill=rgba(WAVE_INK[shade]))
    return im


def wave_strip(colw, h):
    frames = 3 * spec.WAVE_LEVELS
    strip = Image.new("RGBA", (colw, h * frames), (0, 0, 0, 0))
    for f in range(frames):
        strip.paste(wave_frame(colw, h, f), (0, f * h))
    return strip


def wave_window(w, h):
    """The flat LCD the columns are drawn on, with a centre line."""
    im = rounded(w + 12, h + 12, 6, outline=(16, 16, 18), ow=1, grad=((28, 28, 32), (20, 20, 24)))
    ImageDraw.Draw(im).rectangle([6, 6, w + 5, h + 5], fill=rgba(LCD_HI))
    ov = Image.new("RGBA", im.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(ov)
    d.line([(6, 6 + h // 2), (w + 5, 6 + h // 2)], fill=rgba(LCD_TEXT, 70), width=1)
    for q in (1, 2, 3):
        d.line([(6 + w * q // 4, 6), (6 + w * q // 4, h + 5)], fill=rgba(LCD_TEXT, 26), width=1)
    d.line([(7, 7), (w + 4, 7)], fill=(0, 0, 0, 46), width=2)
    return Image.alpha_composite(im, ov)


# Pick-lists. The MPC's own MenuOverlay opens with empty rows for a third-party plugin (seen on MPC OS 3.10.1.12 with
# replacementStrings written as documented), so every menu is drawn here: touching the menu window sets "Open List"
# to that menu's number, and while it has that number the page shows, on top of everything else,
#   a dimming layer over the whole page (touch it: Open List = 0, the list closes),
#   the list panel with the names baked in, one radio Button per name on the menu's own parameter,
#   and a Close key.
# The plugin sets Open List back to 0 as soon as the menu's parameter changes.
LIST_CELL, LIST_GAP, LIST_HEAD, LIST_PAD = (270, 52), 8, 60, 16


def list_geom(pid):
    n = len(spec.PARAMS[P[pid]]["choices"])
    cols = 1 if n <= 5 else 2
    rows = (n + cols - 1) // cols
    cw, chh = LIST_CELL
    pw = 2 * LIST_PAD + cols * cw + (cols - 1) * LIST_GAP
    ph = LIST_HEAD + rows * chh + (rows - 1) * LIST_GAP + LIST_PAD
    px, py = (W - pw) // 2, (HT - ph) // 2
    cells = [(px + LIST_PAD + (j // rows) * (cw + LIST_GAP), py + LIST_HEAD + (j % rows) * (chh + LIST_GAP)) for j in range(n)]
    assert ph <= HT - 8 and pw <= W - 8, pid
    return dict(px=px, py=py, pw=pw, ph=ph, cells=cells, close=(px + pw - LIST_PAD - KEY[0], py + 8))


def list_panel(pid):
    """The panel of one pick-list: title, the names in their cells, the caption of the Close key."""
    g = list_geom(pid)
    p = spec.PARAMS[P[pid]]
    im = rounded(g["pw"], g["ph"], 12, outline=(8, 8, 10), ow=2, grad=((62, 63, 70), (44, 45, 51)))
    ImageDraw.Draw(im).rectangle([LIST_PAD, 20, LIST_PAD + 6, 40], fill=rgba(ACCENT["MAIN"]))
    label(im, (LIST_PAD + 18, 30), p["name"].upper(), 20, PAPER, "lm")
    label(im, (g["close"][0] - g["px"] - 8, 30), "Close", 15, PAPER_DIM, "rm")
    cw, chh = LIST_CELL
    for j, name in enumerate(p["choices"]):
        x, y = g["cells"][j][0] - g["px"], g["cells"][j][1] - g["py"]
        im.alpha_composite(rounded(cw, chh, 7, outline=(20, 20, 24), ow=1, grad=((30, 31, 36), (24, 25, 29))), (x, y))
        label(im, (x + 20, y + chh // 2 - 1), name, 24, PAPER, "lm")
    return im


def opt_img(on):
    """What lies over a name in a pick-list: nothing, or the frame round the current choice."""
    cw, chh = LIST_CELL
    if not on:
        return Image.new("RGBA", (cw, chh), (0, 0, 0, 0))
    big = Image.new("RGBA", (cw * SS, chh * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([SS, SS, cw * SS - SS - 1, chh * SS - SS - 1], radius=7 * SS, fill=rgba(ACCENT["MAIN"], 54),
                        outline=rgba((255, 150, 70)), width=3 * SS)
    d.rounded_rectangle([(cw - 30) * SS, (chh // 2 - 5) * SS, (cw - 14) * SS, (chh // 2 + 5) * SS], radius=3 * SS, fill=(255, 96, 70, 255),
                        outline=(120, 10, 0, 255), width=max(1, SS // 2))
    return big.resize((cw, chh), Image.LANCZOS)


def pick_img(w, h, on):
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    if on:
        ImageDraw.Draw(im).rectangle([0, 0, w - 1, h - 1], fill=(0, 0, 0, 70))
    return im


def rounded(w, h, radius, outline=None, ow=1, grad=None):
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    g = Image.new("RGB", (1, h * SS))
    for y in range(h * SS):
        g.putpixel((0, y), mix(grad[0], grad[1], y / max(1, h * SS - 1)))
    g = g.resize((w * SS, h * SS)).convert("RGBA")
    m = Image.new("L", (w * SS, h * SS), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=radius * SS, fill=255)
    big.paste(g, (0, 0), m)
    if outline:
        ImageDraw.Draw(big).rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=radius * SS, outline=rgba(outline), width=ow * SS)
    return big.resize((w, h), Image.LANCZOS)


def lcd_window(w, h, arrow=False):
    im = rounded(w + 8, h + 8, 6, outline=(16, 16, 18), ow=1, grad=((28, 28, 32), (20, 20, 24)))
    g = Image.new("RGB", (1, h))
    for yy in range(h):
        t = yy / max(1.0, h - 1.0)
        g.putpixel((0, yy), mix(LCD_HI, LCD_BG, abs(t - 0.35) * 1.4))
    im.paste(g.resize((w, h)).convert("RGBA"), (4, 4))
    # Shading goes on a layer of its own and is composited: drawing a translucent colour straight onto an RGBA image
    # REPLACES the pixels (0.2.0 had see-through scan lines that way, and the text on them could not be read).
    ov = Image.new("RGBA", im.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(ov)
    d.line([(5, 5), (w + 2, 5)], fill=(0, 0, 0, 46), width=2)                      # shadow of the bezel
    if arrow:
        d.polygon([(w - 16, h // 2 - 3), (w - 4, h // 2 - 3), (w - 10, h // 2 + 5)], fill=rgba(LCD_TEXT, 200))
    im = Image.alpha_composite(im, ov)
    ImageDraw.Draw(im).rectangle([4, 4, w + 3, h + 3], outline=(60, 70, 54, 255), width=1)
    return im


# ------------------------------------------------------------------------------------------------------------------
# backgrounds
# ------------------------------------------------------------------------------------------------------------------
_BASE = []
ASSET_CACHE = {}


def panel_base():
    """Bone-coloured painted steel with speckle, a few scuffs and darker edges."""
    if not _BASE:
        rnd = random.Random(1987)
        im = Image.new("RGB", (W, HT))
        px = im.load()
        for y in range(HT):
            c = mix(PANEL_TOP, PANEL_BOT, y / (HT - 1.0))
            for x in range(W):
                n = rnd.randint(-3, 3)
                k = 0.94 + 0.06 * min(x, W - 1 - x, y * 3, (HT - 1 - y) * 3, 90) / 90.0
                px[x, y] = (int(c[0] * k) + n, int(c[1] * k) + n, int(c[2] * k) + n)
        im = im.convert("RGBA")
        wear = Image.new("RGBA", (W, HT), (0, 0, 0, 0))
        d = ImageDraw.Draw(wear)
        for _ in range(26):                                  # hairline scratches
            x, y = rnd.randint(0, W), rnd.randint(0, HT)
            a = rnd.uniform(-0.5, 0.5)
            ln = rnd.randint(30, 220)
            d.line([(x, y), (x + math.cos(a) * ln, y + math.sin(a) * ln)], fill=(255, 255, 250, rnd.randint(14, 34)) if rnd.random() < 0.6 else (40, 36, 30, rnd.randint(10, 26)), width=1)
        for _ in range(14):                                  # soft smudges
            x, y, r = rnd.randint(0, W), rnd.randint(0, HT), rnd.randint(30, 110)
            d.ellipse([x - r, y - r * 0.5, x + r, y + r * 0.5], fill=(70, 62, 44, rnd.randint(4, 10)))
        im = Image.alpha_composite(im, wear.filter(ImageFilter.GaussianBlur(0.6)))
        _BASE.append(im)
    return _BASE[0].copy()


def section_img(im, x0, y0, x1, y1, dark, title, accent):
    w, h = x1 - x0, y1 - y0
    if dark:
        sec = rounded(w, h, 10, outline=(18, 18, 20), ow=2, grad=(DARK_TOP, DARK_BOT))
        im.alpha_composite(sec, (x0, y0))
        if title:
            ImageDraw.Draw(im, "RGBA").rectangle([x0 + 14, y0 + 14, x0 + 20, y0 + 30], fill=rgba(accent if accent != ACCENT["GRIT"] else (222, 96, 30)))
            label(im, (x0 + 30, y0 + 22), title, 15, PAPER, "lm")
        return
    sec = rounded(w, h, 10, outline=SEC_EDGE, ow=2, grad=(SEC_FILL, mix(SEC_FILL, PANEL_BOT, 0.5)))
    sec.putalpha(sec.getchannel("A").point(lambda v: int(v * 0.86)))
    im.alpha_composite(sec, (x0, y0))
    if title:
        tw = ink_text(title, 15, PAPER).size[0] + 22
        tab = rounded(tw, 24, 5, grad=(accent, mix(accent, (0, 0, 0), 0.25)))
        im.alpha_composite(tab, (x0 + 12, y0 + 10))
        label(im, (x0 + 12 + tw // 2, y0 + 21), title, 15, PAPER)


_TICKS = {}


def draw_ticks(im, cx, cy, size, bip):
    key = (size, bip)
    if key not in _TICKS:
        n = (size + 40) * SS
        big = Image.new("RGBA", (n, n), (0, 0, 0, 0))
        d = ImageDraw.Draw(big)
        r0, r1 = size * 0.60 * SS, size * 0.67 * SS
        for i in range(11):
            a = math.radians(-90 - 150 + 30 * i)
            end = i in (0, 10) or (bip and i == 5)
            d.line([(n / 2 + math.cos(a) * r0, n / 2 + math.sin(a) * r0),
                    (n / 2 + math.cos(a) * (r1 + (2 * SS if end else 0)), n / 2 + math.sin(a) * (r1 + (2 * SS if end else 0)))],
                   fill=rgba(INK, 230 if end else 130), width=int(SS * (1.8 if end else 1.2)))
        _TICKS[key] = big.resize((size + 40, size + 40), Image.LANCZOS)
    g = _TICKS[key]
    im.alpha_composite(g, (int(cx - g.size[0] // 2), int(cy - size * 0.03 - g.size[1] // 2)))


def draw_logo(im, x, y):
    """GRIT: heavy capitals, the letters eaten away a little, on an orange bar."""
    f = panel_font(38 * SS, 900)
    s = "GRIT"
    l, t, r, b = f.getbbox(s)
    m = Image.new("L", (r - l + 8 * SS, b - t + 8 * SS), 0)
    ImageDraw.Draw(m).text((4 * SS - l, 4 * SS - t), s, font=f, fill=255)
    rnd = random.Random(12)
    dm = ImageDraw.Draw(m)
    for _ in range(150):                                     # the grit
        px_, py_ = rnd.randint(0, m.size[0]), rnd.randint(0, m.size[1])
        rr = rnd.randint(1, 3) * SS // 3
        dm.ellipse([px_ - rr, py_ - rr, px_ + rr, py_ + rr], fill=0)
    for _ in range(3):
        yy = rnd.randint(0, m.size[1])
        dm.line([(0, yy), (m.size[0], yy + rnd.randint(-6, 6))], fill=0, width=SS // 3)
    m = m.resize((m.size[0] // SS, m.size[1] // SS), Image.LANCZOS)
    g = Image.new("RGBA", m.size, PAPER + (0,))
    g.putalpha(m)
    d = ImageDraw.Draw(im, "RGBA")
    d.rectangle([x - 4, y - m.size[1] // 2 + 2, x + 2, y + m.size[1] // 2 - 4], fill=rgba(ACCENT["MAIN"]))
    im.alpha_composite(g, (x + 8, y - m.size[1] // 2))
    return m.size[0] + 16


def draw_adsr(im, x, y, w, h):
    g = Image.new("RGBA", ((w + 8) * SS, (h + 8) * SS), (0, 0, 0, 0))
    base, top = y + h - 6, y + 6
    pts = [(x, base), (x + w * 0.16, top), (x + w * 0.36, y + h * 0.5), (x + w * 0.74, y + h * 0.5), (x + w, base)]
    ImageDraw.Draw(g).line([((px_ - x + 4) * SS, (py_ - y + 4) * SS) for px_, py_ in pts], fill=rgba(INK, 90), width=2 * SS, joint="curve")
    im.alpha_composite(g.resize((w + 8, h + 8), Image.LANCZOS), (x - 4, y - 4))


def draw_record(im, cx, cy, r):
    g = Image.new("RGBA", (r * 2 * SS + 8, r * 2 * SS + 8), (0, 0, 0, 0))
    d = ImageDraw.Draw(g)
    c = r * SS + 4
    d.ellipse([c - r * SS, c - r * SS, c + r * SS, c + r * SS], fill=(24, 24, 27, 255), outline=(8, 8, 10, 255), width=SS)
    for i in range(22):
        rr = r * SS * (0.44 + 0.52 * i / 21.0)
        d.ellipse([c - rr, c - rr, c + rr, c + rr], outline=(52, 52, 58, 120 if i % 3 else 200), width=max(1, SS // 2))
    d.ellipse([c - r * SS * 0.36, c - r * SS * 0.36, c + r * SS * 0.36, c + r * SS * 0.36], fill=rgba(ACCENT["MAIN"]))
    d.ellipse([c - r * SS * 0.04, c - r * SS * 0.04, c + r * SS * 0.04, c + r * SS * 0.04], fill=(18, 18, 20, 255))
    d.pieslice([c - r * SS, c - r * SS, c + r * SS, c + r * SS], 200, 228, fill=(255, 255, 255, 16))
    g = g.resize((r * 2 + 2, r * 2 + 2), Image.LANCZOS)
    im.alpha_composite(g, (cx - r - 1, cy - r - 1))
    label(im, (cx, cy), "33 1/3", 13, PAPER)


def draw_bg(L):
    im = panel_base()
    for op in L.d:
        if op[0] == "section":
            section_img(im, op[1], op[2], op[3], op[4], op[5], op[6], L.accent)
    for op in L.d:
        k = op[0]
        if k == "text":
            label(im, (op[1], op[2]), op[3], op[4], op[5], op[6])
        elif k == "note":
            for i, s in enumerate(op[3]):
                label(im, (op[1], op[2] + i * (op[4] + op[6])), s, op[4], op[5], "lm", FONT_MED)
        elif k == "logo":
            draw_logo(im, op[1], op[2])
        elif k == "tagline":
            label(im, (op[1], op[2]), op[3], 14, PAPER_DIM, "lm")
        elif k == "flow":
            pass
        elif k == "adsr":
            draw_adsr(im, op[1], op[2], op[3], op[4])
        elif k == "record":
            draw_record(im, op[1], op[2], op[3])
        elif k == "table":
            x, y, rows, pitch = op[1], op[2], op[3], op[4]
            for i, (a, b) in enumerate(rows):
                label(im, (x, y + i * pitch), a, 17, PAPER, "lm")
                label(im, (x + 150, y + i * pitch), b, 16, PAPER_DIM, "lm", FONT_MED)
    for wd in L.w:
        k = wd["kind"]
        if k == "knob":
            s, cx, cy = wd["size"], wd["cx"], wd["cy"]
            draw_ticks(im, cx, cy, s, bipolar(wd["param"]))
            label(im, (cx, cy + s // 2 + 13), wd["label"], 16)
            if wd["value"]:
                pill = ASSET_CACHE["pill_%d" % wd["cw"]]
                im.alpha_composite(pill, (cx - pill.size[0] // 2, cy + s // 2 + 23))
        elif k == "key":
            iw, ih = KEY
            dark = any(op[0] == "section" and op[5] and op[1] <= wd["cx"] <= op[3] and op[2] <= wd["y"] <= op[4] for op in L.d)
            label(im, (wd["cx"], wd["y"] + ih + 9), wd["label"], 15, PAPER if dark else INK)
        elif k == "menu":
            dark = any(op[0] == "section" and op[5] and op[1] <= wd["cx"] <= op[3] and op[2] <= wd["y"] <= op[4] for op in L.d)
            label(im, (wd["cx"] - wd["w"] // 2 + 2, wd["y"] - 13), wd["label"], 14, PAPER_DIM if dark else INK, "lm")
            im.alpha_composite(ASSET_CACHE["menu_%d" % wd["w"]], (wd["cx"] - wd["w"] // 2 - 4, wd["y"] - 4))
        elif k == "lcd":
            im.alpha_composite(lcd_window(wd["w"], wd["h"]), (wd["x"] - 4, wd["y"] - 4))
        elif k == "wave":
            im.alpha_composite(wave_window(wd["w"], wd["h"]), (wd["x"] - 6, wd["y"] - 6))
        elif k == "bline":
            im.alpha_composite(lcd_window(wd["w"], wd["h"]), (wd["x"] - 4, wd["y"] - 4))
            if wd["mid"]:
                ImageDraw.Draw(im, "RGBA").rounded_rectangle([wd["x"] - 7, wd["y"] - 7, wd["x"] + wd["w"] + 6, wd["y"] + wd["h"] + 6],
                                                             radius=8, outline=rgba(ACCENT["MAIN"]), width=3)
    return im.convert("RGB")


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
def tlabel(kind, colour, height, just="horizontallyCentred verticallyCentred", txt=None):
    pairs = [("version", 1),
             ("textStyle", obj(("version", 1),
                               ("font", obj(("version", 1), ("name", FONT_NAME), ("style", "SemiBold"), ("height", float(height)))),
                               ("colour", colour), ("justification", just), ("case", "Original"))),
             ("type", kind), ("handleName", "Data")]
    if txt is not None:
        pairs.append(("text", txt))
    return Obj(pairs)


def focus_child(w, h):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "18000000"), ("outlineColour", "cc202024"),
                                       ("backgroundInset", 2.0), ("outlineThickness", 1.0)),
                 "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed")


def cell_name(wd):
    return "knob_%s_%s%s%s" % ("q" if wd["qlink"] else "t", "e" if wd["enc"] else "p", "" if wd["value"] else "_n",
                               "" if wd["cw"] == CW else "_%d" % wd["cw"])


def cell_def(qlink, enc, value=True, cw=CW):
    w, h, strip, frames, sx = cw, CELL_H, "knob_enc.png" if enc else "knob_pot.png", 128, (cw - K) // 2
    vy = K + 23
    acts = []
    if qlink:
        acts.append(action("Mouse Down", "Q-Link", "Data", ""))
    acts += [action("Double Click", "Show Overlay", "Data", "knob overlay"),
             action("Enter Pressed", "Show Overlay", "Data", "knob overlay")]
    children = [focus_child(w, h), entry("strip", "Knob", knob_filmstrip_data(strip, frames), "%d 0 %d %d" % (sx, K, K), "No", "Show", "Always")]
    if value:
        children.append(entry("value", "Label", tlabel("Value", argb(LCD_TEXT), 22.0), "4 %d %d 22" % (vy, w - 8), "No", "Show", "Always"))
    return component_definition(acts, children, "00000000")


def btn_name(text_):
    return re.sub(r"[^a-z0-9]+", "_", text_.lower()).strip("_")


NLIST = len(spec.MENUS) + 1          # values of "Open List": 0 = none, k + 1 = the list of spec.MENUS[k]


def page_menus(L):
    out = []
    for wd in L.w:
        if wd["kind"] == "menu" and wd["param"] not in out:
            out.append(wd["param"])
    return out


def build(pages_w, out_dir):
    defs, seen = [], set()
    for _, L, _, _ in pages_w:
        for wd in L.w:
            if wd["kind"] == "knob" and cell_name(wd) not in seen:
                seen.add(cell_name(wd))
                defs.append((cell_name(wd), cell_def(wd["qlink"], wd["enc"], wd["value"], wd["cw"])))
    defs.append(("wavecol", component_definition([], [entry("strip", "Knob", knob_filmstrip_data("wave_strip.png", 3 * spec.WAVE_LEVELS),
                                                            "0 0 %d %d" % (WAVE_W, WAVE_H), "No", "Show", "Always")], "00000000")))
    defs.append(("touchShield", component_definition([], [], "00000000")))
    bgc = "ff2a2b30"
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), bgc)))

    def children(L):
        ch = []
        for i, wd in enumerate(L.w):
            k = wd["kind"]
            remap = [("Data", H(wd["param"]))]
            nm = "%s %d" % (wd["param"], i)
            b = "%d %d %d %d" % bounds(wd)
            if k == "knob":
                ch.append(entry(nm, cell_name(wd), obj(("version", 1), ("handleName", "Data")), b, "Yes", "Hide", "Always", remap=remap))
            elif k == "menu":
                bx, by, bw, bh = bounds(wd)
                ch.append(entry(nm, "Label", tlabel("Value", argb(LCD_TEXT), 23.0), "%d %d %d %d" % (bx + 6, by, bw - 28, bh),
                                "No", "Show", "Always", remap=remap))
                ch.append(entry(nm + " open", "Button", button_data("hit_%d.png" % bw, "hit_%d.png" % bw, spec.MENUS.index(wd["param"]) + 1, NLIST),
                                b, "No", "Hide", "Always", remap=[("Data", H("uiopen"))]))
            elif k == "key":
                ch.append(entry(nm, "Button", button_data("key_on.png", "key_off.png", wd["idx"], wd["n"]), b, "No", "Hide", "Always", remap=remap))
            elif k == "lcd":
                ch.append(entry(nm, "Label", tlabel("Value", argb(LCD_TEXT), float(wd["size"]), "left verticallyCentred"),
                                "%d %d %d %d" % (wd["x"] + 14, wd["y"], wd["w"] - 22, wd["h"]), "No", "Show", "Always", remap=remap))
            elif k == "wave":
                for c in range(spec.WAVE_COLS):
                    ch.append(entry("wave %03d" % (c + 1), "wavecol", obj(("version", 1), ("handleName", "Data")),
                                    "%d %d %d %d" % (wd["x"] + c * wd["colw"], wd["y"], wd["colw"], wd["h"]), "No", "Hide", "Always",
                                    remap=[("Data", "Parameter %d" % (P["wv001"] + c))]))
                # nothing under here is for touching: the shield swallows it, so no column is ever dragged
                ch.append(entry("wave shield", "touchShield", obj(("version", 1), ("handleName", "Data")),
                                "%d %d %d %d" % (wd["x"] - 6, wd["y"] - 6, wd["w"] + 12, wd["h"] + 12), "No", "Show", "Always"))
            elif k == "bline":
                ch.append(entry(nm, "Label", tlabel("Value", argb(LCD_TEXT), float(wd["size"]), "left verticallyCentred"),
                                "%d %d %d %d" % (wd["x"] + 16, wd["y"], wd["w"] - 26, wd["h"]), "No", "Show", "Always", remap=remap))
                ch.append(entry(nm + " pick", "Button", button_data("pick_on.png", "pick_off.png", 1, 1), b, "No", "Hide", "Always",
                                remap=[("Data", H(wd["pick"]))]))
        # the pick-lists of this page, last = on top of everything
        for pid in page_menus(L):
            k_open = spec.MENUS.index(pid) + 1
            vis = ["IndexedEnabling/%d/%d/%s" % (k_open, NLIST, H("uiopen"))]
            g = list_geom(pid)
            n = len(spec.PARAMS[P[pid]]["choices"])
            ropen = [("Data", H("uiopen"))]
            ch.append(entry("list %s dim" % pid, "Button", button_data("list_dim.png", "list_dim.png", 0, NLIST), "0 0 %d %d" % (W, HT),
                            "No", "Hide", "Always", remap=ropen, invalidating=vis))
            ch.append(entry("list %s panel" % pid, "Button", button_data("list_%s.png" % pid, "list_%s.png" % pid, k_open, NLIST),
                            "%d %d %d %d" % (g["px"], g["py"], g["pw"], g["ph"]), "No", "Hide", "Always", remap=ropen, invalidating=vis))
            for j, (cx_, cy_) in enumerate(g["cells"]):
                ch.append(entry("list %s %d" % (pid, j), "Button", button_data("opt_on.png", "opt_off.png", j, n),
                                "%d %d %d %d" % (cx_, cy_, LIST_CELL[0], LIST_CELL[1]), "No", "Hide", "Always",
                                remap=[("Data", H(pid))], invalidating=vis))
            ch.append(entry("list %s close" % pid, "Button", button_data("key_off.png", "key_off.png", 0, NLIST),
                            "%d %d %d %d" % (g["close"][0], g["close"][1], KEY[0], KEY[1]), "No", "Hide", "Always", remap=ropen, invalidating=vis))
        return ch

    keys = []
    for pg, _, _, _ in pages_w:
        if pg["key"] not in keys:
            keys.append(pg["key"])
    tabs, qmaps = [], []
    sub = {k: 0 for k in keys}
    for pg, L, rects, _ in pages_w:
        fk = keys.index(pg["key"])
        si = sub[pg["key"]]
        sub[pg["key"]] += 1
        bg = "bg_%s.png" % btn_name(pg["tab"])
        tabs.append(obj(("version", 1), ("tabName", pg["tab"]), ("fnKeyIndex", fk), ("fnKeySubIndex", si),
                        ("componentDefinition", component_definition([], children(L), "ffc4c0b4", bg_image=bg)),
                        ("qlinkBoundsData", rects)))
        m = {}
        for g, (_, ids) in enumerate(pg["groups"]):
            for k, pid in enumerate(ids):
                m[13 + k - 4 * g] = P[pid]
        qmaps.append(obj(("Tab", fk + 1), ("SubTab", si + 1), ("Bank Direction", "RowTopDown"),
                         ("Q-Links", Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17)))))
    reps = []
    for p in spec.PARAMS:
        if p["kind"] in ("choice", "bool"):
            reps.append(obj(("key", H(p["id"])), ("value", list(p["choices"]))))
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", reps),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    tui = obj(("pageData", page))
    prog = Obj(("Q-Link %d" % (i + 1), P[pid]) for i, pid in enumerate(spec.PROGRAM_QLINKS))
    ql = obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
             ("Screen Mode Q-Links", obj(("version", 4), ("map", qmaps))),
             ("Program Mode Q-Links", prog))
    with open(os.path.join(out_dir, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(tui) + "\n")
    with open(os.path.join(out_dir, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(ql) + "\n")
    return len(tabs), keys


# ------------------------------------------------------------------------------------------------------------------
# previews (default values, as the MPC shows a page)
# ------------------------------------------------------------------------------------------------------------------
def demo_text(pid):
    p = spec.PARAMS[P[pid]]
    v = p["default"]
    d = p["disp"]
    if pid == "sample":
        return "01 Dusty Keys"
    if pid == "status":
        return "Mirage 29.4k 8 bit 3.00 s"
    if p["kind"] in ("choice", "bool"):
        return p["choices"][v]
    if d == "db":
        return "0 dB" if v == 0 else "%+d dB" % v
    if d == "edinfo":
        return "3.00 s  sel 0.60 - 2.10 s"
    if d == "brpath":
        return "/media/az01-internal-sd/Samples"
    if d == "bline":
        k = int(pid[3:])
        return ["[Breaks]", "[Drums]", "[Keys]", "Amen 170.wav", "Chord Stab Cm9.wav", "Kick Tight.wav", "Rhodes C3.wav"][k - 1]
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
    return (p["default"] - p["lo"]) / float(max(1, p["hi"] - p["lo"]))


def preview(bg, L, assets, qrect):
    im = bg.convert("RGBA")
    d = ImageDraw.Draw(im, "RGBA")
    tw = font(FONT_SEMI, 19)
    for wd in L.w:
        k = wd["kind"]
        x, y, w, h = bounds(wd)
        if k == "knob":
            st = assets["knob_enc.png" if wd["enc"] else "knob_pot.png"]
            fi = int(round(norm(wd["param"]) * 127))
            im.alpha_composite(st.crop((0, fi * K, K, (fi + 1) * K)), (wd["cx"] - K // 2, y))
            if wd["value"]:
                d.text((wd["cx"], y + K + 34), demo_text(wd["param"]), font=tw, fill=rgba(LCD_TEXT), anchor="mm")
        elif k == "menu":
            d.text((x + 8, y + h // 2), demo_text(wd["param"]), font=tw, fill=rgba(LCD_TEXT), anchor="lm")
        elif k == "key":
            on = spec.PARAMS[P[wd["param"]]]["default"] == wd["idx"]
            im.alpha_composite(assets["key_on.png" if on else "key_off.png"], (x, y))
        elif k == "lcd":
            d.text((x + 14, y + h // 2), demo_text(wd["param"]), font=font(FONT_SEMI, int(wd["size"] * 0.86)), fill=rgba(LCD_TEXT), anchor="lm")
        elif k == "bline":
            d.text((x + 16, y + h // 2), demo_text(wd["param"]), font=font(FONT_SEMI, int(wd["size"] * 0.86)), fill=rgba(LCD_TEXT), anchor="lm")
        elif k == "wave":
            # a plucked note, selection 20 % .. 70 %, loop start at 45 %
            for c in range(spec.WAVE_COLS):
                t = c / float(spec.WAVE_COLS)
                amp = math.exp(-t * 3.2) * (0.75 + 0.25 * math.sin(t * 40.0)) * min(1.0, t * 60.0)
                lv = int(round(amp ** 0.6 * (spec.WAVE_LEVELS - 1)))
                shade = 2 if c == int(0.45 * spec.WAVE_COLS) else (0 if 0.2 <= t < 0.7 else 1)
                im.alpha_composite(wave_frame(wd["colw"], h, lv + shade * spec.WAVE_LEVELS), (x + c * wd["colw"], y))
    if qrect:
        x, y, w, h = map(int, qrect.split())
        d.rounded_rectangle([x, y, x + w, y + h], radius=10, outline=(255, 60, 40, 255), width=3)
    return im.convert("RGB")


def check_params(path):
    with open(path, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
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
    laid = [(pg,) + page_layout(pg) for pg in spec.PAGES]
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    save("knob_pot.png", knob_strip(K, False))
    save("knob_enc.png", knob_strip(K, True))
    save("key_on.png", key_img(True))
    save("key_off.png", key_img(False))
    save("wave_strip.png", wave_strip(WAVE_W, WAVE_H))
    for _, L, _ in laid:
        for wd in L.w:
            if wd["kind"] == "bline" and "pick_on.png" not in assets:
                save("pick_on.png", pick_img(wd["w"], wd["h"], True))
                save("pick_off.png", pick_img(wd["w"], wd["h"], False))
    save("list_dim.png", Image.new("RGBA", (W, HT), (10, 10, 12, 150)))
    save("opt_on.png", opt_img(True))
    save("opt_off.png", opt_img(False))
    for pid in spec.MENUS:
        save("list_%s.png" % pid, list_panel(pid))
    for _, L, _ in laid:
        for wd in L.w:
            if wd["kind"] == "menu" and "hit_%d.png" % wd["w"] not in assets:
                save("hit_%d.png" % wd["w"], Image.new("RGBA", (wd["w"], wd["h"]), (0, 0, 0, 0)))
    for _, L, _ in laid:
        for wd in L.w:
            if wd["kind"] == "knob" and "pill_%d" % wd["cw"] not in ASSET_CACHE:
                ASSET_CACHE["pill_%d" % wd["cw"]] = lcd_window(wd["cw"] - 16, 20)
            if wd["kind"] == "menu" and "menu_%d" % wd["w"] not in ASSET_CACHE:
                ASSET_CACHE["menu_%d" % wd["w"]] = lcd_window(wd["w"], wd["h"], arrow=True)
    pages_w = []
    for pg, L, rects in laid:
        bg = draw_bg(L)
        bg.save(os.path.join(a.out, "bg_%s.png" % btn_name(pg["tab"])), optimize=True)
        pages_w.append((pg, L, rects, bg))
    ntabs, keys = build(pages_w, a.out)
    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        for f in os.listdir(a.preview):
            if f.startswith("Grit - "):
                os.remove(os.path.join(a.preview, f))
        shown = set()
        for n, (pg, L, rects, bg) in enumerate(pages_w):
            pv = preview(bg, L, assets, rects[0] if rects else None)
            pv.save(os.path.join(a.preview, "Grit - %02d %s %s.png" % (n + 1, pg["key"], pg["tab"].replace("/", "-"))))
            # every pick-list once, open over the page it belongs to
            for pid in page_menus(L):
                if pid in shown:
                    continue
                shown.add(pid)
                g = list_geom(pid)
                im = pv.convert("RGBA")
                im.alpha_composite(assets["list_dim.png"])
                im.alpha_composite(assets["list_%s.png" % pid], (g["px"], g["py"]))
                im.alpha_composite(assets["opt_on.png"], g["cells"][spec.PARAMS[P[pid]]["default"]])
                im.alpha_composite(assets["key_off.png"], g["close"])
                im.convert("RGB").save(os.path.join(a.preview, "Grit - list %s.png" % pid))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d tabs on %d function keys (%s), %d files, %.1f KB" % (ntabs, len(keys), ", ".join(keys),
                                                                             len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
