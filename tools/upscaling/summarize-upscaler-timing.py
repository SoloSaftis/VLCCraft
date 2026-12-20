# SPDX-License-Identifier: LGPL-2.1-or-later
"""Summarize one Linux timing log and optional single-player history samples.

python3 tools/upscaling/summarize-upscaler-timing.py player.log [samples.jsonl]

Host durations include blocking and asynchronous submissions. They do not
measure GPU execution. One frame may trigger several calls per stage. Phases
start at the logged renderer status, usually just after the first render.
"""
import argparse
import itertools
import json
import re
import statistics
from collections import defaultdict
from pathlib import Path

PROBE = re.compile(r'\bvlctime (\w+) (\d+) (\d+)\b')
STATUS = re.compile(r'Renderer status: .*\|(standard|active|fallback)\s*$')
COUNTERS = ('displayed', 'late', 'dropped', 'audioLost')


def stats(values):
    """Return call count, median, nearest-rank p95 and maximum."""
    values = sorted(values)
    return (len(values), statistics.median(values),
            values[(95 * len(values) - 1) // 100], values[-1])


def timing(lines):
    phase = 'startup'
    previous_render = previous_submit_end = None
    samples = defaultdict(list)
    for line in lines:
        status = STATUS.search(line)
        if status:
            phase = status[1]
            previous_render = previous_submit_end = None
        probe = PROBE.search(line)
        if not probe:
            continue
        stage, start, duration = probe.groups()
        samples[phase, stage].append(int(duration))
        # These two calls are adjacent in PictureDisplay. A gap here
        # includes scheduling delays and time spent writing the probe log.
        if stage == 'submit':
            previous_submit_end = int(start) + int(duration)
        elif stage == 'swap':
            if previous_submit_end is not None and int(start) >= previous_submit_end:
                samples[phase, 'submit_to_swap_gap'].append(int(start) - previous_submit_end)
            previous_submit_end = None
        if stage == 'render':
            start = int(start)
            if previous_render is not None and start >= previous_render:
                samples[phase, 'render_gap'].append(start - previous_render)
            previous_render = start
    return {key: stats(values) for key, values in samples.items()}


def history(lines):
    rows = [json.loads(line) for line in lines if line.strip()]
    if not rows:
        raise ValueError('empty history')
    if len({(r['pid'], r['startedMs']) for r in rows}) != 1:
        raise ValueError('expected a single player session')
    if any(a['updatedMs'] > b['updatedMs'] for a, b in zip(rows, rows[1:])):
        raise ValueError('history is out of order')

    def counts(row):
        return tuple(row[key] for key in COUNTERS)

    def phase(row):
        return row['state'], row.get('output'), row.get('scaleState')

    def elapsed(row):
        return (row['updatedMs'] - row['startedMs']) / 1000

    yield f'Last sample {rows[-1]["state"]} {COUNTERS} = {counts(rows[-1])}'
    for (state, output, scale), group in itertools.groupby(rows, key=phase):
        if state != 'playing':
            continue
        first = last = next(group)
        for last in group:
            pass
        start, end = elapsed(first), elapsed(last)
        yield (f'{output} {scale} {start:.3f}–{end:.3f} s '
               f'({end-start:.3f} s sampled) {counts(first)} → {counts(last)}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('samples', type=Path, nargs='?')
    args = parser.parse_args()
    with args.log.open(encoding='utf-8', errors='replace') as stream:
        result = timing(stream)
    if not result:
        parser.error('no vlctime probes found')
    print('phase stage calls median_us p95_us max_us')
    for key, summary in sorted(result.items()):
        print(*key, *summary)
    if args.samples:
        with args.samples.open(encoding='utf-8') as stream:
            try:
                for line in history(stream):
                    print(line)
            except (ValueError, KeyError, TypeError) as exc:
                parser.error(f'invalid history: {exc}')


if __name__ == '__main__':
    main()
