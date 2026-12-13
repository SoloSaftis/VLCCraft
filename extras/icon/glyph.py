"""Trace the bold tiger drawing into one SVG path for the interface's built-in "logo" shape.

usage: python3 -I glyph.py <bold-1024.png> [grid=440] [tol=0.55] [min_area=30]
Prints the path data for a 24x24 box: the cream parts of the drawing, filled.
Only Pillow and numpy are used.
"""
import sys
import numpy as np
from PIL import Image

opt = dict(grid=440, tol=0.55, min_area=30.0)
for a in sys.argv[2:]:
    k, v = a.split('=')
    opt[k] = float(v)

im = np.asarray(Image.open(sys.argv[1]).convert('RGB')).astype(np.int32)
cream = (np.abs(im - np.array([0xEF, 0xE9, 0xDC])).sum(axis=2) < 90)
ys, xs = np.nonzero(cream)
x0, x1, y0, y1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
box = Image.fromarray((cream[y0:y1, x0:x1] * 255).astype(np.uint8))
gw = int(opt['grid'])
gh = max(1, round(gw * (y1 - y0) / (x1 - x0)))
grid = np.asarray(box.resize((gw, gh), Image.LANCZOS)) > 127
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
        if len(seg) < 3:
            return seg
        (ax, ay), (bx, by) = seg[0], seg[-1]
        dx, dy = bx - ax, by - ay
        n = (dx * dx + dy * dy) ** 0.5 or 1.0
        d = [abs((px - ax) * dy - (py - ay) * dx) / n for px, py in seg[1:-1]]
        i = max(range(len(d)), key=d.__getitem__)
        if d[i] <= tol:
            return [seg[0], seg[-1]]
        return dp(seg[:i + 2])[:-1] + dp(seg[i + 1:])
    far = max(range(len(pts)), key=lambda i: (pts[i][0] - pts[0][0]) ** 2 + (pts[i][1] - pts[0][1]) ** 2)
    return dp(pts[:far + 1])[:-1] + dp(pts[far:] + pts[:1])[:-1]


sys.setrecursionlimit(100000)
scale = 22.0 / gw                                     # 22 of the 24 units wide
ox, oy = 1.0, (24.0 - gh * scale) / 2
out = []
for loop in loops:
    if abs(area(loop)) < opt['min_area']:
        continue
    # pixel borders make stairs: take the middle of each step, then average neighbours
    n = len(loop)
    mid = [((loop[i][0] + loop[(i + 1) % n][0]) / 2, (loop[i][1] + loop[(i + 1) % n][1]) / 2) for i in range(n)]
    n = len(mid)
    smooth = [((mid[i - 1][0] + 2 * mid[i][0] + mid[(i + 1) % n][0]) / 4,
               (mid[i - 1][1] + 2 * mid[i][1] + mid[(i + 1) % n][1]) / 4) for i in range(n)]
    pts = simplify(smooth, opt['tol'])
    if len(pts) < 3:
        continue
    out.append('M' + 'L'.join('%.2f %.2f' % ((x - 1) * scale + ox, (y - 1) * scale + oy) for x, y in pts) + 'Z')
print(''.join(out))
