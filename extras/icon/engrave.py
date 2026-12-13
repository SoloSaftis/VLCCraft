"""Turn a photo of an animal into a cream-and-ink engraving on a rounded orange square.

usage: python3 -I engrave.py <photo> <out-prefix> [key=value ...]
Only Pillow and numpy are used.
"""
import sys
import numpy as np
from PIL import Image, ImageFilter, ImageDraw, ImageChops

P = dict(
    x0=0.342, y0=0.0875, size=0.3667,   # square crop: left, top, width as fractions of the photo width/height/width
    work=1024,                          # working resolution
    orange='#FF8800', cream='#EFE9DC', ink='#141210',
    stripe=0.30,                        # darkness above which a pixel is solid ink
    hatch=1.0,                          # strength of the fur hatching
    edge=1.0,                           # strength of contour lines
    seed=7,
    open=31,                            # size of the opening that cleans the silhouette
    nose_x=0.555, nose_y=0.54,          # where the fur radiates from, as fractions of the crop
    stroke=0.9,                         # smoothing of the hatch screen: larger = thicker strokes
    smooth=6.0,                         # smoothing of the silhouette
    sat=0.0,                            # extra hatching on coloured (orange) fur, so white fur stays clean
    learn=2,                            # rounds of learning the animal's and the background's colours
    fur=22.0,                           # length of the fur strokes
    line=7.0,                           # width of the outline around the animal
    local=0.6,                          # share of local contrast in the tone (the rest is the photo's own brightness)
    gain=1.25,                          # brightness at which fur counts as white: 1/gain
    srad=0.0, sdiff=0.06, scap=0.40, sfloor=0.10,   # stripes by local comparison (srad 0 = off)
    only='',                            # if given, the animal is exactly these hand-traced polygons
    add='',                             # polygons that belong to the animal whatever their colour
    cut='',                             # background that is not green: polygons 'x,y x,y x,y;x,y ...' as fractions of the crop
    seed_x=0.50, seed_y=0.38,           # a point inside the animal
)
for a in sys.argv[3:]:
    k, v = a.split('=', 1)
    P[k] = type(P[k])(v) if not isinstance(P[k], str) else v

rng = np.random.default_rng(int(P['seed']))
src = Image.open(sys.argv[1]).convert('RGB')
W, H = src.size
side = int(P['size'] * W)
left, top = int(P['x0'] * W), int(P['y0'] * H)
N = int(P['work'])
im = src.crop((left, top, left + side, top + side)).resize((N, N), Image.LANCZOS)
rgb = np.asarray(im).astype(np.float32) / 255.0
R, G, B = rgb[..., 0], rgb[..., 1], rgb[..., 2]


def blur(a, r):
    return np.asarray(Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r))).astype(np.float32) / 255.0


def to_img(a):
    return Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8))


# ---------------------------------------------------------------- mask: animal vs background
K = N / 1024.0                                         # every radius below is given for a 1024 pixel picture


def odd(v):
    v = max(3, int(round(v * K)))
    return v if v % 2 else v + 1


def polys(spec, img, fill):
    for poly in filter(None, spec.split(';')):
        pts = [tuple(float(c) * N for c in pt.split(',')) for pt in poly.split()]
        ImageDraw.Draw(img).polygon(pts, fill=fill)


mx, mn = rgb.max(axis=2), rgb.min(axis=2)
satur0 = (mx - mn) / (mx + 0.02)
hue = np.where(mx - mn > 1e-4, (G - B) / (R - B + 1e-4), 0.0)   # for red-dominant colours: 0 red ... 1 yellow
green = (G > R * 1.02) & (G > B * 1.08) & (satur0 > 0.14)
yellow = (R >= G) & (G > B) & (hue > 0.78) & (satur0 > 0.22)   # dry grass; orange fur is about 0.5
first = to_img((~(green | yellow)).astype(np.float32)).filter(ImageFilter.MedianFilter(odd(7)))
first = np.asarray(first) > 127

