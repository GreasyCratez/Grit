#!/usr/bin/env python3
"""Grit: the single source of truth for parameters and the screen layout.

Grit is a discoloration sampler for standalone MPCs: one sample (built-in, from "Grit Samples" on a drive, or
recorded through the "Grit In" insert effect) played the way a classic sampler would hold and replay it, beside an
oscillator, a wavetable oscillator, an additive oscillator and a resonator, through a voice filter modelled on those
samplers, and a chain that takes the result apart again: drive, crusher, lossy (codec) and vinyl sim.

Parameter order is FROZEN once anyone has projects: append only.
"""

NOTE = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]

MACHINES = ["Clean", "Mirage", "EPS", "EPS-16+", "ASR-10", "S612", "S950", "MPC60", "MPC3000", "SP-1200", "TX16W",
            "FZ-1", "S-10", "SP-303"]
FILTERS = ["Off", "Mirage", "SP-1200", "S950 / S612", "MPC3000", "ASR / EPS", "TX16W", "FZ-1", "S-10", "SP-303"]
FMODES = ["Low Pass", "Band Pass", "High Pass"]
LOOPS = ["Off", "Forward", "Ping-Pong"]
OSC_WAVES = ["Saw", "Square", "Triangle", "Sine", "Noise"]
WT_TABLES = ["Classic", "PWM", "Vowels", "Reso Sweep", "Spectral", "FM Bell", "Organ", "Sync", "Fold", "Lo-Bit",
             "Sample Scan"]
ADD_SPECTRA = ["Saw", "Square", "Organ", "Bell", "Vocal", "Glass", "Hollow", "From Sample"]
RES_MODELS = ["String", "Modal"]
VOICE_MODES = ["Poly", "Mono", "Legato"]
LFO_SHAPES = ["Triangle", "Saw Down", "Saw Up", "Square", "S&H", "Drift"]
MOD_SRC = ["Off", "LFO 1", "LFO 2", "LFO 1 x Wheel", "Mod Env", "Filter Env", "Amp Env", "Velocity", "Key",
           "Mod Wheel", "Aftertouch", "Pitch Bend", "Random", "Input Level"]
MOD_DEST = ["Off", "Pitch", "Sample Pitch", "Sample Start", "Sample Level", "Osc Level", "Osc Shape", "Wave Level",
            "Wave Position", "Add Level", "Add Tilt", "Add Stretch", "Input Level", "Res Mix", "Res Structure",
            "Res Bright", "Cutoff", "Resonance", "Filter Drive", "Amp", "Pan", "LFO 1 Rate", "LFO 2 Rate",
            "Crush Rate", "Lossy Loss", "Drive", "Morph"]        # append only: programs and projects store the index
DRIVES = ["Tape", "Tube", "Clip", "Fold"]
LOSS_MODES = ["Standard", "Inverse", "Phase Jitter"]
PACKETS = ["Clean", "Loss", "Repeat"]
SLOPES = ["6 dB", "24 dB", "96 dB"]
FREEZES = ["Off", "Slushy", "Solid"]
ROUTES = ["Sample", "All Engines"]
IN_ROUTES = ["Voices", "Direct"]

PARAMS = []


def _add(pid, name, kind, lo, hi, default, choices=None, disp="n", automatable=True):
    PARAMS.append(dict(id=pid, name=name, kind=kind, lo=lo, hi=hi, default=default, choices=choices, disp=disp,
                       automatable=automatable))


def N(pid, name, lo, hi, default, disp="n", **kw):
    _add(pid, name, "int", lo, hi, default, disp=disp, **kw)


def CH(pid, name, choices, default=0, **kw):
    _add(pid, name, "choice", 0, len(choices) - 1, default, choices=list(choices), disp="c", **kw)


def SW(pid, name, default=0, labels=("Off", "On"), **kw):
    _add(pid, name, "bool", 0, 1, default, choices=list(labels), disp="c", **kw)


