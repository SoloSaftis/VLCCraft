# SPDX-License-Identifier: GPL-2.0-or-later
"""Resolve a local BD edition with libaacs. Never modify the user's database."""
import ctypes as ct
import hashlib
import os
from pathlib import Path
import re
import signal
import stat
import sys

UNIT = 6144
MAX_LINE = 256 * 1024
MAX_DB = 256 << 20


def records(db, disc_id, label):
    """Keep exact IDs authoritative. Never accept a partial title match."""
    if not 4 <= len(label) <= 128 or not label.isascii() or not label.isprintable() or "|" in label or ";" in label:
        return []
    prefix = label.encode().lower()
    results = []
    size = 0
    while line := db.readline(MAX_LINE + 1):
        size += len(line)
        if size > MAX_DB or len(line) > MAX_LINE:
            return []
        line = line.lstrip()
        if not line.startswith((b"0x", b"0X")):
            continue
        if line[2:42].lower() == disc_id:
            return []
        if not re.match(rb"0[xX][0-9a-fA-F]{40}\s*=", line):
            continue
        title = line.partition(b"=")[2].split(b"|", 1)[0].strip().lower()
        if title != prefix and not (title.startswith(prefix + b" (") and title.endswith(b")")):
            continue
        if not re.search(rb"\|\s*[uU]\s*\|", line) or b"\0" in line:
            continue
        if len(results) >= 32:
            return []
        results.append(b"0x" + disc_id + line[42:])
    return results


def transport(data):
    return len(data) == UNIT and all(data[i] == 0x47 and data[i + 3] & 0x30
                                    for i in range(4, UNIT, 192))


def samples(root):
    """Require two distinct protected units from a real movie clip."""
    directory = root / "BDMV" / "STREAM"
    if directory.resolve() != directory:
        return []
    clips = (p for p in directory.iterdir() if re.fullmatch(r"[0-9]{5}\.m2ts", p.name, re.I)
             and stat.S_ISREG(p.lstat().st_mode))
    clip = max(clips, key=lambda p: p.stat().st_size, default=None)
    if not clip:
        return []
    units = []
    with clip.open("rb") as src:
        for _ in range(32):
            data = src.read(UNIT)
            if len(data) != UNIT:
                break
            if not transport(data) and data not in units:
                units.append(data)
                if len(units) == 2:
                    return units
    return []


def verifies(library, root, row, units):
    fd = os.memfd_create("vlccraft-disc-check")
    try:
        if os.write(fd, row) != len(row):
            return False
        error = ct.c_int()
        handle = library.aacs_open2(os.fsencode(root), f"/proc/self/fd/{fd}".encode(), ct.byref(error))
        if not handle:
            return False
        try:
            if error.value:
                return False
            for unit in units:
                buf = ct.create_string_buffer(unit, UNIT)
                if library.aacs_decrypt_unit(handle, buf) != 1 or not transport(buf.raw):
                    return False
            return True
        finally:
            library.aacs_close(handle)
    finally:
        os.close(fd)


def match(root, database, label):
    metadata = root / "AACS" / "Unit_Key_RO.inf"
    if metadata.resolve() != metadata or not stat.S_ISREG(metadata.stat().st_mode):
        return None
    with metadata.open("rb") as src:
        data = src.read(4194305)
    if not 0 < len(data) <= 4194304 or not stat.S_ISREG(database.stat().st_mode):
        return None
    # SHA-1 is the existing on-disc identifier convention, not an integrity check.
    disc_id = hashlib.sha1(data, usedforsecurity=False).hexdigest().encode()
    with database.open("rb") as db:
        choices = records(db, disc_id, label)
    if not choices:
        return None
    units = samples(root)
    if not units:
        return None
    lib = ct.CDLL("libaacs.so.0")
    lib.aacs_open2.argtypes = [ct.c_char_p, ct.c_char_p, ct.POINTER(ct.c_int)]
    lib.aacs_open2.restype = ct.c_void_p
    lib.aacs_close.argtypes = [ct.c_void_p]
    lib.aacs_close.restype = None
    lib.aacs_decrypt_unit.argtypes = [ct.c_void_p, ct.c_void_p]
    lib.aacs_decrypt_unit.restype = ct.c_int
    for row in choices:
        if verifies(lib, root, row, units):
            return row
    return None


if __name__ == "__main__":
    signal.alarm(25)
    # Only the parent player's anonymous, private output descriptor is valid.
    if len(sys.argv) != 4 or not os.readlink("/proc/self/fd/1").startswith("/memfd:vlccraft-bdj"):
        sys.exit(1)
    try:
        item = match(Path(sys.argv[1]).resolve(), Path(sys.argv[2]), sys.argv[3])
        if item and os.write(1, item) == len(item):
            sys.exit(0)
    except (OSError, ValueError, AttributeError):
        pass
    sys.exit(1)