# learn the colours of both sides from the parts that are certain, then decide the band between them again
q = (np.asarray(im) >> 3).astype(np.int32)
idx = (q[..., 0] << 10) | (q[..., 1] << 5) | q[..., 2]
cur = first
for _ in range(0 if P['only'] else int(P['learn'])):
    ci = to_img(cur.astype(np.float32))
    sure_fg = np.asarray(ci.filter(ImageFilter.MinFilter(odd(25)))) > 127
    sure_bg = np.asarray(ci.filter(ImageFilter.MaxFilter(odd(25)))) < 128
    hf = np.bincount(idx[sure_fg], minlength=32768).astype(np.float32).reshape(32, 32, 32)
    hb = np.bincount(idx[sure_bg], minlength=32768).astype(np.float32).reshape(32, 32, 32)
    for ax in range(3):                                 # smooth the colour tables a little
        hf = hf + 0.6 * (np.roll(hf, 1, ax) + np.roll(hf, -1, ax))
        hb = hb + 0.6 * (np.roll(hb, 1, ax) + np.roll(hb, -1, ax))
    hf, hb = hf / hf.sum(), hb / hb.sum()
    pf = (hf.reshape(-1)[idx] + 1e-7) / (hf.reshape(-1)[idx] + hb.reshape(-1)[idx] + 2e-7)
    pf = blur(pf, 1.5 * K)
    cur = np.where(sure_fg, True, np.where(sure_bg, False, pf > 0.5))
    cur = np.asarray(to_img(cur.astype(np.float32)).filter(ImageFilter.MedianFilter(odd(5)))) > 127

m = to_img(cur.astype(np.float32)).point(lambda v: 255 if v > 127 else 0)
if P['only']:
    m = Image.new('L', (N, N), 0)
    polys(P['only'], m, 255)
