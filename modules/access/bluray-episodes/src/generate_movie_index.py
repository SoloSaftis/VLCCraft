#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Regenerate from GitHub api.github.com/repos/TheDiscDb/data/git/trees/<commit>?recursive=1.

Pass the saved tree JSON as the sole argument. Review changes and the upstream
LICENSE before committing. The data index is MIT licensed, see TheDiscDb.LICENSE.
"""
from collections import defaultdict
import json
from pathlib import Path
import re
import sys


def generate(tree):
    commit = tree["sha"]
    if tree["truncated"] or not re.fullmatch("[0-9a-f]{40}", commit):
        raise ValueError("Expected a complete commit tree")
    releases = defaultdict(set)
    for entry in tree["tree"]:
        found = re.fullmatch(r"data/movie/([^/]+ \([0-9]{4}\))/([^/]+)/disc([0-9]{2})\.json",
                             entry["path"])
        if not found or entry["type"] != "blob" or entry["mode"] != "100644":
            continue
        movie, release, disc = found.groups()
        if not (movie.isprintable() and release.isprintable()) or release in (".", ".."):
            raise ValueError(entry["path"])
        releases[movie, release].add(disc)
    if not releases:
        raise ValueError("No movies found")
    rows = [commit]
    for (movie, release), discs in sorted(releases.items()):
        rows.append(f"{movie}\t{release}\t{','.join(sorted(discs))}")
    return ("\n".join(rows) + "\n").encode("utf-8")


if __name__ == "__main__":
    data = generate(json.loads(Path(sys.argv[1]).read_bytes()))
    Path(__file__).with_name("movie_index.tsv").write_bytes(data)
