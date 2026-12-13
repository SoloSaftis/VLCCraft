#!/usr/bin/env python3
"""Rename Hakone to vlccraft in the tree, keeping credits, Hakone's addresses and the add-on protocol.

usage: rename_hakone.py <tree> [--apply] [--po]
Without --apply it only reports. With --po it handles po/ only (same rules).
"""
import re
import subprocess
import sys

tree = sys.argv[1]
apply = '--apply' in sys.argv
po_only = '--po' in sys.argv

SKIP_DIRS = ('contrib-addons/', 'contrib/src/', 'modules/gui/qt/addons/', 'modules/gui/qt/tests/', 'test/',
             'doc/releases/', 'extras/icon/', '.github/')
SKIP_FILES = {'AUTHORS', 'THANKS', 'NEWS', 'COPYING', 'COPYING.LIB', 'README.md', 'VLCCRAFT.md'}

# kept exactly as they are
PROTECT = re.compile(r'''(
    https?://[^\s"'<>)\]\\]*                     # any address
  | github:hakone-org[^\s"'<>)]*
  | [\w.-]*hakone-org[\w./@-]*                   # Hakone's GitHub organisation
  | (?:[\w-]+\.)*hakone\.org\b[\w./-]*            # Hakone's domain
  | x-hakone[\w-]*                               # add-on manifest keys
  | org\.hakone\.(?!hakone\b)[\w.-]*             # add-on ids
  | hakone[-_]addon[-_][\w:.-]*                  # add-on worker, SDK crates, source scheme
  | hakone\.builtin[\w./-]*
  | hakone_(?:alloc|dealloc|dispatch)\b
  | hakone\.host_send
  | Hakone-Addon/ | Hakone-Contained-Media
  | hakone-distribution: | hakone-session: | hakone-authority
  | HAKONE[EPA]1\b
  | \bHAKONE_\w+                                 # preprocessor and build macros
  | @HAKONE_\w+@
  | \bhakone[A-Z]\w*                             # camelCase identifiers shared with the add-on code
)''', re.I | re.X)
CREDIT = re.compile(r'copyright|\(c\)\s*\d{4}|©', re.I)
APP_ID = 'io.github.solosaftis.vlccraft'


def convert(line):
    if 'hakone' not in line.lower() or CREDIT.search(line):
        return line
    kept = []

    def hold(m):
        s = m.group(0)
        if 'hakone' not in s.lower():
            return s
        # the last two alternatives are case sensitive on purpose
        if re.fullmatch(r'@?hakone_\w+@?', s, re.I) and not re.fullmatch(r'@?HAKONE_\w+@?', s) \
                and not re.match(r'hakone[-_]addon[-_]|hakone_(?:alloc|dealloc|dispatch)$', s, re.I):
            return s                                  # lowercase hakone_xxx: not a macro, rename it
        if re.fullmatch(r'hakone[A-Z]\w*', s, re.I) and not re.fullmatch(r'hakone[A-Z]\w*', s):
            return s                                  # not camelCase after all
        kept.append(s)
        return '\x00%d\x00' % (len(kept) - 1)

    line = line.replace('org.hakone.hakone', APP_ID)
    line = PROTECT.sub(hold, line)
    line = re.sub(r'Hakone(?=[A-Z][a-z])', 'Vlccraft', line)
    line = re.sub(r'(?<=[a-z])Hakone', 'Vlccraft', line)
    line = line.replace('Hakone', 'vlccraft').replace('HAKONE', 'VLCCRAFT').replace('hakone', 'vlccraft')
    return re.sub('\x00(\\d+)\x00', lambda m: kept[int(m.group(1))], line)


def git(*a):
    return subprocess.run(('git', '-C', tree) + a, capture_output=True, text=True, check=True).stdout


files = git('grep', '-Il', '-i', 'hakone', '--', 'po' if po_only else '.').split('\n')
changed = lines = left = 0
samples = []
for f in filter(None, files):
    if not po_only and (f.startswith('po/') or f.startswith(SKIP_DIRS) or f in SKIP_FILES):
        continue
    path = tree + '/' + f
    with open(path, encoding='utf-8', errors='surrogateescape', newline='') as h:
        old = h.read().split('\n')
    new = [convert(l) for l in old]
    n = sum(a != b for a, b in zip(old, new))
    left += sum('hakone' in l.lower() for l in new)
    if n:
        changed += 1
        lines += n
        if len(samples) < 400:
            samples += [(f, a, b) for a, b in zip(old, new) if a != b][:2]
        if apply:
            with open(path, 'w', encoding='utf-8', errors='surrogateescape', newline='') as h:
                h.write('\n'.join(new))
print('files changed: %d, lines changed: %d, lines still naming hakone in the handled files: %d' % (changed, lines, left))
if not apply:
    import random
    random.seed(3)
    for f, a, b in random.sample(samples, min(28, len(samples))):
        print(f[-44:].ljust(44), '|', b.strip()[:120])

if apply and not po_only:
    for f in git('ls-files').split('\n'):
        base = f.rsplit('/', 1)[-1]
        if 'hakone' in base.lower() and not f.startswith(SKIP_DIRS) and not f.startswith('po/'):
            nb = base.replace('org.hakone.hakone', APP_ID).replace('hakone', 'vlccraft')
            git('mv', f, f[:len(f) - len(base)] + nb)
            print('renamed', f, '->', nb)
