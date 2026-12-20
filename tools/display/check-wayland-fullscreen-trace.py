#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check a WAYLAND_DEBUG=client trace of one embedded video, without printing private trace contents."""
import argparse
import re

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("trace")
parser.add_argument("--cycles", type=int, default=1)
args = parser.parse_args()
if args.cycles < 1:
    parser.error("cycles must be positive")

video = None
origin = (0, 0)
windowed = restored = None
cycles = 0
fullscreen = False
errors = []
with open(args.trace, errors="replace") as log:
    for number, line in enumerate(log, 1):
        event = re.search(r"wl_subsurface[#@](\d+)\.(place_below|set_position|destroy)\((.*?)\)", line)
        if event:
            surface, method, params = event.groups()
            if method == "place_below":
                if video and video != surface:
                    raise SystemExit("Use a trace with only one video subsurface")
                video = surface
            elif surface == video:
                if method == "destroy":
                    video = None
                    origin = (0, 0)
                else:
                    origin = tuple(map(int, params.split(",")))
        if re.search(r"xdg_toplevel[#@]\d+\.set_fullscreen\(", line) and not fullscreen:
            if not video:
                raise SystemExit("Start in a window and wait for the first picture")
            if windowed is not None and origin != windowed:
                errors.append(f"line {number}: previous restore at {origin}, expected {windowed}")
            windowed = origin
            fullscreen = True
        elif fullscreen and re.search(r"xdg_toplevel[#@]\d+\.unset_fullscreen\(", line):
            if not video or origin != (0, 0):
                errors.append(f"line {number}: fullscreen origin {origin}, expected (0, 0)")
            fullscreen = False
            cycles += 1
        if video and not fullscreen and cycles:
            restored = origin

if fullscreen or cycles < args.cycles:
    errors.append(f"expected {args.cycles} complete fullscreen cycles, observed {cycles}")
if cycles and windowed != restored:
    errors.append(f"final window did not restore origin {windowed}")
if errors:
    raise SystemExit("\n".join(errors))
print(f"{cycles} fullscreen cycles at (0, 0), restored {windowed}")