# ---------------------------------------------------------------------------------------------------------------
# global (parameter 0 must be harmless: the host nudges it on every load)
# ---------------------------------------------------------------------------------------------------------------
N("volume", "Volume", 0, 100, 80)
N("sample", "Sample", 0, 255, 0, disp="sample")
SW("smpprev", "Sample -")
SW("smpnext", "Sample +")
SW("rescan", "Rescan")
N("status", "Status", 0, 15, 0, disp="status", automatable=False)
N("voices", "Polyphony", 1, 8, 8)
CH("vmode", "Voice Mode", VOICE_MODES)
N("glide", "Glide", 0, 100, 0, disp="glide")
N("bend", "Bend Range", 0, 24, 2, disp="semi")
N("xpose", "Transpose", -24, 24, 0, disp="bip")
N("tune", "Master Tune", -100, 100, 0, disp="cents")

# ---------------------------------------------------------------------------------------------------------------
# sample
# ---------------------------------------------------------------------------------------------------------------
N("smplevel", "Sample Level", 0, 100, 100)
N("smpstart", "Start", 0, 1000, 0, disp="permille")
N("smpend", "End", 0, 1000, 1000, disp="permille")
CH("smploop", "Loop", LOOPS)
N("smplstart", "Loop Start", 0, 1000, 0, disp="permille")
N("smpxfade", "Loop X-Fade", 0, 100, 0)
SW("smprev", "Reverse")
SW("smponeshot", "One Shot")
N("smproot", "Root Key", 0, 127, 60, disp="note")
N("smpcoarse", "Sample Coarse", -36, 36, 0, disp="bip")
N("smpfine", "Sample Fine", -100, 100, 0, disp="cents")
SW("smpkey", "Key Track", 1)

# machine
CH("machine", "Machine", MACHINES, 1)
N("mrate", "Sample Rate", 0, 100, 100, disp="mrate")       # 100 = the machine's own rate, lower = lower (0.3.0)
N("mbits", "Bits", 0, 13, 0, disp="mbits")
CH("mroute", "Machine Route", ROUTES)
SW("mout", "Output Filter", 1)

# ---------------------------------------------------------------------------------------------------------------
# engines
# ---------------------------------------------------------------------------------------------------------------
N("osclevel", "Osc Level", 0, 100, 0)
CH("oscwave", "Osc Wave", OSC_WAVES)
N("oscshape", "Osc Shape", 0, 100, 0)
N("osccoarse", "Osc Coarse", -36, 36, 0, disp="bip")
N("oscfine", "Osc Fine", -100, 100, 0, disp="cents")
N("oscsub", "Sub Level", 0, 100, 0)

N("wtlevel", "Wave Level", 0, 100, 0)
CH("wttable", "Wavetable", WT_TABLES)
N("wtpos", "Wave Position", 0, 100, 0)
N("wtcoarse", "Wave Coarse", -36, 36, 0, disp="bip")
N("wtfine", "Wave Fine", -100, 100, 0, disp="cents")

N("addlevel", "Add Level", 0, 100, 0)
CH("addspec", "Spectrum", ADD_SPECTRA)
N("addparts", "Partials", 1, 32, 16)
N("addtilt", "Tilt", -100, 100, 0, disp="bip")
N("addodd", "Odd / Even", -100, 100, 0, disp="oddeven")
N("addstretch", "Stretch", -100, 100, 0, disp="bip")
N("adddecay", "Partial Decay", 0, 100, 0)
N("addcoarse", "Add Coarse", -36, 36, 0, disp="bip")
N("addfine", "Add Fine", -100, 100, 0, disp="cents")

N("inlevel", "Input Level", 0, 100, 0)
CH("inroute", "Input Route", IN_ROUTES)
SW("rec", "Record", 0, labels=("Stopped", "Recording"))
N("recthr", "Rec Threshold", 0, 100, 20, disp="recthr")

N("resmix", "Res Mix", 0, 100, 0)
CH("resmodel", "Res Model", RES_MODELS)
N("restune", "Res Tune", -36, 36, 0, disp="bip")
N("resstruct", "Structure", 0, 100, 25)
N("resbright", "Brightness", 0, 100, 60)
N("resdecay", "Res Decay", 0, 100, 50)
SW("reskey", "Res Key Track", 1)

