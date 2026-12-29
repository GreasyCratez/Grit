"""panel_geom.py - where everything sits on Grit's nineteen pages, in final screen pixels (1280 x 628).

The print painter (panel_paint.py), the Blender bake (render_plates.py) and the skin (make_skin.py) all read this one
file, so the art, the hardware and the touch areas cannot drift apart. Standard library only (Blender imports it).

The camera is orthographic and tilted TILT degrees: a rectangle on the panel stays a rectangle on the screen.

The instrument: a rack sampler in the colours of the first affordable sampling keyboard of 1984: charcoal steel, white
rules and lettering, a red stripe, green displays, and small grey, yellow and cream keys. A GREY key stays chosen (it
lights up yellow), a CREAM key acts once. Every colour that more than one of the three tools needs is in this file.
Q-Links: one bank per column, top to bottom. A red tab = that column is on the knobs; a white tab = touch only.
"""
import math

import spec

W, H = 1280, 628
PPU = 100.0
TILT = 15.0
ST, CT = math.sin(math.radians(TILT)), math.cos(math.radians(TILT))
PANEL_Z = 0.42
EAR = 36
KNOB = (0.32, 0.35)               # radius, height (units of 100 px)
CAP = 0.62
SWEEP = 270.0

HEADER_Y = 32
TOP, BOT = 64, 620
TAB_H = 26
ROW0, PITCH, CELL_H = 98, 129, 124
KEY_Z = 0.12
WIDE_KEY = 190                    # a key wider than this has its lamp and words at the left

PAINT = (41, 44, 49)              # the panel
INK = (242, 242, 238)             # white print
SOFT = (188, 191, 195)            # quieter print
RED = (196, 46, 40)               # the stripe: tabs of the columns that are on the knobs
YELLOW = (250, 172, 34)           # a chosen key, the wordmark
WHITE_TAB = (232, 232, 227)
DARK_INK = (24, 24, 26)           # lettering on keys and white tabs
KEY_GREY, KEY_CREAM, KEY_RED, KEY_REC = (170, 172, 177), (236, 230, 212), (158, 34, 30), (255, 78, 54)
LED = (142, 246, 158)             # lit green
KEYS = ("MAIN", "SAMPLE", "ENGINES", "FILTER", "MOD", "GRIT")

LEFT = (44, 384)                  # the block with the LCD
NARROW = [(392 + 213 * c, 392 + 213 * c + 205) for c in range(4)]
THREE = [(392 + 284 * c, 392 + 284 * c + 276) for c in range(3)]
FOUR = [(44 + 300 * c, 44 + 300 * c + 292) for c in range(4)]
WIDE = (THREE[1][0], THREE[2][1])

NAMES = {"smplevel": "LEVEL", "smpstart": "START", "smpend": "END", "smplstart": "LOOP START", "smpxfade": "X-FADE",
         "smproot": "ROOT KEY", "smpcoarse": "COARSE", "smpfine": "FINE", "mrate": "RATE", "mbits": "BITS", "osclevel": "LEVEL",
         "oscshape": "SHAPE", "osccoarse": "COARSE", "oscfine": "FINE", "oscsub": "SUB", "wtlevel": "LEVEL", "wtpos": "POSITION",
         "wtcoarse": "COARSE", "wtfine": "FINE", "addlevel": "LEVEL", "addcoarse": "COARSE", "addfine": "FINE",
         "adddecay": "PART. DECAY", "recthr": "THRESHOLD", "inlevel": "LEVEL", "resmix": "MIX", "restune": "TUNE",
         "resstruct": "STRUCTURE", "resbright": "BRIGHTNESS", "resdecay": "DECAY", "fenv": "ENV AMOUNT", "fvel": "VELOCITY",
         "fdrive": "DRIVE", "fa": "ATTACK", "fd": "DECAY", "fs": "SUSTAIN", "fr": "RELEASE", "aa": "ATTACK", "ad": "DECAY",
         "as": "SUSTAIN", "ar": "RELEASE", "avel": "VELOCITY", "spread": "SPREAD", "l1rate": "LFO 1 RATE", "l1fade": "LFO 1 FADE",
         "l2rate": "LFO 2 RATE", "l2fade": "LFO 2 FADE", "ma": "ATTACK", "md": "DECAY", "ms": "SUSTAIN", "mr": "RELEASE",
         "drvtone": "TONE", "crbits": "BITS", "crrate": "RATE", "crjit": "JITTER", "crmix": "MIX", "vncomp": "COMP",
         "vnnoise": "NOISE", "vnflut": "FLUTTER", "width": "WIDTH", "edgain": "GAIN", "edzoom": "ZOOM", "brpos": "SCROLL",
         "recgain": "REC GAIN", "recspeed": "REC SPEED", "spout": "SP-1200 OUT"}


