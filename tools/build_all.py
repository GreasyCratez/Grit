#!/usr/bin/env python3
"""Grit (and its companion effect Grit In): test, build and check everything with Akai's MPC Plugin SDK.

    python tools/build_all.py          parameters, programs, samples, DSP tests, both plugins (native + arm32 + arm64),
                                       skin + previews, validation, host_sim on each, dist/ zips
    python tools/build_all.py test     generated sources + DSP tests only
    python tools/build_all.py native   generated sources + DSP tests + native builds only (compile check)

Run it with a Python that has Pillow and numpy. The panel itself is baked in Blender (tools/panel_paint.py, then
tools/render_plates.py) and checked in, so a normal build never runs Blender. The project lives in <sdk>/plugins/Grit; set
MPC_SDK=/path/to/mpc-plugin-builder-sdk to build it from anywhere else. Works on Windows, macOS and Linux.
On Linux / WSL, tools/check_linux.sh adds the sanitizer and end-to-end checks.
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
PROJIN = os.path.join(PROJ, "Grit In")
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
PLUGINS = [("Grit", PROJ, "grit"), ("Grit In", PROJIN, "grit-in")]   # name, folder, .so slug
LIST_WARNING = 'cuts through the control "list '
# the waveform's 160 display columns are film strips; a touch shield lies over them, so they are not controls
WAVE_WARNING = "2 controls smaller than 48 x 48 px, too small to hit reliably with a finger: Knob strip (2 x 98); Knob strip (4 x 168). Make"


def expected(line):
    return LIST_WARNING in line or WAVE_WARNING in line


def step(title, cmd, cwd=None):
    print("== " + title, flush=True)
    r = subprocess.call(cmd, cwd=cwd)
    if r != 0:
        sys.exit("FAILED: " + title)


def validate_grit(build):
    """Full build of Grit. Its pick-lists open over the page, so the validator sees them crossing the Q-Link frames
    underneath: expected (they only show while "Open List" names them). Those warnings are counted, every other one is
    printed and fails the build."""
    print("== Grit: native + arm32 + arm64, validate", flush=True)
    os.makedirs(os.path.join(PROJ, "build"), exist_ok=True)
    r = subprocess.run(build, capture_output=True, text=True, encoding="utf-8", errors="replace")
    out = r.stdout + r.stderr
    with open(os.path.join(PROJ, "build", "validate.log"), "w", encoding="utf-8", newline="\n") as f:
        f.write(out)
    if r.returncode != 0:
        print(out)
        sys.exit("FAILED: Grit: native + arm32 + arm64, validate")
    lines = out.splitlines()
    for line in lines:
        if not expected(line) and any(k in line for k in ("errors", "warnings", "Build finished", "WARN", "ERROR")):
            print(line)
    lists = sum(LIST_WARNING in line for line in lines)
    print("(%d of the warnings are pick-lists lying over Q-Link frames, by design)" % lists)
    print("(%d is about the waveform's columns, which are display only)" % sum(WAVE_WARNING in line for line in lines))
    other = [line for line in lines if line.startswith("WARN") and not expected(line)]
    if other:
        sys.exit("FAILED: unexpected validator warnings: %d" % len(other))


def main():
    if not os.path.isfile(os.path.join(SDK, "tools", "build.py")):
        sys.exit("No MPC Plugin SDK at %s: put this folder in <sdk>/plugins/ or set MPC_SDK." % SDK)
    mode = sys.argv[1] if len(sys.argv) > 1 else ""
    step("parameters (tools/spec.py -> src/gr_params.h)", [sys.executable, os.path.join(HERE, "gen_params.py")])
    step("built-in programs (src/gr_factory.h)", [sys.executable, os.path.join(HERE, "factory.py")])
    step("built-in samples (Content/Samples, synthesised)", [sys.executable, os.path.join(HERE, "make_content.py")])
    step("DSP tests", [sys.executable, os.path.join(HERE, "run_tests.py")])
    if mode == "test":
        return

    def build(proj):
        return [sys.executable, os.path.join(SDK, "tools", "build.py"), proj]

    shutil.rmtree(os.path.join(PROJ, "skins"), ignore_errors=True)
    step("Grit: native build (parameter list for the skin)", build(PROJ) + ["--target", "native"])
    step("Grit In: native build", build(PROJIN) + ["--target", "native"])
    if mode == "native":
        return
    step("Grit: skin", [sys.executable, os.path.join(HERE, "make_skin.py"), os.path.join(PROJ, "build", "params.json"),
                        os.path.join(PROJ, "skins"), "--preview", os.path.join(PROJ, "docs", "skin-preview")])
    logo = os.path.join(os.environ.get("GC_HANDBOOK") or os.path.join(SDK, "plugins", "GreasyCratez-Handbook"), "tools", "logo_check.py")
    if os.path.isfile(logo):
        step("Grit: the Greasy.wtf mark is on the skin", [sys.executable, logo, PROJ])
    validate_grit(build(PROJ))
    step("Grit In: native + arm32 + arm64, validate", build(PROJIN))

    ext = ".dll" if os.name == "nt" else (".dylib" if sys.platform == "darwin" else ".so")
    host = os.path.join(SDK, ".sdk-tools", "host_sim" + (".exe" if os.name == "nt" else ""))
    for name, proj, slug in PLUGINS:
        step("%s: host_sim (the MPC host's load sequence and quirks)" % name,
             [host, os.path.join(proj, "build", "native", slug + ext), "test", "--wav",
              os.path.join(proj, "build", "test.wav")])

    shutil.rmtree(os.path.join(PROJ, "dist"), ignore_errors=True)
    for name, proj, _ in PLUGINS:
        step("%s: package (dist/)" % name, [sys.executable, os.path.join(SDK, "tools", "package.py"), proj,
                                            "--out", os.path.join(PROJ, "dist")])
    print("\nOutput:")
    for name, proj, _ in PLUGINS:
        print("  " + os.path.join(proj, "build", "GreasyCratez - VST - " + name))


if __name__ == "__main__":
    main()