# ---------------------------------------------------------------------------------------------------------------
# filter, amp
# ---------------------------------------------------------------------------------------------------------------
CH("ftype", "Filter Type", FILTERS, 1)
CH("fmode", "Filter Mode", FMODES)
N("fcut", "Cutoff", 0, 127, 127, disp="cut")
N("fres", "Resonance", 0, 100, 0)
N("fenv", "Env Amount", -100, 100, 0, disp="bip")
N("fkey", "Key Follow", 0, 100, 0, disp="pct")
N("fvel", "Vel > Cutoff", 0, 100, 0)
N("fdrive", "Filter Drive", 0, 100, 0)
N("fa", "Filter Attack", 0, 100, 0, disp="time")
N("fd", "Filter Decay", 0, 100, 45, disp="time")
N("fs", "Filter Sustain", 0, 100, 40)
N("fr", "Filter Release", 0, 100, 40, disp="time")

N("aa", "Amp Attack", 0, 100, 0, disp="time")
N("ad", "Amp Decay", 0, 100, 50, disp="time")
N("as", "Amp Sustain", 0, 100, 100)
N("ar", "Amp Release", 0, 100, 30, disp="time")
N("avel", "Vel > Amp", 0, 100, 60)
N("pan", "Pan", -50, 50, 0, disp="pan")
N("spread", "Voice Spread", 0, 100, 0)

# ---------------------------------------------------------------------------------------------------------------
# modulation
# ---------------------------------------------------------------------------------------------------------------
for n, sh in ((1, 0), (2, 5)):
    N("l%drate" % n, "LFO %d Rate" % n, 0, 100, 55 if n == 1 else 30, disp="lfo")
    CH("l%dshape" % n, "LFO %d Shape" % n, LFO_SHAPES, sh)
    N("l%dfade" % n, "LFO %d Fade" % n, 0, 100, 0, disp="time")
    SW("l%dsync" % n, "LFO %d Key Sync" % n, 0)
N("ma", "Mod Attack", 0, 100, 0, disp="time")
N("md", "Mod Decay", 0, 100, 50, disp="time")
N("ms", "Mod Sustain", 0, 100, 0)
N("mr", "Mod Release", 0, 100, 40, disp="time")
MOD_DEFAULTS = {1: (3, 1, 12)}       # mod 1: LFO 1 x Wheel -> Pitch (vibrato on the wheel)
for m in range(1, 9):
    s, d, a = MOD_DEFAULTS.get(m, (0, 0, 0))
    CH("m%dsrc" % m, "Mod %d Source" % m, MOD_SRC, s)
    CH("m%ddest" % m, "Mod %d Dest" % m, MOD_DEST, d)
    N("m%damt" % m, "Mod %d Amount" % m, -100, 100, a, disp="bip")

# ---------------------------------------------------------------------------------------------------------------
# discoloration
# ---------------------------------------------------------------------------------------------------------------
CH("drvtype", "Drive Type", DRIVES)
N("drvamt", "Drive", 0, 100, 0)
N("drvtone", "Drive Tone", 0, 100, 100)
N("crbits", "Crush Bits", 1, 16, 16, disp="cbits")
N("crrate", "Crush Rate", 0, 100, 100, disp="crate")
N("crjit", "Crush Jitter", 0, 100, 0)
N("crmix", "Crush Mix", 0, 100, 100)
N("lsloss", "Loss", 0, 100, 50)
N("lsspeed", "Speed", 0, 100, 60, disp="speed")
N("lsmix", "Global", 0, 100, 0)
N("lsverb", "Verb", 0, 100, 0)
N("lsfreq", "Freq", 0, 100, 50, disp="lfreq")
N("lsfilt", "Filter", 0, 100, 0)
N("lsgate", "Gate", 0, 100, 0, disp="gate")
N("lsdecay", "Verb Decay", 0, 100, 50)
CH("lsmode", "Loss Mode", LOSS_MODES)
CH("lspkt", "Packets", PACKETS)
CH("lsslope", "Filter Slope", SLOPES, 1)
CH("lsfreeze", "Freeze", FREEZES)
N("vncomp", "Vinyl Comp", 0, 100, 0)
N("vnnoise", "Vinyl Noise", 0, 100, 0)
N("vnwow", "Wow", 0, 100, 0)
N("vnflut", "Flutter", 0, 100, 0)
N("width", "Stereo Width", 0, 200, 100, disp="pct")

