#!/usr/bin/env python3
"""Grit's built-in programs -> src/gr_factory.h. Each program is the defaults (tools/spec.py) with the values
below on top. Samples are named by their place in the built-in list (tools/make_content.py): 0 = "01 Dusty Keys".
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import spec  # noqa: E402

M = spec.MACHINES.index
F = spec.FILTERS.index
SRC = spec.MOD_SRC.index
DST = spec.MOD_DEST.index
MPH = spec.MORPH_MODES.index
KEYS, CHORD, STRINGS, CHOIR, BRASS, BASS, KALIMBA, FLUTE, GLASS, ORGAN, KICK, SNARE, HAT, BREAK, NOISE, SUB = range(16)
FWD = spec.LOOPS.index("Forward")

PROGRAMS = [
    ("Mirage Keys", dict(sample=KEYS, machine=M("Mirage"), ftype=F("Mirage"), fcut=92, fres=22, fenv=28, fd=55, fs=20,
                         fvel=30, ar=38, vnwow=12)),
    ("SP-1200 Chord", dict(sample=CHORD, machine=M("SP-1200"), ftype=F("SP-1200"), fcut=100, fenv=20, fd=50,
                           smpcoarse=-5, vncomp=45, vnnoise=18, ar=35)),
    ("S950 Upright", dict(sample=BASS, smproot=48, machine=M("S950"), ftype=F("S950 / S612"), fcut=78, fenv=35, fd=40,
                          fs=10, avel=70, ar=25)),
    ("MPC60 Break", dict(sample=BREAK, machine=M("MPC60"), ftype=F("Off"), smploop=FWD, drvamt=18, vncomp=30, voices=4)),
    ("ASR Strings", dict(sample=STRINGS, machine=M("ASR-10"), ftype=F("ASR / EPS"), fcut=96, fres=30, smploop=FWD,
                         smplstart=350, smpxfade=60, aa=45, ar=55, spread=60)),
    ("FZ Choir", dict(sample=CHOIR, machine=M("FZ-1"), ftype=F("FZ-1"), fcut=88, fres=35, fenv=15, smploop=FWD,
                      smplstart=400, smpxfade=70, aa=40, ar=50, spread=50)),
    ("TX Glass", dict(volume=70, sample=GLASS, machine=M("TX16W"), ftype=F("TX16W"), fmode=1, fcut=96, fres=40, smploop=FWD,
                      smplstart=300, smpxfade=80, aa=50, ar=60, m2src=SRC("LFO 2"), m2dest=DST("Cutoff"), m2amt=25)),
    ("S-10 Kalimba", dict(sample=KALIMBA, machine=M("S-10"), ftype=F("S-10"), fcut=105, fres=20, ar=45)),
    ("303 Vinyl Keys", dict(sample=KEYS, machine=M("SP-303"), ftype=F("SP-303"), fcut=90, fres=15, fdrive=30, vncomp=70,
                            vnnoise=35, vnwow=38, vnflut=22)),
    ("EPS Brass", dict(sample=BRASS, machine=M("EPS"), ftype=F("ASR / EPS"), fcut=100, fres=20, fenv=25, fd=45,
                       spread=30, ar=30)),
    ("S612 Flute", dict(volume=66, sample=FLUTE, machine=M("S612"), mrate=74, ftype=F("S950 / S612"), fcut=96, smploop=FWD,
                        smplstart=450, smpxfade=60, aa=25, ar=40)),
    ("MPC3000 Sub", dict(sample=SUB, smproot=36, machine=M("MPC3000"), ftype=F("MPC3000"), fcut=70, fres=40, fenv=30,
                         fd=50, vmode=1, ar=30)),
    ("Lossy Choir", dict(sample=CHOIR, machine=M("Clean"), ftype=F("Off"), smploop=FWD, smplstart=400, smpxfade=70,
                         aa=35, ar=55, lsmix=85, lsloss=62, lsspeed=50, lsverb=45, lsdecay=60, lspkt=2)),
    ("Bad Connection", dict(sample=KEYS, machine=M("EPS-16+"), ftype=F("ASR / EPS"), fcut=100, lsmix=100, lsloss=70,
                            lsspeed=70, lspkt=1, lsfilt=35, lsfreq=55)),
    ("8-Bit Wave", dict(smplevel=0, wtlevel=100, wttable=spec.WT_TABLES.index("Lo-Bit"), wtpos=30, md=55,
                        m2src=SRC("Mod Env"), m2dest=DST("Wave Position"), m2amt=60, machine=M("Mirage"), mroute=1,
                        mbits=3, ftype=F("Mirage"), fcut=100, crrate=78)),
    ("Additive Bell", dict(smplevel=0, addlevel=100, addspec=spec.ADD_SPECTRA.index("Bell"), addparts=24, addstretch=35,
                           adddecay=55, ad=70, ar=60, ftype=F("FZ-1"), fcut=110, vnflut=15, **{"as": 0})),
    ("Resonator Pluck", dict(sample=SNARE, smpkey=0, resmix=100, resmodel=0, resbright=65, resdecay=60, resstruct=20,
                             machine=M("Clean"), ftype=F("Mirage"), fcut=110, ar=55)),
    ("Modal Bars", dict(sample=KICK, smpkey=0, resmix=100, resmodel=1, resstruct=55, resbright=50, resdecay=65,
                        machine=M("Clean"), ftype=F("Off"), ar=60)),
    ("Scan Pad", dict(sample=CHOIR, smplevel=0, wtlevel=100, wttable=spec.WT_TABLES.index("Sample Scan"), wtpos=40,
                      l2rate=22, m2src=SRC("LFO 2"), m2dest=DST("Wave Position"), m2amt=45, aa=55, ar=60,
                      machine=M("Clean"), ftype=F("Mirage"), fcut=95, fres=25, spread=60)),
    ("Sub Bass", dict(smplevel=0, osclevel=80, oscwave=1, oscshape=20, oscsub=70, ftype=F("S950 / S612"), fcut=70,
                      fres=35, fenv=40, fd=45, fs=20, vmode=1, glide=25, drvamt=20)),
    ("Crushed Drums", dict(sample=BREAK, machine=M("SP-1200"), mrate=77, ftype=F("SP-1200"), fcut=110, crbits=8,
                           crrate=85, drvtype=2, drvamt=35, smploop=FWD, voices=4)),
    ("Live Input", dict(smplevel=0, inlevel=100, resmix=55, resmodel=1, machine=M("Clean"), ftype=F("Mirage"), fcut=100,
                        fres=30, fenv=30)),
    ("Init Grit", dict(sample=KEYS, machine=M("Clean"), ftype=F("Off"), m1src=0, m1dest=0, m1amt=0)),
    # 0.3.0 (appended: projects store the program number)
    ("Morph Choir", dict(sample=CHOIR, machine=M("Clean"), ftype=F("Mirage"), fcut=104, fres=15, smploop=FWD,
                         smplstart=400, smpxfade=70, aa=38, ar=55, spread=40, mphmode=MPH("Spectral"), mphsrc=0, oscwave=0,
                         oscshape=35, mphamt=45, l2rate=18, m2src=SRC("LFO 2"), m2dest=DST("Morph"), m2amt=35)),
    ("Splice Keys", dict(sample=KEYS, machine=M("S950"), ftype=F("S950 / S612"), fcut=100, fenv=20, fd=50, ar=40,
                         mphmode=MPH("Splice"), mphsrc=1, wttable=spec.WT_TABLES.index("Classic"), wtpos=35, mphamt=30,
                         md=60, m2src=SRC("Mod Env"), m2dest=DST("Morph"), m2amt=45)),
    ("Vowel Strings", dict(sample=STRINGS, machine=M("ASR-10"), ftype=F("ASR / EPS"), fcut=100, fres=20, smploop=FWD,
                           smplstart=350, smpxfade=60, aa=45, ar=55, spread=50, mphmode=MPH("Spectral"), mphsrc=1,
                           wttable=spec.WT_TABLES.index("Vowels"), mphamt=55, l2rate=24, m2src=SRC("LFO 2"),
                           m2dest=DST("Wave Position"), m2amt=60, wtpos=40)),
    # 0.5.0 (appended): the way the sample went in, and the SP-1200's other outputs
    ("SP 45 Break", dict(sample=BREAK, machine=M("SP-1200"), recspeed=1, recgain=6, spout=0, ftype=F("Off"), smploop=FWD,
                         drvamt=12, voices=4)),
    ("SP Out 2 Bass", dict(sample=BASS, smproot=48, machine=M("SP-1200"), recgain=4, spout=4, ftype=F("Off"), avel=60, ar=25)),
    ("S950 78 Chord", dict(sample=CHORD, machine=M("S950"), recspeed=3, recgain=3, ftype=F("S950 / S612"), fcut=100,
                           fenv=18, fd=50, smpcoarse=-5, ar=35)),
    ("Hot MPC60 Break", dict(sample=BREAK, machine=M("MPC60"), recgain=14, ftype=F("Off"), smploop=FWD, voices=4)),
]

# 0.3.2: measured pan trims (P_PAN, 1 step = 0.27 dB). With SPREAD on, a fresh single note always takes voice slot 0, which
# pans left (basePan < 0), so these programs read +2.4 .. +5.9 dB louder on the left (summed L/R RMS, notes 48/60/72
# vel 110, averaged over several runs). Each value was bisected until the average sat within 0.5 dB of centre.
PAN_TRIM = {"ASR Strings": 20, "FZ Choir": 18, "EPS Brass": 10, "Scan Pad": 20, "Morph Choir": 14, "Vowel Strings": 17}
for _n, _v in PROGRAMS:
    if _n in PAN_TRIM:
        assert "pan" not in _v, _n
        _v["pan"] = PAN_TRIM.pop(_n)
assert not PAN_TRIM, PAN_TRIM


def main():
    out = os.path.join(HERE, "..", "src", "gr_factory.h")
    L = ["// gr_factory.h - GENERATED by tools/factory.py. Do not edit.", "// SPDX-License-Identifier: MIT",
         "#pragma once", "#include \"gr_params.h\"", "", "namespace gr {", "",
         "struct FactoryValue { int param; int value; };",
         "struct FactoryProgram { const char* name; const FactoryValue* values; };", ""]
    names = set()
    for i, (name, vals) in enumerate(PROGRAMS):
        assert name not in names and len(name) <= 24, name
        names.add(name)
        items = []
        for pid, v in vals.items():
            p = spec.PARAMS[spec.IDX[pid]]
            assert p["lo"] <= v <= p["hi"], (name, pid, v)
            items.append("{P_%s, %d}" % (pid.upper(), v))
        L.append("static const FactoryValue kFv%d[] = {%s, {-1, 0}};" % (i, ", ".join(items)))
    L.append("")
    L.append("constexpr int kFactoryCount = %d;" % len(PROGRAMS))
    L.append("static const FactoryProgram kFactory[kFactoryCount] = {")
    for i, (name, _) in enumerate(PROGRAMS):
        L.append('    {"%s", kFv%d},' % (name, i))
    L += ["};", "", "} // namespace gr"]
    with open(out, "w", newline="\n") as f:
        f.write("\n".join(L) + "\n")
    print("factory: %d programs -> %s" % (len(PROGRAMS), os.path.relpath(out)))


if __name__ == "__main__":
    main()