polys(P['cut'], m, 0)
polys(P['add'], m, 255)
# keep the part connected to the animal, then fill holes
seed = (int(N * float(P['seed_x'])), int(N * float(P['seed_y'])))
core = m.filter(ImageFilter.MinFilter(odd(P['open'])))          # erode: thin bridges to stray blobs break
ImageDraw.floodfill(core, seed, 128)
core = Image.fromarray(((np.asarray(core) == 128) * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(odd(P['open'] + 6)))
tiger = (np.asarray(core) > 127) & (np.asarray(m) > 127)
bg = Image.fromarray((~tiger).astype(np.uint8) * 255)
bgf = Image.new('L', (N + 2, N + 2), 255)
bgf.paste(bg, (1, 1))
ImageDraw.floodfill(bgf, (0, 0), 128)
tiger = np.asarray(bgf.crop((1, 1, N + 1, N + 1))) != 128
mask = blur(tiger.astype(np.float32), float(P['smooth']) * K) > 0.5

# ---------------------------------------------------------------- tone
L = 0.299 * R + 0.587 * G + 0.114 * B
Ls = blur(L, 1.2 * K)
# local contrast: compare with a wide neighbourhood, so shaded and lit fur both keep detail
mean = blur(Ls, 40 * K)
dev = np.sqrt(np.maximum(blur((Ls - mean) ** 2, 40 * K), 1e-4))
z = (Ls - mean) / (dev + 0.05)
dark = np.clip(0.5 - 0.30 * z, 0, 1)                 # 0 light ... 1 dark, locally normalised
dark = float(P['local']) * dark + (1 - float(P['local'])) * np.clip(1.0 - Ls * float(P['gain']), 0, 1)  # keep some of the global tone (black stripes stay black)
satur = blur((mx - mn) / (mx + 0.05), 3.0 * K)             # orange fur about 0.7, white fur about 0.1
dark = np.clip(dark + float(P['sat']) * (satur - 0.30), 0, 1)

# ---------------------------------------------------------------- fur direction (structure tensor)
gy, gx = np.gradient(blur(L, 2.5 * K))
gx, gy = gx * K, gy * K
Jxx, Jyy, Jxy = blur(gx * gx * 40, 6 * K), blur(gy * gy * 40, 6 * K), blur(gx * gy * 40 + 0.5, 6 * K) - 0.5
theta = 0.5 * np.arctan2(2 * Jxy, Jxx - Jyy) + np.pi / 2   # direction along the fur / stripe edges
coh = np.sqrt((Jxx - Jyy) ** 2 + 4 * Jxy ** 2) / (Jxx + Jyy + 1e-3)
coh = np.clip(blur(coh, 4 * K) * 1.6 - 0.25, 0, 1)
yy0, xx0 = np.mgrid[0:N, 0:N].astype(np.float32)
rx, ry = xx0 - float(P['nose_x']) * N, yy0 - float(P['nose_y']) * N
rn = np.sqrt(rx * rx + ry * ry) + 1e-3
rx, ry = rx / rn, ry / rn
vx, vy = np.cos(theta), np.sin(theta)
flip = (vx * rx + vy * ry) < 0                       # make both fields point outwards before mixing
vx, vy = np.where(flip, -vx, vx), np.where(flip, -vy, vy)
vx, vy = coh * vx + (1 - coh) * rx, coh * vy + (1 - coh) * ry
vn = np.sqrt(vx * vx + vy * vy) + 1e-3
vx, vy = vx / vn, vy / vn

# ---------------------------------------------------------------- streaky noise along the fur (line integral convolution)
noise = rng.random((N, N)).astype(np.float32)
yy, xx = np.mgrid[0:N, 0:N].astype(np.float32)
acc = noise.copy()
cnt = 1.0
for sgn in (1.0, -1.0):
    px, py = xx.copy(), yy.copy()
    for _ in range(int(float(P['fur']) * K)):
        ix = np.clip(px.round().astype(np.int32), 0, N - 1)
        iy = np.clip(py.round().astype(np.int32), 0, N - 1)
        px = px + sgn * vx[iy, ix]
        py = py + sgn * vy[iy, ix]
        ix = np.clip(px.round().astype(np.int32), 0, N - 1)
        iy = np.clip(py.round().astype(np.int32), 0, N - 1)
        acc += noise[iy, ix]
        cnt += 1.0
lic = acc / cnt
lic = blur((lic - lic.mean()) / (lic.std() * 5.0) + 0.5, float(P['stroke']) * K)
# spread to a flat histogram so it can serve as a threshold screen
order = lic.argsort(axis=None).argsort().reshape(lic.shape).astype(np.float32) / lic.size
screen = 0.10 + 0.86 * order

# ---------------------------------------------------------------- ink
hatch = dark * float(P['hatch']) > screen
solid = dark > (1.0 - float(P['stripe']))             # stripes, pupils, nostrils
if float(P['srad']) > 0:                              # stripes by local comparison: darker than the fur around them
    near = blur(Ls, float(P['srad']) * K)
    solid = ((Ls < near - float(P['sdiff'])) & (Ls < float(P['scap']))) | (Ls < float(P['sfloor']))
solid = np.asarray(to_img(solid.astype(np.float32)).filter(ImageFilter.MedianFilter(odd(3)))) > 127
dog = blur(L, 1.0 * K) - blur(L, 2.6 * K)                      # thin dark lines: whiskers' shadows, eyelids, mouth
edges = dog < -0.022 / float(P['edge'])
ink = (hatch | solid | edges) & mask
ink = np.asarray(to_img(ink.astype(np.float32)).filter(ImageFilter.MedianFilter(3))) > 127 if K < 1.5 else ink

# outline around the animal
m_img = to_img(mask.astype(np.float32))
outline = (np.asarray(m_img.filter(ImageFilter.MaxFilter(odd(P['line'])))) > 127) & ~(np.asarray(m_img.filter(ImageFilter.MinFilter(odd(P['line'] - 2)))) > 127)


def hexrgb(h):
    h = h.lstrip('#')
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


out = np.zeros((N, N, 3), np.uint8)
out[:] = hexrgb(P['orange'])
out[mask] = hexrgb(P['cream'])
out[ink | outline] = hexrgb(P['ink'])
art = Image.fromarray(out).resize((1024, 1024), Image.LANCZOS)

# rounded square, full bleed like the rest of the family (radius 112 of 512)
big = 4
rm = Image.new('L', (1024 * big, 1024 * big), 0)
ImageDraw.Draw(rm).rounded_rectangle((0, 0, 1024 * big - 1, 1024 * big - 1), radius=int(112 / 512 * 1024 * big), fill=255)
rm = rm.resize((1024, 1024), Image.LANCZOS)
icon = art.convert('RGBA')
icon.putalpha(rm)
pre = sys.argv[2]
icon.save(pre + '-1024.png')
# check picture: the photo with the cut-out line on it
chk = np.asarray(im).copy()
edge_px = (np.asarray(m_img.filter(ImageFilter.MaxFilter(3))) > 127) & ~mask
chk[edge_px] = (255, 0, 255)
Image.fromarray(chk).save(pre + '-check.png')
print('saved', pre + '-1024.png', 'ink share in animal: %.2f' % (ink[mask].mean()))