# ---------------------------------------------------------------------------------------------------------------
# 0.2.0 (appended): the sample editor, the file browser, the waveform display
# ---------------------------------------------------------------------------------------------------------------
ZOOMS = ["1x", "2x", "4x", "8x", "16x", "32x"]
CH("edzoom", "Edit Zoom", ZOOMS)
N("edfade", "Fade Length", 1, 100, 25, disp="pct")
N("edgain", "Edit Gain", -24, 24, 0, disp="db")
SW("edzero", "Zero Snap", 1)
EDIT_KEYS = [("edtrim", "Edit Trim"), ("edcut", "Edit Cut"), ("edsil", "Edit Silence"), ("ednorm", "Edit Normalize"),
             ("edrev", "Edit Reverse"), ("edfin", "Edit Fade In"), ("edfout", "Edit Fade Out"),
             ("edgainap", "Edit Apply Gain"), ("edundo", "Edit Undo")]
for _pid, _name in EDIT_KEYS:
    SW(_pid, _name)
N("edinfo", "Edit Info", 0, 15, 0, disp="edinfo", automatable=False)

N("brpos", "Browse", 0, 999, 0, disp="browse")
SW("brup", "Browse Up")
SW("brdown", "Browse Down")
SW("bropen", "Browse Open")
SW("brback", "Browse Back")
N("brpath", "Browse Path", 0, 15, 0, disp="brpath", automatable=False)
BROWSE_LINES = 7
for _i in range(1, BROWSE_LINES + 1):
    N("brl%d" % _i, "Browse Line %d" % _i, 0, 15, 0, disp="bline", automatable=False)
for _i in range(1, BROWSE_LINES + 1):
    SW("brpk%d" % _i, "Browse Pick %d" % _i)

# the waveform on the EDIT page: one value per column, written by the plugin (level 0..31, + 32 outside the
# region, + 64 where the loop starts)
WAVE_COLS = 160
WAVE_LEVELS = 32
for _i in range(1, WAVE_COLS + 1):
    N("wv%03d" % _i, "Wave %03d" % _i, 0, 3 * WAVE_LEVELS - 1, 0, automatable=False)

# ---------------------------------------------------------------------------------------------------------------
# 0.3.0 (appended): morph between the sample and the oscillator / wavetable, and the drawn pick-lists
# ---------------------------------------------------------------------------------------------------------------
MORPH_MODES = ["Off", "Mix", "Splice", "Spectral"]
MORPH_WITH = ["Oscillator", "Wavetable"]
N("mphamt", "Morph", 0, 100, 0)
CH("mphmode", "Morph Mode", MORPH_MODES)
CH("mphsrc", "Morph With", MORPH_WITH)
# Which pick-list is showing (0 = none). The MPC's own menu overlay opens with empty rows for a third-party plugin
# (MPC OS 3.10.1.12), so the lists are drawn by the skin: touching a menu window sets this, the list of that menu is
# shown while it has that value, and the plugin puts it back to 0 once a choice was made.
MENUS = ["machine", "ftype", "wttable", "addspec", "l1shape", "l2shape"]
# (An ordinary, automatable parameter on purpose: the touch keys that are known to work on the device are all of
# that kind, and whether the MPC lets a Button write a parameter that says it cannot be automated is not known.)
CH("uiopen", "Open List", ["Closed", "Machine", "Filter Type", "Wavetable", "Spectrum", "LFO 1 Shape", "LFO 2 Shape"])

# ---------------------------------------------------------------------------------------------------------------
# 0.5.0 (appended): how the sample is recorded, and the SP-1200's output jacks
# ---------------------------------------------------------------------------------------------------------------
REC_SPEEDS = ["Normal", "45 rpm", "Double", "78 rpm"]          # a 33 rpm record played at ..., then tuned down again
SP_OUTS = ["Out 6", "Out 5", "Out 4", "Out 3", "Out 1-2"]
N("recgain", "Record Gain", -24, 24, 0, disp="db")
CH("recspeed", "Record Speed", REC_SPEEDS)
CH("spout", "SP Output", SP_OUTS)