def name_of(pid):
    return NAMES.get(pid, spec.PARAMS[spec.IDX[pid]]["name"].upper())


class Page:
    def __init__(self, pg):
        self.pg, self.lay = pg, pg["lay"]
        self.key, self.tab = pg["key"], pg["tab"]
        self.id = "".join(c if c.isalnum() else "_" for c in self.tab.lower())
        self.frames = []          # (box, title, colour)
        self.cells = []           # dict(pid, box, name, group)
        self.keys = []            # dict(pid, idx, n, box, text, sub, kind)   kind: toggle, push, rec
        self.windows = []         # small dark glasses besides those of the cells
        self.menus = []           # dict(pid, box = touch area, window)
        self.lcds = []            # big green displays
        self.lines = []           # live text: dict(pid, box, size, ink)   ink: lcd, inverse
        self.wave = None          # (x, y, column width, height)
        self.picks = []           # browser lines: (n, box)
        self.words = []           # printed words: (x, y, text, size, colour, anchor)
        self.notes = []           # (x, y, width, [paragraphs])
        self.art = []             # (kind, ...)
        self.subtitle = ""

    def frame(self, x, y0, y1, title, colour=WHITE_TAB):
        self.frames.append(((x[0], y0, x[1], y1), title, colour))

    def column(self, g, x, title, names=None, frame=True, bottom=BOT):
        """Q-Link bank g as one column, from the top cell down"""
        if frame:
            self.frame(x, TOP, bottom, title, RED)
        for r, pid in enumerate(self.pg["groups"][g][1]):
            y = ROW0 + PITCH * r
            self.cells.append(dict(pid=pid, box=(x[0] + 5, y, x[1] - 5, y + CELL_H), group=g,
                                   name=names[r] if names else name_of(pid)))

    def push(self, pid, box, text, kind="push"):
        self.keys.append(dict(pid=pid, idx=1, n=1, box=tuple(int(round(v)) for v in box), text=text, sub=None, kind=kind))

    def toggle(self, pid, box, text, idx=None, sub=None, icon=None):
        n = 1 if idx is None else len(spec.PARAMS[spec.IDX[pid]]["choices"])
        self.keys.append(dict(pid=pid, idx=1 if idx is None else idx, n=n, box=tuple(int(round(v)) for v in box), text=text,
                              sub=sub, kind="toggle", icon=icon))

    def radio(self, pid, x, y0, y1, cols=1, texts=None, subs=None, icons=None, gap=8):
        """one key per choice, filling the block column by column"""
        ch = texts or [c.upper() for c in spec.PARAMS[spec.IDX[pid]]["choices"]]
        rows = (len(ch) + cols - 1) // cols
        kw, kh = (x[1] - x[0] - gap * (cols - 1)) / cols, (y1 - y0 - gap * (rows - 1)) / rows
        for j, t in enumerate(ch):
            kx, ky = x[0] + (kw + gap) * (j // rows), y0 + (kh + gap) * (j % rows)
            self.toggle(pid, (kx, ky, kx + kw, ky + kh), t, j, subs[j] if subs else None, icons[j] if icons else None)

    def caption(self, x, y, s, colour=INK):
        self.words.append((x, y, s, 20, colour, "lm"))

    def note(self, x, y, *paragraphs):
        self.notes.append((x[0] + 16, y, x[1] - x[0] - 30, list(paragraphs)))

    def notes_frame(self, x, title, *paragraphs):
        self.frame(x, TOP, BOT, title)
        self.note(x, 116, *paragraphs)


def inner(x, m=11):
    return (x[0] + m, x[1] - m)


def sample_block(p):
    """top left on MAIN and on three sample pages: the LCD with the name, the sample itself and the status line"""
    p.frame(LEFT, TOP, 352, "LOADED")
    p.lcds.append((54, 98, 374, 278))
    p.lines += [dict(pid="sample", box=(64, 101, 370, 137), size=30, ink="lcd"), dict(pid="status", box=(64, 240, 370, 275), size=26, ink="lcd")]
    p.wave = (54, 139, 2, 98)
    p.push("smpprev", (54, 292, 210, 343), "<")
    p.push("smpnext", (218, 292, 374, 343), ">")


# ---------------------------------------------------------------------------------------------------------------------
def lay_main(p):
    p.subtitle = "discoloration sampler"
    sample_block(p)
    p.frame(LEFT, 360, BOT, "SAMPLER")
    for pid, name, y in (("machine", "MACHINE", 398), ("ftype", "FILTER", 456)):
        w = (160, y, 373, y + 46)
        p.menus.append(dict(pid=pid, box=(50, y - 4, 378, y + 50), window=w))
        p.words.append((58, y + 23, name, 22, INK, "lm"))
    p.radio("fmode", (54, 374), 520, 608, 3, ["LP", "BP", "HP"])
    p.column(0, NARROW[0], "SAMPLE", ["START", "END", "RATE", "BITS"])
    p.column(1, NARROW[1], "FILTER")
    p.column(2, NARROW[2], "GRIT", ["DRIVE", "CRUSH RATE", "LOSSY MIX", "LOSSY LOSS"])
    p.column(3, NARROW[3], "AMP", ["ATTACK", "RELEASE", "VINYL WOW", "VOLUME"])


def lay_setup(p):
    p.subtitle = "voices and tuning"
    p.column(0, FOUR[0], "VOICES")
    p.column(1, FOUR[1], "TUNING")
    p.frame(FOUR[2], TOP, BOT, "VOICE MODE")
    p.radio("vmode", inner(FOUR[2]), 102, 338)
    p.note(FOUR[2], 376, "Mono starts the envelopes again on every key.", "", "Legato glides between held keys.")
    p.notes_frame(FOUR[3], "YOUR SAMPLES", "Put WAV files in a folder called Grit Samples at the top of any drive.", "",
                  "Then press RESCAN on the SAMPLE page.", "", "Or browse any drive on the LOAD page.", "",
                  "Grit plays them in mono, up to 23.8 seconds each.")


def lay_sample(p):
    p.subtitle = "region, pitch and loop"
    sample_block(p)
    p.frame(LEFT, 360, BOT, "LIBRARY")
    p.push("rescan", (54, 398, 374, 454), "RESCAN")
    p.note(LEFT, 486, "Reads the Grit Samples folder again. New files and recordings come after the built-in sounds.")
    p.column(0, THREE[0], "REGION")
    p.column(1, THREE[1], "PITCH")
    x = THREE[2]
    p.frame(x, TOP, BOT, "PLAYBACK")
    a, b = (x[0] + 11, x[0] + 134), (x[0] + 142, x[1] - 11)
    p.caption(a[0] + 2, 110, "LOOP")
    p.caption(b[0] + 2, 110, "PLAY")
    p.radio("smploop", a, 128, 398)
    for n, (pid, t) in enumerate((("smprev", "REVERSE"), ("smponeshot", "ONE SHOT"), ("smpkey", "KEY TRACK"))):
        y = 128 + n * 92.67
        p.toggle(pid, (b[0], y, b[1], y + 84.67), t)
    p.note(x, 432, "The loop ends when the key comes up.", "", "Key Track off: every key plays the root.")


EDIT_L, EDIT_R = (44, 708), [(716, 972), (980, 1236)]


def lay_edit(p):
    p.subtitle = "start to end is the selection"
    p.frame(EDIT_L, TOP, BOT, "WAVEFORM")
    p.lcds.append((56, 98, 696, 384))
    p.lines += [dict(pid="sample", box=(68, 101, 690, 139), size=30, ink="lcd"), dict(pid="edinfo", box=(68, 315, 690, 348), size=26, ink="lcd"),
                dict(pid="status", box=(68, 347, 690, 380), size=26, ink="lcd")]
    p.wave = (56, 142, 4, 168)
    w, g = 121.6, 8
    for r, row in enumerate(((("edtrim", "TRIM"), ("edcut", "CUT"), ("edsil", "SILENCE"), ("edrev", "REVERSE"), ("ednorm", "NORMALIZE")),
                             (("edfin", "FADE IN"), ("edfout", "FADE OUT"), ("edgainap", "GAIN"), None, ("edundo", "UNDO")))):
        for c, k in enumerate(row):
            if k:
                x, y = 56 + c * (w + g), 402 + r * 84
                p.push(k[0], (x, y, x + w, y + 76), k[1])
    p.words.append((60, 591, "An edit is kept as a copy in Grit Samples. Your own file is never changed.", 22, SOFT, "lm"))
    p.column(0, EDIT_R[0], "SELECTION")
    p.column(1, EDIT_R[1], "FADE / GAIN")
    y = ROW0 + 2 * PITCH + 12
    p.toggle("edzero", (EDIT_R[1][0] + 11, y, EDIT_R[1][1] - 11, y + 72), "ZERO SNAP")
    p.note(EDIT_R[1], y + 106, "On: cuts land on zero crossings.", "", "Zoom follows the marker you moved last.")


LIST = (44, 648)
LINE_Y, LINE_H = 138, 52


def lay_load(p):
    p.subtitle = "any WAV on any drive"
    p.frame(LIST, TOP, BOT, "FILES")
    p.lcds.append((56, 98, 636, 506))
    p.lines.append(dict(pid="brpath", box=(70, 101, 628, 135), size=26, ink="lcd"))
    for k in range(spec.BROWSE_LINES):
        y = LINE_Y + LINE_H * k
        mid = k == spec.BROWSE_LINES // 2
        p.lines.append(dict(pid="brl%d" % (k + 1), box=(70, y, 628, y + LINE_H), size=30, ink="inverse" if mid else "lcd"))
        p.picks.append((k + 1, (58, y, 634, y + LINE_H)))
    for n, (pid, t) in enumerate((("brback", "BACK"), ("brup", "UP"), ("brdown", "DOWN"), ("bropen", "OPEN / LOAD"))):
        p.push(pid, (56 + n * 147, 524, 56 + n * 147 + 139, 608), t)
    a, b = (656, 942), (950, 1236)
    p.column(0, a, "BROWSE", bottom=246)
    p.frame(a, 254, BOT, "LOADED")
    p.lcds.append((668, 290, 930, 368))
    p.lines += [dict(pid="sample", box=(678, 293, 926, 330), size=27, ink="lcd"), dict(pid="status", box=(678, 330, 926, 365), size=24, ink="lcd")]
    p.note(a, 408, "Grit copies what you load into Grit Samples: mono, 16 bit, at most 23.8 s.", "", "WAV files only.")
    p.notes_frame(b, "HOW", "Touch a line to move to it.", "", "Touch the lit middle line, or OPEN / LOAD, to open a folder or load a WAV.", "",
                  "BACK goes up one folder.", "", "To record live sound, use the INPUT page.", "",
                  "DELETE FILE erases the WAV on the lit line. Grit Samples only. It asks first: press twice.")
    p.push("brdel", (b[0] + 12, 524, b[1] - 12, 608), "DELETE FILE")


# one line per machine, short enough for its key
MACHINE_SPEC = ["the file as it is", "8 bit, 29.4 kHz", "13 bit, 31.3 kHz", "16 bit, 29.8 kHz", "16 bit, 44.1 kHz", "12 bit, 32 kHz", "12 bit, 40 kHz",
                "12 bit, 40 kHz", "16 bit, 44.1 kHz", "12 bit, 26 kHz", "12 bit, 33.3 kHz", "16 bit, 36 kHz", "12 bit, 30 kHz", "16 bit, 44.1 kHz"]


def lay_machine(p):
    p.subtitle = "which sampler plays it"
    sample_block(p)
    p.frame(LEFT, 360, BOT, "THROUGH THE CONVERTER")
    p.radio("mroute", (54, 374), 398, 474, 2, ["SAMPLE", "ALL ENGINES"])
    p.toggle("mout", (54, 486, 374, 546), "OUTPUT FILTER")
    p.note(LEFT, 576, "SP, MPC60, S-10, EPS and FZ-1.")
    p.column(0, NARROW[0], "MACHINE")
    p.column(1, NARROW[1], "RECORDED AT")
    p.note(NARROW[1], 378, "Rec Gain drives the converter. The volume stays put.", "", "45 rpm: sampled fast, tuned back down.")
    x = (NARROW[2][0], NARROW[3][1])
    p.frame(x, TOP, BOT, "TOUCH TO CHOOSE")
    p.radio("machine", inner(x), 100, 610, 2, subs=MACHINE_SPEC)


def lay_input(p):
    p.subtitle = "sample the MPC itself"
    sample_block(p)
    p.frame(LEFT, 360, BOT, "RECORD")
    p.push("rec", (54, 398, 374, 488), "RECORD", "rec")
    p.note(LEFT, 520, "Press, play, press again. It becomes the sample and is saved as Rec 001, 002...")
    p.column(0, THREE[0], "INPUT")
    x = THREE[0]
    p.caption(x[0] + 14, 378, "ROUTE")
    p.radio("inroute", inner(x), 396, 480, 2)
    p.note(x, 514, "With a Threshold, Record waits for sound.")
    p.frame(WIDE, TOP, BOT, "HOW TO GET SOUND IN")
    p.note(WIDE, 116, "An MPC instrument has no audio input, so Grit listens through a small insert effect of its own, called Grit In.", "",
           "#1  INSERT", "Put Grit In on the track you want to hear: an audio track with monitoring on, or any other.", "",
           "#2  ROUTE", "Voices: held keys open the input into the resonator, filter and envelopes.",
           "Direct: it goes straight into the drive, crusher, lossy and vinyl.", "",
           "#3  RECORD", "Makes a mono sample of it, up to 23.8 seconds, played by the Machine.", "",
           "Turn Thru off on Grit In to hear the track only through Grit.")


def lay_oscwave(p):
    p.subtitle = "oscillator and wavetable"
    p.column(0, FOUR[0], "OSCILLATOR")
    p.column(1, FOUR[1], "SUB / WAVE")
    p.radio("oscwave", inner(FOUR[1]), 236, 610)
    p.column(2, FOUR[2], "WAVETABLE")
    p.frame(FOUR[3], TOP, BOT, "TABLE")
    p.radio("wttable", inner(FOUR[3]), 100, 610, 2)


def lay_morph(p):
    p.subtitle = "the sample becomes the oscillator"
    p.column(0, FOUR[0], "MORPH", names=["MORPH", "SAMPLE LEVEL", "OSC SHAPE", "WAVE POS"])
    p.column(1, FOUR[1], "PARTNER", names=["OSC COARSE", "OSC FINE", "WAVE COARSE", "WAVE FINE"])
    x = FOUR[2]
    p.frame(x, TOP, 420, "MODE")
    p.radio("mphmode", inner(x), 100, 410)
    p.frame(x, 428, BOT, "MORPH WITH")
    p.radio("mphsrc", inner(x), 464, 610)
    p.notes_frame(FOUR[3], "THE MODES", "#MIX", "A crossfade: both are heard side by side.", "",
                  "#SPLICE", "Every cycle is part partner, part sample. The sample takes the partner's pitch.", "",
                  "#SPECTRAL", "One new spectrum made from both. 12 ms late, and the most work for the CPU.", "",
                  "0 = sample, 100 = partner.")


def lay_additive(p):
    p.subtitle = "up to 32 sine partials"
    p.column(0, FOUR[0], "SPECTRUM")
    p.column(1, FOUR[1], "PARTIALS")
    p.frame(FOUR[2], TOP, BOT, "START FROM")
    p.radio("addspec", inner(FOUR[2]), 100, 610)
    p.notes_frame(FOUR[3], "NOTES", "#FROM SAMPLE", "Takes the harmonics of the loaded sample at its Root Key.", "",
                  "#PARTIALS", "Fewer is lighter on the CPU.", "",
                  "#STRETCH", "Up for bells and bars, down for squeezed tones.", "",
                  "#PARTIAL DECAY", "The upper partials die away first, like a plucked string.")


def lay_resonator(p):
    p.subtitle = "a tuned body for every voice"
    p.column(0, FOUR[0], "RESONATOR")
    p.column(1, FOUR[1], "DECAY / MODEL")
    p.radio("resmodel", inner(FOUR[1]), 240, 392)
    p.toggle("reskey", (FOUR[1][0] + 11, 424, FOUR[1][1] - 11, 496), "KEY TRACK")
    p.note(FOUR[1], 530, "Off: the body keeps one pitch, set by Tune.")
    p.notes_frame(FOUR[2], "THE TWO BODIES", "#STRING", "A plucked string. Structure moves the pickup along it, Brightness opens it.", "",
                  "#MODAL", "Ten resonances. Structure goes from a harmonic series to bars and bells. Brightness lets the high ones ring.")
    p.notes_frame(FOUR[3], "STRIKING IT", "The whole voice strikes the body before it reaches the filter.", "",
                  "Mix at 100 leaves only the body.", "", "Short, noisy samples strike best: try a hat or a kick with Key Track off on the SAMPLE page.")


FILTER_SPEC = ["no filter", "24 dB, smooth", "24 dB, sings", "36 dB, stepped", "12 dB, digital", "24 dB, no Q", "weak, stepped", "12 dB, high Q",
               "12 bit", "24 dB, driven"]


def lay_filter(p):
    p.subtitle = "one model for every sampler"
    p.column(0, FOUR[0], "FILTER")
    p.column(1, FOUR[1], "ENVELOPE")
    p.column(2, FOUR[2], "TRACKING / MODE")
    p.radio("fmode", inner(FOUR[2]), 370, 610)
    p.frame(FOUR[3], TOP, BOT, "MODEL")
    p.radio("ftype", inner(FOUR[3]), 100, 610, 2, subs=FILTER_SPEC)


def lay_amp(p):
    p.subtitle = "level and stereo"
    p.column(0, FOUR[0], "ENVELOPE")
    p.column(1, FOUR[1], "LEVEL")
    x = (FOUR[2][0], FOUR[3][1])
    p.frame(x, TOP, BOT, "THE SHAPE OF A NOTE")
    p.art.append(("adsr", x[0] + 34, 124, x[1] - 34, 330))
    p.note(x, 400, "A sample without a loop ends on its own, and its voice is free again. With One Shot on, it plays to the end "
                   "even when the key comes up.", "", "Velocity: how much a soft key is softer.", "Spread: places the voices left and right of Pan.")


SHAPES = ["tri", "down", "up", "square", "sh", "drift"]


def lay_lfoenv(p):
    p.subtitle = "movement for the mod slots"
    p.column(0, FOUR[0], "LFO")
    p.column(1, FOUR[1], "MOD ENVELOPE")
    for n in (1, 2):
        x = FOUR[1 + n]
        p.frame(x, TOP, BOT, "LFO %d SHAPE" % n)
        p.radio("l%dshape" % n, inner(x), 100, 528, icons=SHAPES)
        p.toggle("l%dsync" % n, (x[0] + 11, 546, x[1] - 11, 610), "KEY SYNC")


def lay_mods(p):
    p.subtitle = "each row is one route"
    first = p.pg["first"]
    for g, (title, word) in enumerate((("FROM", "FROM"), ("TO", "TO"), ("AMOUNT", "AMOUNT"))):
        x = (44 + 400 * g, 44 + 400 * g + 392)
        p.column(g, x, title, names=["MOD %d %s" % (first + k, word) for k in range(4)])


def lay_crush(p):
    p.subtitle = "after the voices"
    p.column(0, FOUR[0], "DRIVE")
    p.radio("drvtype", inner(FOUR[0]), 370, 610, 2)
    p.column(1, FOUR[1], "CRUSHER")
    p.notes_frame(FOUR[2], "THE DRIVES", "#TAPE", "Soft and even.", "", "#TUBE", "Lopsided and warm.", "", "#CLIP", "A hard ceiling, like an overloaded input.",
                  "", "#FOLD", "The wave turns over on itself.", "", "Drive at 0 is out of the path.")
    p.notes_frame(FOUR[3], "THE CRUSHER", "Bits and Rate with nothing to hide the aliasing.", "", "#JITTER",
                  "Makes each step a little longer or shorter: a clock that is not steady.", "", "#THE POLITE WAY",
                  "SAMPLE > MACHINE lowers rate and bits the way the samplers did. This one is the blunt instrument.")


def lay_lossy(p):
    p.subtitle = "what a bad codec leaves"
    p.column(0, FOUR[0], "LOSSY", names=["LOSS", "SPEED", "GLOBAL", "VERB"])
    p.column(1, FOUR[1], "FILTER / GATE", names=["FREQ", "FILTER", "GATE", "VERB DECAY"])
    for x, a, b in ((FOUR[2], ("lsmode", "LOSS MODE"), ("lspkt", "PACKETS")), (FOUR[3], ("lsslope", "FILTER SLOPE"), ("lsfreeze", "FREEZE"))):
        for (pid, title), y in ((a, TOP), (b, 346)):
            p.frame(x, y, y + 274, title)
            p.radio(pid, inner(x), y + 36, y + 264, texts=["6 dB", "24 dB", "96 dB"] if pid == "lsslope" else None)


RECORD = (640, 352, 228)          # centre and radius


def lay_vinyl(p):
    p.subtitle = "played once too often"
    p.column(0, FOUR[0], "VINYL")
    x = (FOUR[1][0], FOUR[2][1])
    p.frame(x, TOP, BOT, "IN THE GROOVE")
    p.art.append(("record",))
    p.notes_frame(FOUR[3], "SIGNAL PATH", "1  Machine output filter", "2  Drive", "3  Crusher", "4  Verb", "5  Lossy", "6  Vinyl", "7  Width", "8  Volume", "",
                  "Comp pumps hard and rolls off the top.", "", "Noise is there with no note playing.")


def build():
    out = []
    for pg in spec.PAGES:
        p = Page(pg)
        globals()["lay_" + pg["lay"]](p)
        out.append(p)
    return out


def parts(box):
    x0, y0, x1, _ = box
    if x1 - x0 < 220:
        return dict(knob=(x0 + 43, y0 + 67), name=(x0 + 85, y0 + 36), window=(x0 + 87, y0 + 56, x1 - 7, y0 + 98))
    return dict(knob=(x0 + 50, y0 + 67), name=(x0 + 104, y0 + 36), window=(x0 + 100, y0 + 56, x1 - 11, y0 + 98))


def led(k):
    """the lamp of a pale key: at the left on a wide one, on top on a narrow one"""
    x0, y0, x1, y1 = k["box"]
    if x1 - x0 > WIDE_KEY:
        c = (y0 + y1) / 2.0
        return (x0 + 15, c - 11, x0 + 22, c + 11)
    c = (x0 + x1) / 2.0
    return (c - 13, y0 + 11, c + 13, y0 + 18)


PAGES = build()
