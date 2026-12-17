#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Preview reviewed playlist-to-episode mappings. Never modify a player profile."""
import argparse
import json
import os
import re
import sys
import urllib.request


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


def fetch(url, token=None):
    request = urllib.request.Request(url, headers={"User-Agent": "VLCCraft/1.0"})
    if token:
        request.add_header("Authorization", "Bearer " + token)
    with urllib.request.build_opener(NoRedirect).open(request, timeout=10) as response:
        data = response.read(4_194_305)
    if len(data) > 4_194_304:
        raise ValueError("Catalog exceeds 4 MiB")
    return json.loads(data)


def positive(value):
    if not re.fullmatch(r"[1-9][0-9]{0,8}", value):
        raise argparse.ArgumentTypeError("Expected a positive numeric ID")
    return int(value)


def checked(text):
    if not isinstance(text, str) or not text.strip() or not text.isprintable():
        raise ValueError("Invalid title")
    if len(text.encode()) > 256:
        raise ValueError("Title exceeds 256 UTF-8 bytes")
    return text.strip()


def preview(args):
    disc = checked(args.disc)
    if len(args.entry) > 32:
        raise ValueError("Too many playlists")
    catalogs = []
    if args.tvmaze:
        catalogs.append((fetch(f"https://api.tvmaze.com/shows/{args.tvmaze}/episodes"),
                         "season", "number"))
    if args.tmdb:
        token = os.environ.get("VLCCRAFT_TMDB_TOKEN")
        if not token:
            raise ValueError("Set VLCCRAFT_TMDB_TOKEN to use TMDB")
        url = f"https://api.themoviedb.org/3/tv/{args.tmdb}/season/{args.season}"
        catalogs.append((fetch(url, token)["episodes"], "season_number", "episode_number"))
    if not catalogs:
        raise ValueError("Specify --tvmaze and/or --tmdb")
    seen = set()
    lines = []
    for entry in args.entry:
        match = re.fullmatch(r"([0-9]{5})=([1-9][0-9]{0,3}):([0-9]{1,5}):([0-5][0-9])", entry)
        if not match or match[1] in seen:
            raise ValueError("Expect unique playlist=episode:minutes:seconds entries")
        seen.add(match[1])
        number = int(match[2])
        seconds = 60 * int(match[3]) + int(match[4])
        names = []
        for rows, season_key, episode_key in catalogs:
            matches = [r for r in rows if r.get(season_key) == args.season
                       and r.get(episode_key) == number]
            if len(matches) != 1:
                raise ValueError(f"Ambiguous or missing episode {number}")
            row = matches[0]
            if row.get("runtime") and abs(row["runtime"] * 60 - seconds) > 120:
                if not args.reviewed_runtime:
                    raise ValueError(f"Runtime mismatch for episode {number}. Verify the disc cut and schedule before using --reviewed-runtime")
                print(f"Episode {number} differs from the catalog runtime", file=sys.stderr)
            names.append(checked(row["name"]))
        if len({name.casefold() for name in names}) != 1:
            raise ValueError(f"Catalogs disagree on episode {number}")
        title = checked(f"S{args.season:02}E{number:02} · {names[0]}")
        lines.append(f"{disc}\t{match[1]}.mpls\t{seconds}\t{title}")
    return lines


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reviewed-runtime", action="store_true",
                        help="Allow manually verified differences in catalog runtimes")
    parser.add_argument("--disc", required=True)
    parser.add_argument("--season", required=True, type=positive)
    parser.add_argument("--tvmaze", type=positive, help="TVmaze show ID")
    parser.add_argument("--tmdb", type=positive, help="TMDB series ID")
    parser.add_argument("entry", nargs="+", help="playlist=episode:minutes:seconds")
    try:
        output = preview(parser.parse_args())
    except (ValueError, OSError, TypeError, AttributeError, KeyError) as exc:
        parser.error(str(exc) if type(exc) is ValueError else "Catalog unavailable or invalid")
    sys.stdout.buffer.write(("\n".join(output) + "\n").encode())