# ---------------------------------------------------------------------------------------------------------------
# 0.6.0 (appended): DELETE FILE on the LOAD page
# ---------------------------------------------------------------------------------------------------------------
SW("brdel", "Delete File")

# ---------------------------------------------------------------------------------------------------------------
# 0.6.1 (appended): a file of the Banks folder on a knob, for hosts without a touch screen. 0 = none
# ---------------------------------------------------------------------------------------------------------------
N("bank", "Bank", 0, 99, 0, disp="bank")

IDX = {p["id"]: i for i, p in enumerate(PARAMS)}

# ---------------------------------------------------------------------------------------------------------------
# Screen: six function keys, each with sub-pages. Knobs on the Q-Links sit in columns of four (one bank per
# column, since 0.4.0); keys, menus and displays are touch controls beside them (they are parameters too).
#   key    : the function key the page hangs on
#   tab    : the name on the key when the page is showing
#   groups : Q-Link banks, left column first: (name, [parameter ids]); 1..4 per bank, at most four banks
#   lay    : the layout function in tools/panel_geom.py
# ---------------------------------------------------------------------------------------------------------------
PAGES = [
    dict(key="MAIN", tab="MAIN", lay="main",
         groups=[("sample", ["smpstart", "smpend", "mrate", "mbits"]),
                 ("filter", ["fcut", "fres", "fenv", "fdrive"]),
                 ("grit", ["drvamt", "crrate", "lsmix", "lsloss"]),
                 ("amp", ["aa", "ar", "vnwow", "volume"])]),
    dict(key="MAIN", tab="SETUP", lay="setup",
         groups=[("voice", ["voices", "glide", "bend", "xpose"]),
                 ("tune", ["tune", "width", "volume"])]),
    dict(key="SAMPLE", tab="SAMPLE", lay="sample",
         groups=[("region", ["smplevel", "smpstart", "smpend", "smplstart"]),
                 ("pitch", ["smpxfade", "smproot", "smpcoarse", "smpfine"])]),
    dict(key="SAMPLE", tab="EDIT", lay="edit",
         groups=[("region", ["smpstart", "smpend", "smplstart", "edzoom"]),
                 ("edit", ["edfade", "edgain"])]),
    dict(key="SAMPLE", tab="LOAD", lay="load",
         groups=[("browse", ["brpos"])], knobs=["bank"]),        # knobs: a Q-Link of its own, not drawn
    dict(key="SAMPLE", tab="MACHINE", lay="machine",
         groups=[("machine", ["machine", "mrate", "mbits", "recgain"]),
                 ("record", ["recspeed", "spout"])]),
    dict(key="SAMPLE", tab="INPUT", lay="input",
         groups=[("input", ["inlevel", "recthr"])]),
    dict(key="ENGINES", tab="OSC+WAVE", lay="oscwave",
         groups=[("oscillator", ["osclevel", "oscshape", "osccoarse", "oscfine"]),
                 ("sub", ["oscsub"]),
                 ("wavetable", ["wtlevel", "wtpos", "wtcoarse", "wtfine"])]),
    dict(key="ENGINES", tab="MORPH", lay="morph",
         groups=[("morph", ["mphamt", "smplevel", "oscshape", "wtpos"]),
                 ("partner pitch", ["osccoarse", "oscfine", "wtcoarse", "wtfine"])]),
    dict(key="ENGINES", tab="ADDITIVE", lay="additive",
         groups=[("spectrum", ["addlevel", "addparts", "addtilt", "addodd"]),
                 ("partials", ["addstretch", "adddecay", "addcoarse", "addfine"])]),
    dict(key="ENGINES", tab="RESONATOR", lay="resonator",
         groups=[("resonator", ["resmix", "restune", "resstruct", "resbright"]),
                 ("decay", ["resdecay"])]),
    dict(key="FILTER", tab="FILTER", lay="filter",
         groups=[("filter", ["fcut", "fres", "fenv", "fdrive"]),
                 ("envelope", ["fa", "fd", "fs", "fr"]),
                 ("track", ["fkey", "fvel"])]),
    dict(key="FILTER", tab="AMP", lay="amp",
         groups=[("envelope", ["aa", "ad", "as", "ar"]),
                 ("level", ["avel", "pan", "spread", "volume"])]),
    dict(key="MOD", tab="LFO+ENV", lay="lfoenv",
         groups=[("lfo", ["l1rate", "l1fade", "l2rate", "l2fade"]),
                 ("mod env", ["ma", "md", "ms", "mr"])]),
    dict(key="MOD", tab="MODS 1-4", lay="mods", first=1,
         groups=[("source", ["m%dsrc" % m for m in (1, 2, 3, 4)]),
                 ("destination", ["m%ddest" % m for m in (1, 2, 3, 4)]),
                 ("amount", ["m%damt" % m for m in (1, 2, 3, 4)])]),
    dict(key="MOD", tab="MODS 5-8", lay="mods", first=5,
         groups=[("source", ["m%dsrc" % m for m in (5, 6, 7, 8)]),
                 ("destination", ["m%ddest" % m for m in (5, 6, 7, 8)]),
                 ("amount", ["m%damt" % m for m in (5, 6, 7, 8)])]),
    dict(key="GRIT", tab="CRUSH", lay="crush",
         groups=[("drive", ["drvamt", "drvtone"]),
                 ("crusher", ["crbits", "crrate", "crjit", "crmix"])]),
    dict(key="GRIT", tab="LOSSY", lay="lossy",
         groups=[("lossy", ["lsloss", "lsspeed", "lsmix", "lsverb"]),
                 ("filter", ["lsfreq", "lsfilt", "lsgate", "lsdecay"])]),
    dict(key="GRIT", tab="VINYL", lay="vinyl",
         groups=[("vinyl sim", ["vncomp", "vnnoise", "vnwow", "vnflut"])]),
]

