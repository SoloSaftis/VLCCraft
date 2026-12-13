"""Trace the bold tiger drawing into one SVG path for the interface's built-in logo shapes.

usage: python3 -I glyph.py <bold-1024.png> [soften=0] [tol=0.4] [min_area=60] [passes=3]

Prints the path data for a 24x24 box: the cream parts of the drawing, filled,
as smooth curves. "soften" blurs the drawing by that many pixels first, which
drops the lines too thin to survive at toolbar size and leaves bold shapes.
Only Pillow and numpy are used.
"""
import sys
import numpy as np
from PIL import Image, ImageFilter

opt = dict(soften=0.0, tol=0.4, min_area=60.0, passes=3)
for a in sys.argv[2:]:
    k, v = a.split('=')
    opt[k] = float(v)

im = np.asarray(Image.open(sys.argv[1]).convert('RGB')).astype(np.int32)
cream = (np.abs(im - np.array([0xEF, 0xE9, 0xDC])).sum(axis=2) < 90)
ys, xs = np.nonzero(cream)
x0, x1, y0, y1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
box = Image.fromarray((cream[y0:y1, x0:x1] * 255).astype(np.uint8))
if opt['soften'] > 0:
    pad = int(opt['soften'] * 3)
    wide = Image.new('L', (box.width + 2 * pad, box.height + 2 * pad), 0)
    wide.paste(box, (pad, pad))
    box = wide.filter(ImageFilter.GaussianBlur(opt['soften'])).crop((pad, pad, pad + box.width, pad + box.height))
grid = np.asarray(box) > 127
gh, gw = grid.shape
g = np.pad(grid, 1)

# directed edges along pixel borders, filled side on the left
nxt = {}
for y, x in zip(*np.nonzero(g)):
    if not g[y - 1, x]:
        nxt.setdefault((x, y), []).append((x + 1, y))
    if not g[y, x + 1]:
        nxt.setdefault((x + 1, y), []).append((x + 1, y + 1))
    if not g[y + 1, x]:
        nxt.setdefault((x + 1, y + 1), []).append((x, y + 1))
    if not g[y, x - 1]:
        nxt.setdefault((x, y + 1), []).append((x, y))
loops = []
while nxt:
    start = next(iter(nxt))
    loop, p = [start], start
    while True:
        outs = nxt[p]
        q = outs.pop()
        if not outs:
            del nxt[p]
        if q == start:
            break
        loop.append(q)
        p = q
    loops.append(loop)


def area(pts):
    return 0.5 * sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(pts, pts[1:] + pts[:1]))


def simplify(pts, tol):
    """Douglas-Peucker on a closed loop, split at two far-apart points."""
    def dp(seg):
        stack, keep = [(0, len(seg) - 1)], {0, len(seg) - 1}
        while stack:
            a, b = stack.pop()
            if b - a < 2:
                continue
            (ax, ay), (bx, by) = seg[a], seg[b]
            dx, dy = bx - ax, by - ay
            n = (dx * dx + dy * dy) ** 0.5 or 1.0
            best, where = -1.0, a
            for i in range(a + 1, b):
                d = abs((seg[i][0] - ax) * dy - (seg[i][1] - ay) * dx) / n
                if d > best:
                    best, where = d, i
            if best > tol:
                keep.add(where)
                stack += [(a, where), (where, b)]
        return [seg[i] for i in sorted(keep)]
    far = max(range(len(pts)), key=lambda i: (pts[i][0] - pts[0][0]) ** 2 + (pts[i][1] - pts[0][1]) ** 2)
    return dp(pts[:far + 1])[:-1] + dp(pts[far:] + pts[:1])[:-1]


scale = 22.0 / gw                                     # 22 of the 24 units wide
ox, oy = 1.0, (24.0 - gh * scale) / 2
out = []
for loop in loops:
    if abs(area(loop)) < opt['min_area']:
        continue
    # pixel borders make stairs: take the middle of each step, then average neighbours
    n = len(loop)
    pts = [((loop[i][0] + loop[(i + 1) % n][0]) / 2, (loop[i][1] + loop[(i + 1) % n][1]) / 2) for i in range(n)]
    for _ in range(int(opt['passes'])):
        n = len(pts)
        pts = [((pts[i - 1][0] + 2 * pts[i][0] + pts[(i + 1) % n][0]) / 4,
                (pts[i - 1][1] + 2 * pts[i][1] + pts[(i + 1) % n][1]) / 4) for i in range(n)]
    pts = simplify(pts, opt['tol'])
    if len(pts) < 4:
        continue
    pts = [((x - 1) * scale + ox, (y - 1) * scale + oy) for x, y in pts]
    # a smooth closed curve through the points (Catmull-Rom, written as cubic Beziers)
    n = len(pts)
    d = 'M%.2f %.2f' % pts[0]
    for i in range(n):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[(i + 1) % n], pts[(i + 2) % n]
        d += 'C%.2f %.2f %.2f %.2f %.2f %.2f' % (p1[0] + (p2[0] - p0[0]) / 6, p1[1] + (p2[1] - p0[1]) / 6,
                                               p2[0] - (p3[0] - p1[0]) / 6, p2[1] - (p3[1] - p1[1]) / 6, p2[0], p2[1])
    out.append(d + 'Z')
print(''.join(out))
