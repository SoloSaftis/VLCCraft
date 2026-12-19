#!/usr/bin/python3 -I
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Probe both bridges in separate processes. Stdout is a two-bit result."""
from pathlib import Path
import subprocess
import sys

def candidate(root, home, directory, name):
    local = home / ".local/lib/vlccraft" / directory / name
    return local if local.is_file() else root / name

def probe(root, home):
    mask = 0
    for bit, directory, name in [(1, "videosr", "libvlccraft_videosr.so"),
                                 (2, "nvidia-videosr", "libvlccraft_nvidia.so")]:
        path = candidate(root, home, directory, name)
        if not path.is_file():
            continue
        try:
            result = subprocess.run([sys.executable, "-I", str(root / "verify_amd_videosr.py"),
                                    str(path)], timeout=15, stdin=subprocess.DEVNULL,
                                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if result.returncode == 0:
                mask |= bit
        except (OSError, subprocess.TimeoutExpired):
            pass
    return mask

if __name__ == "__main__":
    print(probe(Path(__file__).resolve().parent, Path.home()))
