#!/usr/bin/env python3
"""Tap the MPC screen and grab shots, for checking the skin on the device (needs the separate mpc-screen tool:
point MPC_SCREEN at its folder).

  MPC_HOST=<mpc address> devshot.py tap 900 181  wait 0.6  shot build/shots/a.png  tap 40 400 ...

The MPC's address comes from MPC_HOST, else from mpc-screen's own config ("host"); nothing device-specific is kept here.

Coordinates are upright screen pixels (1280 x 800). The skin page starts at y = 110. Only tap things that can be put
back (tabs, opening and closing a menu)."""
import os
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.environ.get("MPC_SCREEN") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                                                                   "mpc-screen"))
import mpc_screen as ms  # noqa: E402
from PIL import Image  # noqa: E402


def grab(host, path):
    r = subprocess.run(ms.ssh(host, ms.REMOTE, "grab", compress=True), capture_output=True, timeout=30,
                       creationflags=ms.NO_WINDOW)
    d = r.stdout
    if r.returncode != 0 or d[:4] != b"MPCF":
        sys.exit("grab failed: " + r.stderr.decode(errors="replace"))
    w, h, count, _ = struct.unpack_from("<4H", d, 4)
    img, p = Image.new("RGB", (w, h)), 12
    for _ in range(count):
        x, y, tw, th = struct.unpack_from("<4H", d, p)
        p += 8
        img.paste(Image.frombytes("RGB", (tw, th), d[p:p + tw * th * 3]), (x, y))
        p += tw * th * 3
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    ms.to_view(img, 90).save(path)
    print(path)


def main():
    host = os.environ.get("MPC_HOST") or ms.load_config().get("host")
    if not host:
        sys.exit("Set MPC_HOST to the MPC's address (or set \"host\" in mpc-screen's config).")
    ms.ensure_binary(host)
    touch = None
    a = sys.argv[1:]
    i = 0
    while i < len(a):
        if a[i] == "tap":
            if touch is None:
                touch = ms.Touch(host)
                time.sleep(0.5)
            bx, by = ms.view_to_fb(int(a[i + 1]), int(a[i + 2]), 800, 1280, 90)
            touch.send("d %d %d" % (bx, by))
            time.sleep(0.08)
            touch.send("u")
            time.sleep(0.5)
            i += 3
        elif a[i] == "dtap":
            if touch is None:
                touch = ms.Touch(host)
                time.sleep(0.5)
            bx, by = ms.view_to_fb(int(a[i + 1]), int(a[i + 2]), 800, 1280, 90)
            for _ in range(2):
                touch.send("d %d %d" % (bx, by))
                time.sleep(0.06)
                touch.send("u")
                time.sleep(0.12)
            time.sleep(0.5)
            i += 3
        elif a[i] == "wait":
            time.sleep(float(a[i + 1]))
            i += 2
        elif a[i] == "shot":
            grab(host, a[i + 1])
            i += 2
        else:
            sys.exit("unknown: " + a[i])
    if touch:
        touch.stop()


if __name__ == "__main__":
    main()
