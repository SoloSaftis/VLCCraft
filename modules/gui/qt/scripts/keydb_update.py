# SPDX-License-Identifier: GPL-2.0-or-later
"""Private helper for the user-confirmed Disc keys dialog. No disc input."""
import datetime
import http.client
import os
from pathlib import Path
import re
import stat
import sys
import tempfile
import zipfile

HOST = "fvonline-db.bplaced.net"
LANGUAGES = "eng nor cat dan nld fin fra deu ita jpn kor por spa swe ces rus".split()
MAX_ARCHIVE = 64 << 20
MAX_DATA = 256 << 20
ROW = re.compile(rb"^0x[0-9a-f]{40}\s*=", re.I)


def stamp(header):
    match = re.search(rb"^;[^\r\n]*keydb\.cfg file created on [^,\r\n]+, "
                      rb"(\d\d)-(\w{3})-(\d\d) (\d\d):(\d\d):(\d\d) UTC\s*$",
                      header, re.M | re.I)
    if not match:
        raise ValueError("Invalid creation date")
    day, month, year, hour, minute, second = match.groups()
    months = "jan feb mar apr may jun jul aug sep oct nov dec".split()
    return datetime.datetime(2000 + int(year), months.index(month.decode().lower()) + 1,
                             int(day), int(hour), int(minute), int(second))


def inspect(stream, output=None):
    header = stream.read(2048)
    created = stamp(header)
    stream.seek(0)
    count = size = 0
    while line := stream.readline(262145):
        size += len(line)
        if size > MAX_DATA or len(line) > 262144 or b"\x00" in line:
            raise ValueError("Invalid database")
        if ROW.match(line.lstrip()):
            count += 1
        if output is not None:
            output.write(line)
    if count < 1000:
        raise ValueError("Incomplete database")
    return created, count


def install(archive, target):
    if target.is_symlink() or (target.exists() and not target.is_file()):
        raise ValueError("Unsafe destination")
    old = None
    if target.exists():
        with target.open("rb") as previous:
            old = inspect(previous)
    with zipfile.ZipFile(archive) as package:
        entry, = package.infolist()
        if (entry.orig_filename.lower() != "keydb.cfg" or entry.file_size > MAX_DATA
                or entry.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED)
                or stat.S_IFMT(entry.external_attr >> 16) not in (0, stat.S_IFREG)
                or entry.flag_bits & 1):
            raise ValueError("Unexpected archive contents")
        with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as staging:
            temp = Path(staging.name)
        try:
            with package.open(entry) as source, temp.open("wb") as output:
                created, count = inspect(source, output)
                if output.tell() != entry.file_size or (old and count < old[1]):
                    raise ValueError("Incomplete update")
                if old and created <= old[0]:
                    return "current"
                output.flush()
                os.fsync(output.fileno())
            os.replace(temp, target)
            return "installed"
        finally:
            temp.unlink(missing_ok=True)


def update(root, language):
    if language not in LANGUAGES or not root.is_absolute():
        raise ValueError("Invalid edition")
    directory = root / language
    if root.is_symlink() or directory.is_symlink():
        raise ValueError("Unsafe directory")
    directory.mkdir(mode=0o700, parents=True, exist_ok=True)
    client = http.client.HTTPSConnection(HOST, timeout=20)
    try:
        client.request("GET", f"/export/keydb_{language}.zip")
        response = client.getresponse()
        if response.status != 200:
            raise ConnectionError("Download unavailable")
        length = response.getheader("Content-Length")
        if length is not None and not 0 < int(length) <= MAX_ARCHIVE:
            raise ValueError("Unexpected size")
        with tempfile.TemporaryFile(dir=directory) as archive:
            while chunk := response.read(256 * 1024):
                if archive.tell() + len(chunk) > MAX_ARCHIVE:
                    raise ValueError("Oversized download")
                archive.write(chunk)
                print(archive.tell(), flush=True)
            if length is not None and archive.tell() != int(length):
                raise ValueError("Truncated download")
            return install(archive, directory / "KEYDB.cfg")
    finally:
        client.close()


if __name__ == "__main__":
    try:
        print(update(Path(sys.argv[1]), sys.argv[2]), flush=True)
    except (ConnectionError, TimeoutError, http.client.HTTPException):
        sys.exit(2)
    except (ValueError, zipfile.BadZipFile, EOFError):
        sys.exit(3)
    except OSError:
        sys.exit(4)