PROGRAM_QLINKS = ["smpstart", "smpend", "mrate", "mbits", "fcut", "fres", "fenv", "fdrive", "drvamt", "crrate",
                  "lsmix", "lsloss", "aa", "ar", "vnwow", "volume"]

# MIDI CC -> parameter (the value 0..127 is scaled to the range of the parameter)
CC_MAP = {74: "fcut", 71: "fres", 73: "aa", 72: "ar", 75: "ad", 70: "smpstart", 76: "mrate", 77: "mbits", 78: "lsloss",
          79: "lsmix", 80: "crrate", 81: "crbits", 82: "drvamt", 83: "vnwow", 84: "resmix", 85: "wtpos", 86: "mphamt",
          5: "glide"}


def cc_params():
    out = [-1] * 128
    for cc, pid in CC_MAP.items():
        out[cc] = IDX[pid]
    return out


def check():
    ids = [p["id"] for p in PARAMS]
    assert len(ids) == len(set(ids)), "duplicate ids"
    names = [p["name"] for p in PARAMS]
    assert len(names) == len(set(names)), [n for n in names if names.count(n) > 1]
    for p in PARAMS:
        assert p["lo"] <= p["default"] <= p["hi"], p["id"]
    keys = []
    for pg in PAGES:
        if pg["key"] not in keys:
            keys.append(pg["key"])
        assert len(pg["groups"]) <= 4, pg["tab"]
        seen = set()
        for _, g in pg["groups"]:
            assert 1 <= len(g) <= 4, (pg["tab"], g)
            for pid in g:
                assert pid in IDX, pid
                assert pid not in seen, (pg["tab"], pid)
                seen.add(pid)
    assert len(keys) <= 6 and len(PAGES) <= 32, (keys, len(PAGES))
    for k in keys:
        assert sum(1 for pg in PAGES if pg["key"] == k) <= 8, k
    for pid in PROGRAM_QLINKS:
        assert pid in IDX, pid
    assert len(PROGRAM_QLINKS) == 16
    return len(PARAMS)


if __name__ == "__main__":
    print(check(), "parameters,", len(PAGES), "pages")
